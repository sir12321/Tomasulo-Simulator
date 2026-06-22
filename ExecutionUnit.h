#pragma once
#include "Basics.h"
#include <climits>
#include <deque>
#include <iostream>
#include <string>
#include <vector>

class ExecutionUnit {
public:
  UnitType name;
  int latency;
  int capacity = 0;
  std::deque<RSEntry> rs;

  bool has_result = false;
  bool has_exception = false;

  int dest = -1;
  int result = -1;

  bool branch_taken = false;
  int branch_target = -1;

  void initialise();
  void capture(int tag, int val);
  void executeCycle(int clock_cycle);
};
