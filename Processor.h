#pragma once
#include "Basics.h"
#include "BranchPredictor.h"
#include "ExecutionUnit.h"
#include "LoadStoreQueue.h"
#include <algorithm>
#include <deque>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#include <unordered_map>
#include <vector>

class Processor {
public:
  int pc;
  int clock_cycle;

  std::vector<Instruction> inst_memory;

  std::vector<int> ARF;
  std::vector<int> Memory;
  bool exception = false;

  std::vector<ExecutionUnit> units;
  std::vector<std::pair<int, int>> CDB;

  LoadStoreQueue *lsq;
  BranchPredictor bp;

  std::vector<int> RAT;
  std::deque<ROBEntry> ROB;
  int rob_head = 0;
  int rob_tail = 0;
  int rob_count = 0;

  Processor(ProcessorConfig &config);

  void loadProgram(const std::string &filename);
  void flush();
  void broadcastOnCDB();
  void stageFetch();
  void stageDecode();
  void stageExecuteAndBroadcast();
  bool stageCommit();
  bool step();
  void dumpArchitecturalState();

  Instruction fetch_latch;
  bool fetch_latch_valid = false;
  std::vector<int> decode_unit_free_slots;
  int decode_lsq_free_slots = 0;
};
