#include "BranchPredictor.h"

int BranchPredictor::predict(int current_pc, int imm, OpCode op) {
  if (op == OpCode::J)
    return current_pc + imm;

  if (!state.count(current_pc))
    state[current_pc] = 0;

  int s = state[current_pc];

  if (s >= 2) {
    return current_pc + 1;
  } else {
    return current_pc + imm;
  }
}

void BranchPredictor::update(int pc, int actual_target, bool taken,
                             bool was_correct) {
  total_branches++;

  if (was_correct)
    correct_predictions++;

  if (!state.count(pc))
    state[pc] = 0;

  if (taken) {
    if (state[pc] > 0)
      state[pc]--;
  } else {
    if (state[pc] < 3)
      state[pc]++;
  }
}