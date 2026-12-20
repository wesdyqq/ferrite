# Ferrite 0.3.0 · Favorites, resume and playback modes

**SNOWSKY Echo Mini 8 GB only · FRT030**

Save favorites, volume, EQ and playback position on internal storage. Use double taps to change tracks, hold to seek, or switch between normal, repeat all, shuffle and repeat one.

### Installation

Read [installation and recovery](https://github.com/wesdyqq/ferrite/blob/v0.3.0/docs/INSTALL.md) · [Инструкция на русском](https://github.com/wesdyqq/ferrite/blob/v0.3.0/docs/INSTALL.ru.md). Back up your files first. The 512 MB model is incompatible.

- `HIFIEC90.IMG` — the original update image, 5,242,884 bytes.
- `Ferrite-0.3.0-8GB.zip` — image, guides, licenses, captures and test report.
- `sources.tar.gz` — corresponding firmware sources with the pinned EchoPod engine.
- `SHA256SUMS` — checksums for all uploaded assets.

Image SHA-256: `203e92383b73e65455dc1b29ae9e2ffcb607cadcda511c3064fc365fd17ed951`

**Validation:** rebuilt byte-for-byte from this version’s source. `board-report.txt` records the emulated ARM run. Playback was also confirmed on a physical 8 GB player.

[Compare v0.2.0 → v0.3.0](https://github.com/wesdyqq/ferrite/compare/v0.2.0...v0.3.0)

## Source

[Build instructions](docs/BUILD.md) · [Rattle control logic](src/player.rt) · [C application](player/app.c) · [Latest release](https://github.com/wesdyqq/ferrite/releases/latest)

Ferrite is distributed under the [GNU GPL v3](LICENSE). It uses the [EchoPod engine and its dependencies](https://github.com/BasilSkyWalk/echopod/blob/a2f48f041e36f9ddc79a0ab2150e5d896b38b142/CREDITS.md). See the release for third-party notices.
