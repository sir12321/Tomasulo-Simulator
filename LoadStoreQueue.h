#pragma once
#include "Basics.h"
#include <deque>
#include <vector>

class LoadStoreQueue {
public:
  int capacity = 0;
  std::deque<RSEntry> rs;

  int latency = 0;

  bool has_result = false;
  bool has_exception = false;
  int result = 0;
  int address = -1;
  int dest = -1;

  void initialise();
  void capture(int tag, int val);
  void executeCycle(std::vector<int> &Memory, std::deque<ROBEntry> &ROB,
                    int rob_head, int rob_tail, int rob_count);
};
