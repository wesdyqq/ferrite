# Ferrite 0.2.0 · Album art and track details

**SNOWSKY Echo Mini 8 GB only · FRT020**

The new Now Playing screen shows track metadata, cover art and a live waveform. This release adds the monochrome interface, sleep controls and USB storage workflow.

### Installation

Read [installation and recovery](https://github.com/wesdyqq/ferrite/blob/v0.2.0/docs/INSTALL.md) · [Инструкция на русском](https://github.com/wesdyqq/ferrite/blob/v0.2.0/docs/INSTALL.ru.md). Back up your files first. The 512 MB model is incompatible.

- `HIFIEC90.IMG` — the original update image, 5,242,884 bytes.
- `Ferrite-0.2.0-8GB.zip` — image, guides, licenses, captures and test report.
- `sources.tar.gz` — corresponding firmware sources with the pinned EchoPod engine.
- `SHA256SUMS` — checksums for all uploaded assets.

Image SHA-256: `99d0b91da2e4cd6816b7534198a248f54c9abe9e2e41aaeb245267eb80a45b00`

**Validation:** rebuilt byte-for-byte from this version’s source. `board-report.txt` records the emulated ARM run. Playback was also confirmed on a physical 8 GB player.

[Compare v0.1.0 → v0.2.0](https://github.com/wesdyqq/ferrite/compare/v0.1.0...v0.2.0)

## Source

[Build instructions](docs/BUILD.md) · [Rattle control logic](src/player.rt) · [C application](player/app.c) · [Latest release](https://github.com/wesdyqq/ferrite/releases/latest)

Ferrite is distributed under the [GNU GPL v3](LICENSE). It uses the [EchoPod engine and its dependencies](https://github.com/BasilSkyWalk/echopod/blob/a2f48f041e36f9ddc79a0ab2150e5d896b38b142/CREDITS.md). See the release for third-party notices.
