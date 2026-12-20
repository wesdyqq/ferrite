# Installing Ferrite 0.3.2 · FRT032

**SNOWSKY Echo Mini 8 GB only.** Do not rename the image or use it on the 512 MB model. This is experimental community firmware. A failed flash can require Mask ROM recovery and erase your data.

## Before you start

1. Back up your files, charge the player, and have a working USB data cable ready.
2. Obtain the official **8 GB** stock firmware separately. Read [Recovery](#recovery) first. If you cannot recover the player, postpone the update.
3. Download `HIFIEC90.IMG` from [v0.3.2](https://github.com/wesdyqq/ferrite/releases/tag/v0.3.2). Check the file on the computer and again after copying. Use `sha256sum HIFIEC90.IMG` on Linux or `Get-FileHash .\HIFIEC90.IMG` in PowerShell.

Expected SHA-256 for the 5,242,884-byte image:

```text
405f95b33225104030395b264c426985380aedf3a4f3b313379b695dfd9c6823
```

## Updating from Ferrite 0.3.1

Keep a copy of [the previous release](https://github.com/wesdyqq/ferrite/releases/tag/v0.3.1) on your computer. Connect the running player, remove old updates from the internal drive, then copy and verify the new `HIFIEC90.IMG`. Eject **all** player drives on the computer, including microSD, but leave the cable connected. The installed version checks the update after the USB session ends. Wait for the success message before unplugging. Never reset or power off during a write.

## Installing from stock FiiO

1. Connect the running player to your computer. Move any existing update images off the internal `ECHO MINI` drive. Copy only `HIFIEC90.IMG` to the root of that drive, not to the microSD card. Verify its hash.
2. Safely eject all player drives, unplug USB, remove the microSD card and restart. Wait for `Updating` to finish without touching Reset or interrupting power.
3. Open internal storage with Play. Select a short test track using − / +, then press Play. Check the volume before putting on headphones.

## Recovery

If USB storage works, remove the Ferrite update and place only the verified stock `HIFIEC40.IMG` in the internal root. For FiiO 4.0.0 on the 8 GB model, the reference SHA-256 is `651e8a3080c246c0fb7d3acea080a0507bf15fcf094bf3557b59866eb65f8197`. Eject every drive. Wait for the installation confirmation, unplug, remove the card and restart. Let any further `Updating` cycle finish.

If the menu and USB storage are both unavailable, consult the [EchoPod Mask ROM guide](https://github.com/BasilSkyWalk/echopod/blob/a2f48f041e36f9ddc79a0ab2150e5d896b38b142/docs/device-recovery.md). Its example uses stock **3.7.0** with a different digest and requires a patched `rkdeveloptool`. The patch script is included under `ferrite/.deps/echopod/tools/` in `sources.tar.gz`. Physical recovery is unverified.
