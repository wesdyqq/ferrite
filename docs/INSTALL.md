# Installing Ferrite 0.6.0-re:rendering · FRT060

**SNOWSKY Echo Mini 8 GB only.** Do not rename the image or use it on the 512 MB model. This is experimental community firmware. A failed flash can require Mask ROM recovery and erase your data.

## Before you start

1. Back up your files, charge the player, and have a working USB data cable ready.
2. Obtain the official **8 GB** stock firmware separately. Read [Recovery](#recovery) first. If you cannot recover the player, postpone the update.
3. Download `HIFIEC90.IMG` from [v0.6.0-re:rendering](https://github.com/wesdyqq/ferrite/releases/tag/v0.6.0-re-rendering). Check the file on the computer and again after copying. Use `sha256sum HIFIEC90.IMG` on Linux or `Get-FileHash .\HIFIEC90.IMG` in PowerShell.

Expected SHA-256 for the 5,242,884-byte image:

```text
a29fff167264c2fbda63f4abb7d9e9db5081f280e4b3a5202bee3c4cf3d19cc8
```

## Updating from Ferrite 0.5.0

Keep a copy of [the previous release](https://github.com/wesdyqq/ferrite/releases/tag/v0.5.0) on your computer. Connect the running player, remove old updates from the internal drive, then copy and verify the new `HIFIEC90.IMG`. Eject **all** player drives on the computer, including microSD, but leave the cable connected. The installed version checks the update after the USB session ends. Wait for the success message before unplugging. Never reset or power off during a write.

After success, unplug, hold Power for two seconds and release.

On battery, hold Power until the waves appear (at least one second after firmware startup). Check **Настройки → Ferrite Fetch** for `0.6.0` and `FRT060`. To change language, select **Настройки → Язык / Language**, choose English and press Play. To roll back, choose **Перенос файлов / File transfer** at the USB prompt and repeat with the verified 0.5.0 image.

## Installing from stock FiiO

1. Connect the running player to your computer. Move any existing update images off the internal `ECHO MINI` drive. Copy only `HIFIEC90.IMG` to the root of that drive, not to the microSD card. Verify its hash.
2. Safely eject all player drives, unplug USB, remove the microSD card and restart. Wait for `Updating` to finish without touching Reset or interrupting power.
3. Open internal storage with Play. Select a short test track using − / +, then press Play. Check the volume before putting on headphones.

## Checking the new connections

The maintainer ran 0.6.0 on a physical Echo Mini 8 GB and reports that it works, with a more responsive interface (a subjective impression, not a measurement). USB DAC and Bluetooth results were not recorded separately, so test them yourself before relying on them. `ports.png` shows the simulator, including sample DAC readings.

1. Connect the player during playback. Choose **Charge only** with − / + and Play. Check that the track continues and no drives appear. Reconnect and try **File transfer**. Eject every drive on the host.
2. With wired headphones, choose **USB DAC** and select the player as your sound output. Check both 44.1 and 48 kHz at low volume. Hold Back to exit; reconnect and check that DAC volume was remembered.
3. Unplug wired headphones. Open **Settings → Bluetooth**, switch it on and select **Find headphones** with the headphones in pairing mode. Press Play on the device, check playback, then turn the headphones off to test automatic pause. Check reconnection after a normal shutdown. Pause before switching to a cable.
4. To forget a saved device, highlight it and hold Play. This also disconnects it if active. Find it again with **Find headphones** to reconnect.

## Recovery

If USB storage works, remove the Ferrite update and place only the verified stock `HIFIEC40.IMG` in the internal root. For FiiO 4.0.0 on the 8 GB model, the reference SHA-256 is `651e8a3080c246c0fb7d3acea080a0507bf15fcf094bf3557b59866eb65f8197`. Eject every drive. Wait for the installation confirmation, unplug, remove the card and restart. Let any further `Updating` cycle finish.

If the menu and USB storage are both unavailable, consult the [EchoPod Mask ROM guide](https://github.com/BasilSkyWalk/echopod/blob/a2f48f041e36f9ddc79a0ab2150e5d896b38b142/docs/device-recovery.md). Its example uses stock **3.7.0** with a different digest and requires a patched `rkdeveloptool`. The patch script is included under `ferrite/.deps/echopod/tools/` in `sources.tar.gz`. Physical recovery is unverified.
