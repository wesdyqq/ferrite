<p align="center">
  <img src="docs/media/fetch.png" width="320" alt="Ferrite Fetch in EchoEmu showing firmware version, CPU, memory and storage">
  <img src="docs/media/cover.png" width="320" alt="Now playing with embedded cover art and FLAC stream details">
</p>

<h1 align="center">Ferrite</h1>
<p align="center">
  Folder-first music firmware for the <strong>SNOWSKY Echo Mini · 8 GB</strong><br>
  <a href="https://github.com/wesdyqq/ferrite/releases/tag/v0.6.0-re-rendering"><strong>Download 0.6.0-re:rendering</strong></a> ·
  <a href="docs/INSTALL.md">Installation &amp; recovery</a> ·
  <a href="#controls">Controls</a> ·
  <a href="docs/BUILD.md">Build from source</a> ·
  <a href="docs/INSTALL.ru.md">По-русски</a>
</p>

Open a folder, choose a track and press Play. Ferrite reads the internal drive or microSD directly, in filesystem order. There’s no library scan to wait for. On the next boot, your last track opens paused at the saved position.

**0.7.0 · unreleased test build:** [changes, benchmarks, proof limits and hardware checklist](docs/NEXT.md). **Albums** is first in the main menu. Ferrite builds the catalogue and caches covers in the background. **Settings → Ferrite Fetch** shows album and song totals across internal storage and microSD. After changing music or swapping cards, **hold Play in Albums** to refresh. Hold Menu to switch between albums and artists. Play on an artist jumps to their first album; Play on an album starts its queue. Folder browsing works independently. The physical checks below apply only to the released version.

> [!IMPORTANT]
> **8 GB model only.** The 512 MB player uses a different firmware family. Read the [recovery instructions](docs/INSTALL.md#recovery) and back up your files before installing. Version 0.6.0 has been tested in SDL and EchoEmu, and the maintainer has run it on a physical Echo Mini 8 GB, including USB DAC and Bluetooth audio. Mask ROM recovery is still unverified.

## Now playing

<p align="center">
  <a href="https://github.com/wesdyqq/ferrite/releases/download/v0.6.0-re-rendering/board-wave.mp4"><img src="docs/media/board-wave.gif" width="640" alt="A single white curve reacts to bass, midrange and treble"></a><br>
  <sub>EchoEmu · ARM display capture · <a href="https://github.com/wesdyqq/ferrite/releases/download/v0.6.0-re-rendering/board-wave.mp4">Watch with I²S audio</a></sub>
</p>

Choose **Album cover** for embedded artwork or a local `cover.jpg` / `cover.png`. Playback starts first. Skip a track and Ferrite cancels the previous image job. In **Visualizer** mode, eight frequency bands bend a single line from bass on the left to treble on the right. Pause freezes it; silence brings it back to center.

| | |
|---|---|
| Audio | WAV (PCM16), FLAC, MP3, Ogg Vorbis, Opus, AAC-LC and ALAC in M4A |
| Queue | Current folder or favorites · normal, repeat all, shuffle, repeat one |
| Equalizer | Five bands, ±12 dB · Custom, Flat, Pop, Bass, Jazz, Classical |
| Display | 320 × 170 RGB565 · adjustable brightness · 15 s, 30 s, 1 min, 2 min or always on |
| Storage | USB mass storage · settings, favorites and resume position in `/.ferrite/` on the internal drive |

### Connections in 0.6.0

**USB:** when a host is detected, select **File transfer**, **USB DAC** or **Charge only** with − / + and confirm with Play. Back or a 30-second timeout selects charging. A charger without a data host needs no selection. In DAC mode, select **Ferrite** as your sound output (44.1/48 kHz, 16/24-bit). Use − / + for the separate DAC volume, Play for pause/resume, Menu for next, Back for previous, and hold Back to exit.

**Settings → Bluetooth:** unplug wired headphones, turn Bluetooth on and put your headphones in pairing mode. Select **Find headphones**, then the device with Play. `+` marks a new device, `-` a remembered one, and `*` the current connection.

Tap Play on `*` to disconnect. **Hold Play on `-` or `*` to forget that device.** Ferrite disconnects it if needed and removes it from the list of up to four saved devices. When Bluetooth is enabled, the player tries the most recent saved device on startup. Losing the active link pauses playback. To switch to a cable, pause before plugging it in.

The [Echo Mini specification](https://fiio.com/echomini_parameters) lists SBC transmission. Receiving music or files from a phone via Bluetooth is unsupported. See [the hardware notes](docs/ARCHITECTURE.md#connections).

## Controls

On battery, hold **Power** until the startup waves appear. The first boot is in Russian. From the main menu, press **Menu** to open **Настройки**, select **Язык / Language**, choose **English** and press **Play**. [See all five languages](docs/media/languages.png): English, Русский, Deutsch, 日本語 and Español.

| Button | Browsing | Now playing |
|---|---|---|
| **− / +** | Move up / down; hold to scroll faster | Open volume, then tap or hold to adjust |
| **Double − / +** | Move two rows | Previous / next track |
| **Hold − / +** | Accelerate through the list | Seek in 10-second steps |
| **Play** | Open or select | Pause / resume |
| **Hold Play** | Forget a saved Bluetooth device; elsewhere cycle playback mode | Cycle playback mode |
| **Menu** | Settings from the main menu; otherwise main menu | Main menu |
| **Hold Menu** | In Files or Favorites, toggle the highlighted track | Toggle favorite |
| **Back** | Up one level; from the main menu, return to the track | Previous screen |
| **Power** | Toggle display; hold 2 s to shut down | Same, with playback controls active in the dark |

The first volume tap leaves the level unchanged. The panel closes after three seconds or consumes the next non-volume button press. During file transfer, **Back** shows which drives still need to be ejected on the computer.

<details>
<summary>Explore the menus · SDL simulator</summary>

<p align="center">
  <img src="docs/media/menus.gif" width="320" alt="Scrolling through a directory">
  <img src="docs/media/presets.png" width="320" alt="Equalizer preset curves">
</p>

</details>

## Inside Ferrite

| Path | Responsibility |
|---|---|
| [`firmware/app/`](firmware/app) | Main loop, input, queues, settings, Bluetooth and USB. [Player decisions](firmware/app/player.rt) are written in Rattle. |
| [`firmware/media/`](firmware/media) | Catalogue, tag scanning, cover decoding and cache |
| [`firmware/ui/`](firmware/ui) | Screen layout, display transfers, audio sampling and localization |
| [`firmware/board/`](firmware/board) | Device-specific power, storage and overlay integration |
| [`firmware/include/`](firmware/include) · [`firmware/assets/`](firmware/assets) | Shared C interfaces, language sources, font data and licenses |
| [`visual/`](visual) | Rattle renderer, AnTT proofs, reference checks and instruction benchmarks |
| [`compiler/llvm/`](compiler/llvm) | Production MIR translators for the player and renderer |
| [`compiler/thumb/`](compiler/thumb/README.md) | Experimental native backend, AnTT specifications, proofs and Unicorn checks |
| [`tests/`](tests) · [`bench/`](bench) | Integration checks for SDL, the board and USB; performance comparisons |
| [`tools/`](tools) | Language packs, font generation and splash preview |
| [`CMakeLists.txt`](CMakeLists.txt) | Integration with the pinned EchoPod engine and image packer |

Run commands from the repository root. `make sim` and `make device` build the two targets. `make proof` checks both Rattle packages. `make check` runs the host suite; `make board-check` exercises the current IMG in EchoEmu. See [build prerequisites](docs/BUILD.md).

The ARM build draws in strips instead of keeping a full framebuffer. It skips visualizer updates when less than 35 ms of PCM remains. See the [build guide](docs/BUILD.md), [architecture notes](docs/ARCHITECTURE.md) and [0.6.0 emulator report](https://github.com/wesdyqq/ferrite/releases/download/v0.6.0-re-rendering/board-report.txt).

## Credits & license

Ferrite is independent community firmware, released under the [GNU GPL v3](LICENSE). It uses [EchoPod](https://github.com/BasilSkyWalk/echopod/tree/a2f48f041e36f9ddc79a0ab2150e5d896b38b142) for boot, drivers, filesystems, the audio engine, codecs, USB and image packaging. See [EchoPod’s credits](https://github.com/BasilSkyWalk/echopod/blob/a2f48f041e36f9ddc79a0ab2150e5d896b38b142/CREDITS.md) for ReChord, the recovery research and third-party libraries.

The bundled glyphs come from [JetBrains Mono](firmware/assets/OFL.txt) and [Noto Sans CJK JP](firmware/assets/OFL-Noto.txt), both under the SIL Open Font License 1.1.
