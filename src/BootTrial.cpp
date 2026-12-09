#include "BootTrial.h"

#if CROSSPOINT_BOOT_TRIAL
#include <sdkconfig.h>

#if defined(CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE)
#include <Logging.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <esp_timer.h>

// initArduino() would confirm a PENDING_VERIFY image before setup(); loopPass() confirms it instead.
extern "C" bool verifyRollbackLater() { return true; }

namespace boot_trial {
namespace {
constexpr uint64_t TIMEOUT_US = 30ULL * 1000 * 1000;
bool trial = false;
BootHealthGate gate;
esp_timer_handle_t timeout = nullptr;

// Runs on the esp_timer task, so it also fires when setup() or loop() hangs.
// No log here: the hung task may hold the logger lock.
void onTimeout(void*) {
  esp_restart();  // The bootloader marks the unconfirmed image ABORTED and boots the previous one.
}

// A reset before confirmation rolls back, so a trial that cannot be bounded or confirmed fails closed.
[[noreturn]] void rollBack(const char* reason) {
  LOG_ERR("BOOT", "%s; restarting to roll back", reason);
  esp_restart();
}
}  // namespace

void begin() {
  const esp_partition_t* running = esp_ota_get_running_partition();
  esp_ota_img_states_t state;
  if (!running || esp_ota_get_state_partition(running, &state) != ESP_OK) return;
  if (state == ESP_OTA_IMG_NEW) LOG_INF("BOOT", "Bootloader did not start a trial; rollback is unavailable");
  if (state != ESP_OTA_IMG_PENDING_VERIFY) return;

  LOG_INF("BOOT", "New firmware on trial");
  // One small heap timer, created only on a trial boot and deleted on confirmation.
  const esp_timer_create_args_t args = {.callback = onTimeout, .name = "boot_trial"};
  if (esp_timer_create(&args, &timeout) != ESP_OK) rollBack("Trial timeout not created");
  if (esp_timer_start_once(timeout, TIMEOUT_US) != ESP_OK) rollBack("Trial timeout not started");
  trial = true;
}

void setupDone() {
  if (trial) gate.arm();
}

bool pending() { return trial; }

void loopPass(const bool screenPainted) {
  if (!gate.pass(screenPainted)) return;
  // The timeout stays armed during the otadata write. If it fires first, the
  // image is still unconfirmed and rolls back; if it fires after, it only
  // restarts the confirmed image.
  const esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
  if (err != ESP_OK) rollBack(esp_err_to_name(err));
  LOG_INF("BOOT", "New firmware confirmed");
  // A failed stop means the callback already runs; it restarts the confirmed image.
  if (esp_timer_stop(timeout) == ESP_OK) esp_timer_delete(timeout);
  timeout = nullptr;
  trial = false;
}
}  // namespace boot_trial

#else
namespace boot_trial {
void begin() {}
void setupDone() {}
bool pending() { return false; }
void loopPass(bool) {}
}  // namespace boot_trial
#endif  // CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE
#endif  // CROSSPOINT_BOOT_TRIAL
