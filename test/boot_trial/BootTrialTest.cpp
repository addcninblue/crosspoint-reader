#include <gtest/gtest.h>

#include "BootTrial.h"

TEST(BootHealthGate, WaitsForSetupToFinish) {
  BootHealthGate gate;
  for (int i = 0; i < 5; ++i) EXPECT_FALSE(gate.pass(true));
}

TEST(BootHealthGate, WaitsForThePaintedScreen) {
  BootHealthGate gate;
  gate.arm();
  for (int i = 0; i < 5; ++i) EXPECT_FALSE(gate.pass(false));
}

TEST(BootHealthGate, ConfirmsOnceAfterLoopPassesOverThePaintedScreen) {
  BootHealthGate gate;
  gate.arm();
  EXPECT_FALSE(gate.pass(false));
  for (int i = 1; i < BootHealthGate::CONFIRM_PASSES; ++i) EXPECT_FALSE(gate.pass(true));
  EXPECT_TRUE(gate.pass(true));
  EXPECT_FALSE(gate.pass(true));
}
