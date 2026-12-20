# Installing Ferrite 0.4.0 · FRT040

**SNOWSKY Echo Mini 8 GB only.** Do not rename the image or use it on the 512 MB model. This is experimental community firmware. A failed flash can require Mask ROM recovery and erase your data.

## Before you start

1. Back up your files, charge the player, and have a working USB data cable ready.
2. Obtain the official **8 GB** stock firmware separately. Read [Recovery](#recovery) first. If you cannot recover the player, postpone the update.
3. Download `HIFIEC90.IMG` from [v0.4.0](https://github.com/wesdyqq/ferrite/releases/tag/v0.4.0). Check the file on the computer and again after copying. Use `sha256sum HIFIEC90.IMG` on Linux or `Get-FileHash .\HIFIEC90.IMG` in PowerShell.

Expected SHA-256 for the 5,242,884-byte image:

```text
99d612722a974292f1ce0657d8d0d744b61b8aa017b45c5a002b54a7d3487312
```

## Updating from Ferrite 0.3.3

Keep a copy of [the previous release](https://github.com/wesdyqq/ferrite/releases/tag/v0.3.3) on your computer. Connect the running player, remove old updates from the internal drive, then copy and verify the new `HIFIEC90.IMG`. Eject **all** player drives on the computer, including microSD, but leave the cable connected. The installed version checks the update after the USB session ends. Wait for the success message before unplugging. Never reset or power off during a write.

When coming from 0.3.3, the old updater still controls the final screen. If you land in the menu after unplugging, hold Power again for two seconds to shut down. For subsequent updates from 0.4.0, unplug after success, hold Power for two seconds and release.

On battery, hold Power until the waves appear (at least one second after firmware startup). Check **Настройки → Ferrite Fetch** for `0.4.0` and `FRT040`. To change language, select **Настройки → Язык / Language**, choose English and press Play. To roll back, follow the same USB procedure with the verified 0.3.3 image.

## Installing from stock FiiO

1. Connect the running player to your computer. Move any existing update images off the internal `ECHO MINI` drive. Copy only `HIFIEC90.IMG` to the root of that drive, not to the microSD card. Verify its hash.
2. Safely eject all player drives, unplug USB, remove the microSD card and restart. Wait for `Updating` to finish without touching Reset or interrupting power.
3. Open internal storage with Play. Select a short test track using − / +, then press Play. Check the volume before putting on headphones.

## Recovery

If USB storage works, remove the Ferrite update and place only the verified stock `HIFIEC40.IMG` in the internal root. For FiiO 4.0.0 on the 8 GB model, the reference SHA-256 is `651e8a3080c246c0fb7d3acea080a0507bf15fcf094bf3557b59866eb65f8197`. Eject every drive. Wait for the installation confirmation, unplug, remove the card and restart. Let any further `Updating` cycle finish.

If the menu and USB storage are both unavailable, consult the [EchoPod Mask ROM guide](https://github.com/BasilSkyWalk/echopod/blob/a2f48f041e36f9ddc79a0ab2150e5d896b38b142/docs/device-recovery.md). Its example uses stock **3.7.0** with a different digest and requires a patched `rkdeveloptool`. The patch script is included under `ferrite/.deps/echopod/tools/` in `sources.tar.gz`. Physical recovery is unverified.
