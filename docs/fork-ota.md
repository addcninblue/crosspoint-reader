# Personal fork updates

This fork's OTA check uses `addcninblue/crosspoint-reader` releases, not upstream.

## Publish a release

1. Keep the fork public and enable GitHub Actions.
2. Set `[crosspoint] version` in `platformio.ini` to a higher version, such as `2.1.1`.
3. Publish a stable release from the fork's branch, with that version as the tag.
   Use `2.1.1`, not `v2.1.1`: OTA cannot match the asset name if the tag has a `v`.
4. Wait for the existing upstream workflow, Compile Release. It builds assets for
   multiple devices and attaches them only after all builds succeed.

## Install

For X3 and X4, select the combined `crosspoint-<version>-x3-x4.bin` asset.
Install the first fork build manually by SD card or USB. Later updates use the
on-device update screen, which offers only higher version numbers.
