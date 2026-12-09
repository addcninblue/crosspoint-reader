# Firmware update rollback (X3/X4)

When a firmware update fails on its first boot, the device starts the
previous firmware again. This uses the ESP-IDF
[app rollback](https://docs.espressif.com/projects/esp-idf/en/stable/esp32c3/api-reference/system/ota.html#app-rollback).
CrossPoint does not add its own boot counter. Updates still run only when the
user starts them (Check for Updates or SD Card Firmware Update). Nothing
updates by itself.

## How it works

1. The updater writes the new image to the unused app slot and marks it `NEW`
   in `otadata`. The OTA updater uses `esp_ota_set_boot_partition()`.
   The SD updater uses `OtaBootSwitch`. Both write the same state.
2. On the next boot, the bootloader changes `NEW` to `PENDING_VERIFY` and starts
   the new image. Serial log: `New firmware on trial`.
3. A normal trial boot opens the top-level Settings list, not Home or the last book.
   Explicit recovery and crash-report routing still take priority.
   Home may rebuild a missing library index and generate cover thumbnails, and
   the reader may build a book cache. That work depends on the SD card contents
   and can take longer than the 30-second timeout, which would roll back a
   healthy image. The Settings list reads nothing from the library or books.
   Until confirmation the trial ignores navigation: button presses (including
   buttons held at boot), Home and light-panel gestures do nothing, so they
   cannot open Home, the library, or a book. After confirmation the device
   stays on Settings and input works as usual; Back goes to Home.
4. The new image confirms itself (`New firmware confirmed`) when all of these
   are true: `setup()` has finished, and two `loop()` passes, each polling
   input and running screen transitions and render requests, have ended with
   the current screen painted. The screen's own input handling is not run
   during the check.
   No network, book, or user action is needed.
5. Any reset before confirmation makes the bootloader mark the image `ABORTED`
   and boot the previous slot. This includes a panic, a watchdog reset,
   a power loss, or a deep-sleep wake.
   If the new image is not confirmed within 30 seconds, it restarts itself.
   This also happens when `setup()` or `loop()` hangs. It also restarts at
   once if it cannot start this timeout or if the confirmation write fails.
   Normal power-button and automatic sleep are blocked until confirmation.
   Boot-time wake rejection can still return to sleep; its next wake rolls back
   the unconfirmed image. The updater's normal software restart is not a rejected wake.

Normal boots only read the `otadata` state once, as the Arduino core already
did. They do not start a timer.

## Bootloader prerequisite

The bootloader, not the app, does the rollback. A release `firmware.bin` is
only the **app image**. OTA, the SD updater, and `esptool write_flash 0x10000`
write only the app slot. A web flasher given only `firmware.bin` also writes
only the app. In all these cases the device keeps whatever bootloader it
already has. Whether a web flasher can also install a bootloader depends on
the tool and the files it is given.

- The bootloader that PlatformIO builds has `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE`.
  A full USB flash installs it: `pio run -e gh_release -t upload`.
  This writes the bootloader (0x0), the partition table (0x8000), `boot_app0`
  (0xe000, which resets `otadata` to slot 0), and the app (0x10000).
  You only need to do this once.
- Nobody has checked whether the Xteink factory bootloader supports rollback.
  If it does not, every boot after an update logs
  `Bootloader did not start a trial; rollback is unavailable`.
  Updates then work as before, but without rollback.

A full flash replaces the bootloader at 0x0. If the device cannot boot after
that, see [Recovering a bricked Xteink](fix-bricked-xteink.md).

## Limits

- The 30-second timeout runs on the `esp_timer` task. It cannot fire while a
  hang keeps interrupts disabled or holds a hardware lock that the timer
  needs. The existing watchdogs, or a power reset, must recover those cases;
  either reset also rolls back an unconfirmed image.
- The check only proves that the system starts, polls input, and paints a
  simple screen. It does not test the screen's input handling, and it does
  not open Home, the library, or a book, so a bug there (or in Wi-Fi, or
  later in use) is not detected.
- If the image paints a wrong screen but the loop keeps running, it is still
  confirmed. If `setup()` stops early (for example, with "SD card error"), the
  image is not confirmed and is rolled back.
- Rollback restores only the app image. Settings and caches that the new image
  wrote to the SD card stay as they are. A release must not do one-way SD
  format migrations before it is confirmed. The previous release must still
  be able to read everything the new release writes in its first 30 seconds.
- A power-cycle during the trial counts as a failed boot. The previous
  firmware starts, and the user can run the update again.
- The trial only runs on X3/X4 builds. Other boards confirm the image as soon
  as the Arduino core starts.

## Hardware fault-injection test

Use serial logs (`pio device monitor`). Install build **A** (this branch) with a
full USB flash. Check that the boot log has no trial message.

1. **Healthy update:** build **B** from the same code with a different version.
   Install it with SD Card Firmware Update. Expect the Settings list,
   `New firmware on trial`, then `New firmware confirmed` within a few seconds.
   Install it again while holding Back (or Confirm) during boot. The device
   must stay on the Settings list until `New firmware confirmed`.
   Press Back and check that Home opens. Power-cycle the device. **B** should
   still start on Home or the last book, with no trial message.
2. **Hang:** temporarily add `while (true) delay(100);` at the top of `loop()`.
   Build and install it. Expect a software reset about 30 seconds after boot,
   with no log line from the timeout (it does not log, because the hung task
   may hold the logger). Then **B** should start.
3. **Crash:** temporarily add `abort();` at the end of `setup()`. Install it.
   Expect a panic, then an immediate start of **B**.
4. **Sleep during trial:** install a healthy image. Press power as soon as the
   Settings list appears. The device must not sleep before `New firmware confirmed`.
5. **Factory bootloader (optional):** on a device that still has the Xteink
   factory bootloader, install an update. If the log shows `New firmware on
   trial`, that bootloader supports rollback; repeat tests 1 to 3 on it. If it
   shows `rollback is unavailable`, it does not, and the update must still
   work as before.
