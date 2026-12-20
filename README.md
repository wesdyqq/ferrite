# Ferrite 0.3.3 · Stereo spectrum

**SNOWSKY Echo Mini 8 GB only · FRT033**

Eight frequency bands drive a single curve. The visualizer tracks both stereo channels, including out-of-phase signals, and settles back to a straight line in silence.

### Installation

Read [installation and recovery](https://github.com/wesdyqq/ferrite/blob/v0.3.3/docs/INSTALL.md) · [Инструкция на русском](https://github.com/wesdyqq/ferrite/blob/v0.3.3/docs/INSTALL.ru.md). Back up your files first. The 512 MB model is incompatible.

- `HIFIEC90.IMG` — the original update image, 5,242,884 bytes.
- `Ferrite-0.3.3-8GB.zip` — image, guides, licenses, captures and test report.
- `sources.tar.gz` — corresponding firmware sources with the pinned EchoPod engine.
- `SHA256SUMS` — checksums for all uploaded assets.

Image SHA-256: `ed4f94f6ba6ecb63ed55d4c6645778463fbe9e39a7bd492b0b2a20b1491ec79f`

**Validation:** rebuilt byte-for-byte from this version’s source. `board-report.txt` records the emulated ARM run. Physical operation of this version has not been confirmed.

[Compare v0.3.2 → v0.3.3](https://github.com/wesdyqq/ferrite/compare/v0.3.2...v0.3.3)

## Source

[Build instructions](docs/BUILD.md) · [Rattle control logic](src/player.rt) · [C application](player/app.c) · [Latest release](https://github.com/wesdyqq/ferrite/releases/latest)

Ferrite is distributed under the [GNU GPL v3](LICENSE). It uses the [EchoPod engine and its dependencies](https://github.com/BasilSkyWalk/echopod/blob/a2f48f041e36f9ddc79a0ab2150e5d896b38b142/CREDITS.md). See the release for third-party notices.
