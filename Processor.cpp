#include "Processor.h"

Processor::Processor(ProcessorConfig &config) {
  pc = 0;
  clock_cycle = 0;
  ARF.resize(config.num_regs, 0);
  Memory.resize(config.mem_size);
  RAT.resize(config.num_regs, -1);
  ROB.resize(config.rob_size);

  ExecutionUnit add_u;
  add_u.name = UnitType::ADDER;
  add_u.latency = config.add_lat;
  add_u.capacity = config.adder_rs_size;
  units.push_back(add_u);

  ExecutionUnit mult_u;
  mult_u.name = UnitType::MULTIPLIER;
  mult_u.latency = config.mul_lat;
  mult_u.capacity = config.mult_rs_size;
  units.push_back(mult_u);

  ExecutionUnit div_u;
  div_u.name = UnitType::DIVIDER;
  div_u.latency = config.div_lat;
  div_u.capacity = config.div_rs_size;
  units.push_back(div_u);

  ExecutionUnit br_u;
  br_u.name = UnitType::BRANCH;
  br_u.latency = config.add_lat;
  br_u.capacity = config.br_rs_size;
  units.push_back(br_u);

  ExecutionUnit logic_u;
  logic_u.name = UnitType::LOGIC;
  logic_u.latency = config.logic_lat;
  logic_u.capacity = config.logic_rs_size;
  units.push_back(logic_u);

  lsq = new LoadStoreQueue();
  lsq->capacity = config.lsq_rs_size;
  lsq->latency = config.mem_lat;
}

void Processor::flush() {
  bool keep_head = (rob_count > 0 && ROB[rob_head].valid);

  for (int i = 0; i < static_cast<int>(ROB.size()); i++) {
    if (keep_head && i == rob_head)
      continue;
    ROB[i] = ROBEntry{};
  }

  rob_tail = keep_head ? (rob_head + 1) % ROB.size() : rob_head;
  rob_count = keep_head ? 1 : 0;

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
  lsq->address = -1;
  lsq->dest = -1;

  CDB.clear();
  fetch_latch_valid = false;

  std::fill(RAT.begin(), RAT.end(), -1);
  if (keep_head && ROB[rob_head].destRegId > 0) {
    RAT[ROB[rob_head].destRegId] = rob_head;
  }
}

void Processor::broadcastOnCDB() {
  for (auto &entry : CDB) {
    for (auto &unit : units) {
      unit.capture(entry.first, entry.second);
    }
    lsq->capture(entry.first, entry.second);
  }
  CDB.clear();
}

void Processor::stageExecuteAndBroadcast() {
  for (auto &unit : units) {
    unit.executeCycle(clock_cycle);
    if (unit.has_result || unit.has_exception) {
      ROB[unit.dest].destRegWritten = true;
      if (unit.has_result) {
        ROB[unit.dest].destRegVal = unit.result;
      }
      ROB[unit.dest].exception = unit.has_exception;
      if (unit.name == UnitType::BRANCH) {
        ROB[unit.dest].branch_taken = unit.branch_taken;
        ROB[unit.dest].branch_target = unit.branch_target;
      }
      if (unit.has_result) {
        CDB.push_back({unit.dest, unit.result});
      }
    }
  }
  lsq->executeCycle(Memory, ROB, rob_head, rob_tail, rob_count);
  if (lsq->has_result || lsq->has_exception) {
    ROB[lsq->dest].destRegWritten = true;
    if (lsq->has_result) {
      ROB[lsq->dest].destRegVal = lsq->result;
    }
    ROB[lsq->dest].storeAddr = lsq->address;
    if (lsq->has_result) {
      ROB[lsq->dest].storeData = lsq->result;
    }
    ROB[lsq->dest].exception = lsq->has_exception;
    if (lsq->has_result) {
      CDB.push_back({lsq->dest, lsq->result});
    }
  }
}

void Processor::stageDecode() {
  if (!fetch_latch_valid)
    return;
  Instruction inst = fetch_latch;

  if (rob_count == static_cast<int>(ROB.size()) ||
      ROB[rob_tail].freed_cycle == clock_cycle)
    return;

  if (inst.op == OpCode::J && ROB[rob_tail].freed_cycle != clock_cycle) {
    int rob_idx = rob_tail;
    ROB[rob_idx].valid = true;
    ROB[rob_idx].destRegWritten = true;
    ROB[rob_idx].branch_taken = true;
    ROB[rob_idx].branch_target = inst.pc + inst.imm;
    ROB[rob_idx].pc = inst.pc;
    ROB[rob_idx].op = inst.op;
    ROB[rob_idx].destRegId = -1;
    ROB[rob_idx].exception = false;
    rob_tail = (rob_tail + 1) % ROB.size();
    rob_count++;
    fetch_latch_valid = false;

    return;
  }

  UnitType utype;
  if (inst.op >= OpCode::ADD && inst.op <= OpCode::ADDI)
    utype = UnitType::ADDER;
  else if (inst.op == OpCode::SLT || inst.op == OpCode::SLTI)
    utype = UnitType::ADDER;
  else if (inst.op == OpCode::MUL)
    utype = UnitType::MULTIPLIER;
  else if (inst.op == OpCode::DIV || inst.op == OpCode::REM)
    utype = UnitType::DIVIDER;
  else if (inst.op == OpCode::LW || inst.op == OpCode::SW)
    utype = UnitType::LOADSTORE;
  else if (inst.op >= OpCode::BEQ && inst.op <= OpCode::BNE)
    utype = UnitType::BRANCH;
  else if (inst.op >= OpCode::BLT && inst.op <= OpCode::BLE)
    utype = UnitType::BRANCH;
  else if (inst.op >= OpCode::AND && inst.op <= OpCode::XORI)
    utype = UnitType::LOGIC;
  else
    return;

  int rs_idx = -1;
  if (utype == UnitType::LOADSTORE) {
    if (decode_lsq_free_slots <= 0)
      return;
    rs_idx = 0;
  } else {
    for (size_t i = 0; i < units.size(); i++) {
      if (units[i].name == utype) {
        if (decode_unit_free_slots[i] > 0)
          rs_idx = 0;
        break;
      }
    }
  }
  if (rs_idx == -1 || ROB[rob_tail].freed_cycle == clock_cycle)
    return;

  int rob_idx = rob_tail;
  ROB[rob_idx].valid = true;
  ROB[rob_idx].destRegWritten = false;
  ROB[rob_idx].exception = false;
  ROB[rob_idx].pc = inst.pc;
  ROB[rob_idx].op = inst.op;
  ROB[rob_idx].destRegId = inst.dest;
  if (inst.op == OpCode::SW)
    ROB[rob_idx].destRegId = -1;
  if ((inst.op >= OpCode::BEQ && inst.op <= OpCode::BLE)) {
    ROB[rob_idx].destRegId = -1;
    ROB[rob_idx].branch_target = -1;
    ROB[rob_idx].branch_taken = false;
  }

  RSEntry *r;
  if (utype == UnitType::LOADSTORE) {
    lsq->rs.push_back(RSEntry{});
    r = &lsq->rs.back();
  } else {
    for (auto &u : units) {
      if (u.name == utype) {
        u.rs.push_back(RSEntry{});
        r = &u.rs.back();
        break;
      }
    }
  }

  r->busy = true;
  r->op = inst.op;
  r->unit = utype;
  r->dest = rob_idx;
  r->imm = inst.imm;
  r->pc = inst.pc;
  r->executing = false;

  auto set_operand = [&](int src, int &V, int &Q) {
    if (src <= 0) {
      V = 0;
      Q = -1;
      return;
    }
    int tag = RAT[src];
    if (tag == -1) {
      V = ARF[src];
      Q = -1;
    } else {
      if (ROB[tag].valid && ROB[tag].destRegWritten) {
        V = ROB[tag].destRegVal;
        Q = -1;
      } else {
        Q = tag;
      }
    }
  };

  if (inst.op == OpCode::SW) {
    set_operand(inst.src2, r->Vj, r->Qj);
    set_operand(inst.src1, r->Vk, r->Qk);
  } else {
    set_operand(inst.src1, r->Vj, r->Qj);
    set_operand(inst.src2, r->Vk, r->Qk);
  }

  if (inst.dest > 0 && inst.op != OpCode::SW &&
      !(inst.op >= OpCode::BEQ && inst.op <= OpCode::J)) {
    RAT[inst.dest] = rob_idx;
  }

  if (utype == UnitType::LOADSTORE) {
  }

  rob_tail = (rob_tail + 1) % ROB.size();
  rob_count++;
  fetch_latch_valid = false;
}

void Processor::stageFetch() {
  if (fetch_latch_valid)
    return;
  if (pc >= static_cast<int>(inst_memory.size()))
    return;

  Instruction inst = inst_memory[pc];
  fetch_latch = inst;
  fetch_latch_valid = true;

  if (inst.op >= OpCode::BEQ && inst.op <= OpCode::J) {
    if (inst.op == OpCode::J) {
      pc = pc + inst.imm;
    } else {
      pc = bp.predict(pc, inst.imm, inst.op);
    }
  } else {
    pc = pc + 1;
  }
}

bool Processor::step() {
  clock_cycle++;
  bool flushed_at_commit = stageCommit();
  if (exception) {
    return false;
  }
  if (flushed_at_commit) {
    bool fetch_done = (pc >= static_cast<int>(inst_memory.size()));
    bool ROB_empty = (rob_count == 0);
    bool fetch_latch_empty = !fetch_latch_valid;
    bool halted = ROB_empty && fetch_done && fetch_latch_empty;
    return !halted;
  }
  decode_unit_free_slots.clear();
  decode_unit_free_slots.reserve(units.size());
  for (const auto &unit : units) {
    decode_unit_free_slots.push_back(unit.capacity -
                                     static_cast<int>(unit.rs.size()));
  }
  decode_lsq_free_slots = lsq->capacity - static_cast<int>(lsq->rs.size());
  broadcastOnCDB();
  stageExecuteAndBroadcast();
  stageDecode();
  stageFetch();
  bool fetch_done = (pc >= static_cast<int>(inst_memory.size()));
  bool ROB_empty = (rob_count == 0);
  bool fetch_latch_empty = !fetch_latch_valid;
  bool halted = ROB_empty && fetch_done && fetch_latch_empty;
  return !halted;
}

bool Processor::stageCommit() {
  if (rob_count == 0)
    return false;
  ROBEntry &head = ROB[rob_head];

  if (!head.valid || !head.destRegWritten)
    return false;
  if (head.exception) {
    exception = true;
    pc = head.pc;
    flush();
    return true;
  }
  if (head.destRegId > 0) {
    ARF[head.destRegId] = head.destRegVal;
    if (RAT[head.destRegId] == rob_head)
      RAT[head.destRegId] = -1;
  }
  if (head.op == OpCode::SW)
    Memory[head.storeAddr] = head.storeData;

  bool mispredict = false;
  if (head.op >= OpCode::BEQ && head.op <= OpCode::J) {
    if (head.op != OpCode::J) {
      bool predicted_taken = true;
      if (bp.state.count(head.pc)) {
        predicted_taken = (bp.state[head.pc] < 2);
      }
      if (predicted_taken != head.branch_taken) {
        mispredict = true;
      }
      bp.update(head.pc, head.branch_target, head.branch_taken, !mispredict);
    }
    if (mispredict) {
      flush();
      pc = head.branch_taken ? head.branch_target : head.pc + 1;
    }
  }
  ROB[rob_head] = ROBEntry{};
  ROB[rob_head].freed_cycle = clock_cycle;
  rob_head = (rob_head + 1) % ROB.size();
  rob_count--;
  return mispredict;
}

void Processor::dumpArchitecturalState() {
  std::cout << "\n=== ARCHITECTURAL STATE (CYCLE " << clock_cycle << ") ===\n";
  for (size_t i = 0; i < ARF.size(); i++) {
    std::cout << "x" << i << ": " << std::setw(4) << ARF[i] << " | ";
    if ((i + 1) % 8 == 0)
      std::cout << std::endl;
  }
  if (exception) {
    std::cout << "EXCEPTION raised by instruction " << pc + 1 << std::endl;
  }
  std::cout << "Branch Predictor Stats: " << bp.correct_predictions << "/"
            << bp.total_branches << " correct.\n";
}
