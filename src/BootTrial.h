#pragma once

#include <cstdint>

// Decides when the first boot of a new firmware image is healthy: setup() has
// finished and CONFIRM_PASSES loop() passes, each polling input and running
// activity-manager transitions, have ended with the current screen painted.
class BootHealthGate {
 public:
  static constexpr uint8_t CONFIRM_PASSES = 2;

  void arm() { armed = true; }
  // Call once per loop() pass. Returns true once, on the pass that proves health.
  bool pass(const bool screenPainted) {
    if (!armed || !screenPainted || passes >= CONFIRM_PASSES) return false;
    return ++passes == CONFIRM_PASSES;
  }

 private:
  bool armed = false;
  uint8_t passes = 0;
};

// Uses only build flags, so the host test needs no platform headers.
#if !defined(SIMULATOR) && (FREEINK_DEVICE_X4 || FREEINK_DEVICE_X3)
#define CROSSPOINT_BOOT_TRIAL 1
#else
#define CROSSPOINT_BOOT_TRIAL 0
#endif

#if CROSSPOINT_BOOT_TRIAL
// Trial of an OTA image that the bootloader started as PENDING_VERIFY. Any
// reset before confirmation, including a deep-sleep wake, makes the bootloader
// boot the previous image. Callers guard on CROSSPOINT_BOOT_TRIAL; without
// bootloader rollback support these are no-ops.
namespace boot_trial {
// Call early in setup(). Starts the trial timeout when this boot is a trial.
void begin();
// Call at the end of a setup() that routed to a normal screen.
void setupDone();
// True from begin() until the image is confirmed. setup() then routes to the
// Settings list instead of Home or the reader.
bool pending();
// Call at the end of each loop() pass, after ActivityManager::loop(), while
// pending(). Until then ActivityManager does not pass input to the screen or
// run its loop(), so no button can leave the Settings list.
void loopPass(bool screenPainted);
}  // namespace boot_trial
#endif
