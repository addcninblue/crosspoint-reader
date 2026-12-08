# Personal fork updates

This fork checks `addcninblue/crosspoint-reader` GitHub releases, not upstream.
The release workflow builds only the combined X3/X4 app image.

## Publish a release

1. Enable GitHub Actions on the fork and keep the repository public. The device uses no GitHub token.
2. Merge the desired changes, including this fork's OTA change, into the release source branch.
3. Set `[crosspoint] version` in `platformio.ini` to a higher numeric `major.minor.patch` version, such as `2.1.1`.
4. Publish a stable GitHub release with a new tag equal to that version. Do not add a `v` prefix.
5. Wait for Compile Release to attach `crosspoint-<version>-x3-x4.bin` and LICENSE.

Create the tag from the fork's release branch. GitHub runs the workflow stored at
the tagged commit, so a tag copied from upstream uses upstream's rules and URL.

The workflow stops before building if the tag does not equal the configured version.
In that case, remove the bad release and publish one with the correct tag. Until
then it can be the latest release, and devices will find no update.

Prereleases use the tag `<version>rc`. OTA does not offer drafts or prereleases.
Do not change a prerelease to stable; publish a new stable release instead.

## Install

Install the release's app image by SD card or USB the first time. Later updates use
the on-device OTA screen. OTA compares version numbers, not branch names or commits,
so each release needs a higher number than the installed build.

Do not attach a merged full-flash image under the OTA asset name.
The existing chip and board compatibility checks remain enabled.

## Device verification

Install the first fork build manually, then publish a higher numeric version.
Confirm the update screen finds that version and the combined X3/X4 app asset.
Install while adequately charged; after reboot confirm the new version and that books/settings remain intact.
A missing asset should yield no update; a network failure should leave the current firmware bootable.
Desktop simulator update operations are stubs, not proof of device OTA.
