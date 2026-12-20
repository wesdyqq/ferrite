# Ferrite 0.1.0 · First playback build

**SNOWSKY Echo Mini 8 GB only · FRT010**

Browse folders on internal storage or microSD and play WAV, MP3, FLAC, Vorbis, Opus, AAC-LC and ALAC. This first experimental build includes the Rattle control layer and the EchoPod audio engine.

### Installation

Read [installation and recovery](https://github.com/wesdyqq/ferrite/blob/v0.1.0/docs/INSTALL.md) · [Инструкция на русском](https://github.com/wesdyqq/ferrite/blob/v0.1.0/docs/INSTALL.ru.md). Back up your files first. The 512 MB model is incompatible.

- `HIFIEC90.IMG` — the original update image, 5,242,884 bytes.
- `Ferrite-0.1.0-8GB.zip` — image, guides, licenses, captures and test report.
- `sources.tar.gz` — corresponding firmware sources with the pinned EchoPod engine.
- `SHA256SUMS` — checksums for all uploaded assets.

Image SHA-256: `1042ef9728b8f2253f5f61cdaabbc267a88ed2aa69793494860621381e17ee13`

**Validation:** rebuilt byte-for-byte from this version’s source. `board-report.txt` records the emulated ARM run. Physical operation of this version has not been confirmed.

## Source

[Build instructions](docs/BUILD.md) · [Rattle control logic](src/player.rt) · [C application](player/app.c) · [Latest release](https://github.com/wesdyqq/ferrite/releases/latest)

Ferrite is distributed under the [GNU GPL v3](LICENSE). It uses the [EchoPod engine and its dependencies](https://github.com/BasilSkyWalk/echopod/blob/a2f48f041e36f9ddc79a0ab2150e5d896b38b142/CREDITS.md). See the release for third-party notices.
