# Ferrite 0.3.2 · Anchored waveform

**SNOWSKY Echo Mini 8 GB only · FRT032**

The waveform now stays fixed at both ends while the center moves with the music. The release includes an animated capture of the emulated display.

### Installation

Read [installation and recovery](https://github.com/wesdyqq/ferrite/blob/v0.3.2/docs/INSTALL.md) · [Инструкция на русском](https://github.com/wesdyqq/ferrite/blob/v0.3.2/docs/INSTALL.ru.md). Back up your files first. The 512 MB model is incompatible.

- `HIFIEC90.IMG` — the original update image, 5,242,884 bytes.
- `Ferrite-0.3.2-8GB.zip` — image, guides, licenses, captures and test report.
- `sources.tar.gz` — corresponding firmware sources with the pinned EchoPod engine.
- `SHA256SUMS` — checksums for all uploaded assets.

Image SHA-256: `405f95b33225104030395b264c426985380aedf3a4f3b313379b695dfd9c6823`

**Validation:** rebuilt byte-for-byte from this version’s source. `board-report.txt` records the emulated ARM run. Physical operation of this version has not been confirmed.

[Compare v0.3.1 → v0.3.2](https://github.com/wesdyqq/ferrite/compare/v0.3.1...v0.3.2)

## Source

[Build instructions](docs/BUILD.md) · [Rattle control logic](src/player.rt) · [C application](player/app.c) · [Latest release](https://github.com/wesdyqq/ferrite/releases/latest)

Ferrite is distributed under the [GNU GPL v3](LICENSE). It uses the [EchoPod engine and its dependencies](https://github.com/BasilSkyWalk/echopod/blob/a2f48f041e36f9ddc79a0ab2150e5d896b38b142/CREDITS.md). See the release for third-party notices.
