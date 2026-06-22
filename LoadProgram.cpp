#include "Processor.h"

#include <cctype>
#include <sstream>
#include <stdexcept>

namespace {

std::string trim(const std::string &s) {
  size_t start = s.find_first_not_of(" \t\r\n");
  if (start == std::string::npos)
    return "";
  size_t end = s.find_last_not_of(" \t\r\n");
  return s.substr(start, end - start + 1);
}

std::string stripComment(const std::string &line) {
  size_t comment_pos = line.find('#');
  if (comment_pos == std::string::npos)
    return line;
  return line.substr(0, comment_pos);
}

std::string normalizeInstructionText(std::string line) {
  for (char &ch : line) {
    if (ch == ',')
      ch = ' ';
  }
  return trim(line);
}

std::vector<std::string> tokenize(const std::string &line) {
  std::stringstream ss(line);
  std::vector<std::string> tokens;
  std::string token;
  while (ss >> token) {
    tokens.push_back(token);
  }
  return tokens;
}

int parseRegister(const std::string &token) {
  if (token.size() < 2 || token[0] != 'x')
    throw std::runtime_error("invalid register: " + token);
  return std::stoi(token.substr(1));
}

int parseImmediate(const std::string &token) { return std::stoi(token); }

std::string canonicalLabel(std::string label) {
  label = trim(label);
  if (!label.empty() && label.back() == ':')
    label.pop_back();
  if (!label.empty() && label.front() == '.')
    label.erase(label.begin());
  return label;
}

int parseBranchTarget(const std::string &token, int pc_idx,
                      const std::unordered_map<std::string, int> &code_labels) {
  std::string canonical = canonicalLabel(token);
  if (code_labels.count(canonical))
    return code_labels.at(canonical) - pc_idx;
  return parseImmediate(token);
}

int parseMemoryOffset(const std::string &token,
                      const std::unordered_map<std::string, int> &memory_labels) {
  std::string offset = canonicalLabel(token);
  if (offset.empty())
    return 0;
  if (memory_labels.count(offset))
    return memory_labels.at(offset);
  return parseImmediate(offset);
}

OpCode parseOp(const std::string &token) {
  if (token == "add")
    return OpCode::ADD;
  if (token == "sub")
    return OpCode::SUB;
  if (token == "addi")
    return OpCode::ADDI;
  if (token == "mul")
    return OpCode::MUL;
  if (token == "div")
    return OpCode::DIV;
  if (token == "rem")
    return OpCode::REM;
  if (token == "lw")
    return OpCode::LW;
  if (token == "sw")
    return OpCode::SW;
  if (token == "beq")
    return OpCode::BEQ;
  if (token == "bne")
    return OpCode::BNE;
  if (token == "blt")
    return OpCode::BLT;
  if (token == "ble")
    return OpCode::BLE;
  if (token == "j")
    return OpCode::J;
  if (token == "slt")
    return OpCode::SLT;
  if (token == "slti")
    return OpCode::SLTI;
  if (token == "and")
    return OpCode::AND;
  if (token == "or")
    return OpCode::OR;
  if (token == "xor")
    return OpCode::XOR;
  if (token == "andi")
    return OpCode::ANDI;
  if (token == "ori")
    return OpCode::ORI;
  if (token == "xori")
    return OpCode::XORI;
  throw std::runtime_error("invalid opcode: " + token);
}

bool isMemoryDeclaration(const std::string &line) {
  size_t colon = line.find(':');
  return colon != std::string::npos && !line.empty() && line[0] == '.';
}

} // namespace

void Processor::loadProgram(const std::string &filename) {
  std::ifstream file(filename);
  if (!file.is_open()) {
    throw std::runtime_error("failed to open input file");
  }

  inst_memory.clear();
  pc = 0;
  clock_cycle = 0;
  exception = false;
  fetch_latch_valid = false;
  std::fill(ARF.begin(), ARF.end(), 0);
  std::fill(Memory.begin(), Memory.end(), 0);
  std::fill(RAT.begin(), RAT.end(), -1);
  for (auto &entry : ROB) {
    entry = ROBEntry{};
  }
  rob_head = 0;
  rob_tail = 0;
  rob_count = 0;
  CDB.clear();
  for (auto &unit : units) {
    unit.rs.clear();
    unit.has_result = false;
    unit.has_exception = false;
    unit.result = 0;
    unit.dest = -1;
    unit.branch_taken = false;
    unit.branch_target = -1;
  }
  lsq->rs.clear();
  lsq->has_result = false;
  lsq->has_exception = false;
  lsq->result = 0;
  lsq->dest = -1;
  lsq->address = -1;
  bp.state.clear();
  bp.correct_predictions = 0;
  bp.total_branches = 0;

  std::vector<std::string> raw_lines;
  std::string line;
  while (std::getline(file, line)) {
    raw_lines.push_back(line);
  }

  std::unordered_map<std::string, int> memory_labels;
  std::unordered_map<std::string, int> code_labels;
  std::vector<std::string> instruction_lines;

  int mem_cursor = 0;
  int current_pc = 0;
  for (const std::string &raw_line : raw_lines) {
    std::string cleaned = trim(stripComment(raw_line));
    if (cleaned.empty())
      continue;

    if (isMemoryDeclaration(cleaned)) {
      size_t colon = cleaned.find(':');
      std::string label = canonicalLabel(cleaned.substr(0, colon));
      memory_labels[label] = mem_cursor;

      std::string values = trim(cleaned.substr(colon + 1));
      std::stringstream ss(values);
      int value = 0;
      while (ss >> value) {
        if (mem_cursor >= static_cast<int>(Memory.size())) {
          throw std::runtime_error(
              "memory declaration exceeds configured memory");
        }
        Memory[mem_cursor++] = value;
      }
      continue;
    }

    std::string remainder = cleaned;
    size_t colon = remainder.find(':');
    while (colon != std::string::npos) {
      std::string label = trim(remainder.substr(0, colon));
      bool valid_label = !label.empty();
      for (char ch : label) {
        if (!(std::isalnum(static_cast<unsigned char>(ch)) || ch == '_' ||
              ch == '.')) {
          valid_label = false;
          break;
        }
      }
      if (!valid_label)
        break;

      code_labels[canonicalLabel(label)] = current_pc;
      remainder = trim(remainder.substr(colon + 1));
      colon = remainder.find(':');
    }

    if (remainder.empty())
      continue;

    instruction_lines.push_back(normalizeInstructionText(remainder));
    current_pc++;
  }

  inst_memory.reserve(instruction_lines.size());

  for (int pc_idx = 0; pc_idx < static_cast<int>(instruction_lines.size());
       pc_idx++) {
    std::vector<std::string> tokens = tokenize(instruction_lines[pc_idx]);
    if (tokens.empty())
      continue;

    Instruction inst{};
    inst.op = parseOp(tokens[0]);
    inst.dest = -1;
    inst.src1 = -1;
    inst.src2 = -1;
    inst.imm = 0;
    inst.pc = pc_idx;

    switch (inst.op) {
    case OpCode::ADD:
    case OpCode::SUB:
    case OpCode::MUL:
    case OpCode::DIV:
    case OpCode::REM:
    case OpCode::SLT:
    case OpCode::AND:
    case OpCode::OR:
    case OpCode::XOR:
      if (tokens.size() != 4)
        throw std::runtime_error("invalid R-type instruction");
      inst.dest = parseRegister(tokens[1]);
      inst.src1 = parseRegister(tokens[2]);
      inst.src2 = parseRegister(tokens[3]);
      break;

    case OpCode::ADDI:
    case OpCode::SLTI:
    case OpCode::ANDI:
    case OpCode::ORI:
    case OpCode::XORI:
      if (tokens.size() != 4)
        throw std::runtime_error("invalid I-type instruction");
      inst.dest = parseRegister(tokens[1]);
      inst.src1 = parseRegister(tokens[2]);
      inst.imm = parseImmediate(tokens[3]);
      break;

    case OpCode::LW:
    case OpCode::SW: {
      if (tokens.size() != 3)
        throw std::runtime_error("invalid memory instruction");
      size_t open = tokens[2].find('(');
      size_t close = tokens[2].find(')');
      if (open == std::string::npos || close == std::string::npos ||
          close <= open) {
        throw std::runtime_error("invalid memory operand");
      }
      std::string offset_token = tokens[2].substr(0, open);
      int base_reg =
          parseRegister(tokens[2].substr(open + 1, close - open - 1));
      inst.imm = parseMemoryOffset(offset_token, memory_labels);
      if (inst.op == OpCode::LW) {
        inst.dest = parseRegister(tokens[1]);
        inst.src1 = base_reg;
      } else {
        inst.src1 = parseRegister(tokens[1]);
        inst.src2 = base_reg;
      }
      break;
    }

    case OpCode::BEQ:
    case OpCode::BNE:
    case OpCode::BLT:
    case OpCode::BLE:
      if (tokens.size() != 4)
        throw std::runtime_error("invalid branch instruction");
      inst.src1 = parseRegister(tokens[1]);
      inst.src2 = parseRegister(tokens[2]);
      inst.imm = parseBranchTarget(tokens[3], pc_idx, code_labels);
      break;

    case OpCode::J:
      if (tokens.size() != 2)
        throw std::runtime_error("invalid jump instruction");
      inst.imm = parseBranchTarget(tokens[1], pc_idx, code_labels);
      break;
    }

    inst_memory.push_back(inst);
  }
}
