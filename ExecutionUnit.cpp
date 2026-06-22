#include "ExecutionUnit.h"
void ExecutionUnit::capture(int tag, int val) {
  for (auto &entry : rs) {
    if (!entry.busy)
      continue;

    if (entry.Qj == tag) {
      entry.Vj = val;
      entry.Qj = -1;
    }

    if (entry.Qk == tag) {
      entry.Vk = val;
      entry.Qk = -1;
    }
  }
}

bool fits32(long long value) { return value >= INT_MIN && value <= INT_MAX; }

void ExecutionUnit::initialise() {
  has_result = false;
  has_exception = false;
  dest = -1;
  result = -1;
  branch_taken = false;
  branch_target = -1;
}

void ExecutionUnit::executeCycle(int clock_cycle) {
  initialise();

  for (auto &entry : rs) {
    if (!entry.busy || entry.executing || !(entry.Qj == -1 && entry.Qk == -1))
      continue;

    entry.executing = true;
    entry.remaining_cycles = latency;
    break;
  }

  int completed_idx = -1;
  for (int i = 0; i < static_cast<int>(rs.size()); i++) {
    auto &entry = rs[i];
    if (!entry.busy || !entry.executing || entry.remaining_cycles <= 0)
      continue;

    entry.remaining_cycles--;

    if (entry.remaining_cycles != 0)
      continue;

    entry.executing = false;
    dest = entry.dest;

    if (name == UnitType::ADDER) {
      if (entry.op == OpCode::ADD) {
        long long value = 1LL * entry.Vj + entry.Vk;
        if (!fits32(value)) {
          has_exception = true;
        } else {
          result = static_cast<int>(value);
        }
      } else if (entry.op == OpCode::SUB) {
        long long value = 1LL * entry.Vj - entry.Vk;
        if (!fits32(value)) {
          has_exception = true;
        } else {
          result = static_cast<int>(value);
        }
      } else if (entry.op == OpCode::ADDI) {
        long long value = 1LL * entry.Vj + entry.imm;
        if (!fits32(value)) {
          has_exception = true;
        } else {
          result = static_cast<int>(value);
        }
      } else if (entry.op == OpCode::SLT) {
        result = (entry.Vj < entry.Vk) ? 1 : 0;
      } else if (entry.op == OpCode::SLTI) {
        result = (entry.Vj < entry.imm) ? 1 : 0;
      } else {
        dest = -1;
        continue;
      }
    } else if (name == UnitType::MULTIPLIER) {
      if (entry.op != OpCode::MUL) {
        dest = -1;
        continue;
      }

      long long value = 1LL * entry.Vj * entry.Vk;
      if (!fits32(value)) {
        has_exception = true;
      } else {
        result = static_cast<int>(value);
      }
    } else if (name == UnitType::DIVIDER) {
      if (entry.Vk == 0) {
        has_exception = true;
      } else if (entry.op == OpCode::DIV) {
        long long value = 1LL * entry.Vj / entry.Vk;
        if (!fits32(value)) {
          has_exception = true;
        } else {
          result = static_cast<int>(value);
        }
      } else if (entry.op == OpCode::REM) {
        result = entry.Vj % entry.Vk;
      } else {
        dest = -1;
        continue;
      }
    } else if (name == UnitType::BRANCH) {
      if (entry.op == OpCode::BEQ) {
        branch_taken = (entry.Vj == entry.Vk);
      } else if (entry.op == OpCode::BNE) {
        branch_taken = (entry.Vj != entry.Vk);
      } else if (entry.op == OpCode::BLT) {
        branch_taken = (entry.Vj < entry.Vk);
      } else if (entry.op == OpCode::BLE) {
        branch_taken = (entry.Vj <= entry.Vk);
      } else {
        dest = -1;
        continue;
      }

      branch_target = branch_taken ? (entry.pc + entry.imm) : (entry.pc + 1);
      result = branch_target;
    } else if (name == UnitType::LOGIC) {
      if (entry.op == OpCode::AND) {
        result = entry.Vj & entry.Vk;
      } else if (entry.op == OpCode::OR) {
        result = entry.Vj | entry.Vk;
      } else if (entry.op == OpCode::XOR) {
        result = entry.Vj ^ entry.Vk;
      } else if (entry.op == OpCode::ANDI) {
        result = entry.Vj & entry.imm;
      } else if (entry.op == OpCode::ORI) {
        result = entry.Vj | entry.imm;
      } else if (entry.op == OpCode::XORI) {
        result = entry.Vj ^ entry.imm;
      } else {
        dest = -1;
        continue;
      }
    } else {
      dest = -1;
      continue;
    }

    has_result = true;
    entry.busy = false;
    entry.freed_cycle = clock_cycle;
    if (completed_idx == -1) {
      completed_idx = i;
    }
  }

  if (completed_idx != -1) {
    rs.erase(rs.begin() + completed_idx);
  }
}
