# Ferrite 0.7.0 · FRT070 — private 8 GB test image

No release or hardware sign-off. The container is dated 2026-12-26. Identify the test build by SHA-256:

`b58d4393de20980254f2ce87183ff8239bd7dec6d5d3818447e1864d8f8d91ee`

## Changelog

* Boot uses five contiguous synchronous writes (40/40/40/40/10 rows) instead of hashing and issuing up to 17 independent strip writes. The board HAL wakes the panel, sets the window and writes pixels directly over GPIO. There is no outstanding LCD DMA when `bus_pixels` returns. `hal_display_present` is empty on this board. No TE/vblank fence was found. Reducing the time between strips addresses one source of skew; physical scanout tearing remains unverified.
* Clock, watchdog, power confirmation, input, display and glyph setup precede app initialization. Up to 32 real timestamped events are captured, including journal selection, overlay validation, mixer configuration, radio preference, language and battery guard. Playback of the log is paced over the splash; timestamps record execution time. A setting applied does not imply a peripheral acknowledged it. The splash remains 850 ms **after** the Power hold and hardware setup. Seven wavefronts cover the entire interval, 37 pixels apart. Input still interrupts boot.
* Shutdown checkpoints once before animation, primes the sleeping LCD with PWM off, restores the configured backlight, then measures `HALT_MS` (1000) from the HAL clock. The endpoint is explicitly drawn and retained for a frame before blanking. The idle and critical-battery cutoffs keep their direct path. List positions, marquees, FFT smoothing, boot, shutdown and the reel use clock deltas. There is no optical feedback from the display.
* The earlier gate explicitly accepted VBUS instead of a key hold. The board records `usb_power`, `key_down` and hold GPIO state; these do not identify a PMIC reset cause. With VBUS alone the AP now waits in WFI with watchdog service before input, panel setup or app launch. Unplug requests latch release; Power starts normally. After a running shutdown on VBUS the existing parked loop retains the initialized AP. USB discovery is suppressed during shutdown and parking. No charge-controller register changes. Neither actual charging current nor thermal behavior was measured. Ferrite's existing picker exposes mass storage, DAC and charging; MTP is present in upstream code only.
* Album/artist browsing uses a five-record sliding cache. Rattle handles phase, fade, easing, scale and clipped thumbnail pixels. C owns key events, navigation, HAL and layout. The repeat intervals remain 210/140/90/55 ms. Reversals retarget the last displayed position. The two larger fonts use the resident CRC area, with an 8-pixel fallback. Peak artwork and PCM buffers remain separate from the sleeve cache.

## Catalogue

Install the existing requirements as in BUILD.md. On the computer run:

```sh
.venv/bin/python tools/library.py /mount/internal --card /mount/card
```

Use the actual drive roots. Omit the card option to publish only internal music. Always rerun after music changes, then eject. The optional lookup file is `/.ferrite/albums.bin` on internal storage. Removing only this file leaves the player journals intact. The host cache in `~/.cache/ferrite` includes private paths, tags and thumbnails. Remove it to force a full rebuild, including after replacing a drive at the same mount point.

The host walks filenames and stats on each invocation. SQLite caches tag results by path, size, mtime and sidecar stamp. Unchanged files skip parsing; same-size edits with identical timestamps may be missed. Changes republish the compact index by temporary file and rename. This is a host-assisted workflow; the device cannot refresh it independently. Host working memory grows with library size. Paths of 256 bytes or more are skipped. The reader caps track count at one million. Untagged tracks use folder and `—`; identical fallback keys can merge folders. Album artist takes precedence over track artist. Sort keys are artist, album, disc, track and path.

FAL2 little-endian: 20-byte header (magic, albums, tracks, stride, artists), 156-byte album records followed by artist records (80/64-byte title/artist, count, first, cover index), absolute path offsets plus sentinel, unique 40×40 RGB565 thumbnails and NUL-terminated UTF-8 paths. One image is fitted whole. Two or three unique thumbnails repeat in order to fill the grid; four or more use the first four. Missing images share a neutral disc. Identity is compared after downsampling. First four per album follow track order. No full-size image decode occurs while scrolling.

Metadata and thumbnail reads are scheduled outside drawing, with a 60 ms audio-buffer guard on ARM. Reads are synchronous HAL operations, up to 1024 thumbnail bytes per pass. Slow or fragmented media may stall an individual pass. No hard real-time guarantee. Play on an artist locates the first album; the reel still includes other artists. The queue is session-local; resume restores track and position, not album boundaries. There is no automatic dirty-volume detection or end-to-end file checksum.

## Verification boundary

`make visual-proof` checks the Rattle visual contracts, including termination and bounds on the new loops. `make visual-check` compares retained behavior with the C reference and checks all 851 integer boot ages, clipped sleeves at sizes 2–80 and missing resident fonts. Tests of pixel equivalence are separate from safety proofs.

`cd visual && bazel build //thumb:emit` builds an experimental Rattle generator. Its total `leaf` maps three normalized op IDs to packed Thumb halfwords or returns zero for unsupported IDs. `thumb/proofs/Leaf.antt` relates the modeled result for each encoding to `RattleLanguage.Operators.binary_value` for wrapping u32 add/sub/mul. Inputs occupy r0/r1. The model observes r0 and recognizes the BX LR suffix. It trusts the instruction interpretation. It does not formalize flags, PC transitions, memory, stack, branches, register allocation, interrupts, AAPCS calls, MIR parsing, linking or the C boundary. Proof checking trusts AnTT and Rattle's logic and toolchain. The printing driver and Unicorn are outside the equivalence statement. No firmware function has been switched over; the existing LLVM translators remain trusted.

## Measurements

Rebuilding `d669aa1` reproduced the released SHA-256 `a29fff167264c2fbda63f4abb7d9e9db5081f280e4b3a5202bee3c4cf3d19cc8`. Sizes in bytes:

| Section | Release | Test |
|---|---:|---:|
| AP .code | 153528 | 153040 |
| .data + .bss | 190492 | 209224 |
| .noinit | 79960 | 79960 |
| Free DATA_RAM after alignment | 24456 | 5728 |
| HIGH_RAM | 66652 | 66652 |
| Resident | 13140 | 17716 |
| Container | 5242884 | 5242884 |

SDL headless, ten runs per script, host microseconds **p50/p95/p99/max**, virtual 16 ms ticks. No sampled draw exceeded 16.67 ms. The times exclude physical input, LCD scanout and analog/audio buffer latency.

| Sample | Release | Test |
|---|---|---|
| Boot draw, navigation script | 67/87/182/220 | 38/42/162/197 |
| Menu draw | 45/78/118/129 | 46/55/67/75 |
| Tap release to menu frame | 45/69/110/110 | 46/56/60/60 |
| Shutdown draw | 34/38/41/41 | 34/42/86/135 |
| Playback view | 81/120/157/159 | 81/165/203/218 |
| `hal_audio_play` call, 30 samples | 18/36/44/44 | 15/41/76/76 |
| Album navigation script, all views | — | 50/68/128/200 |

Some tail latencies increased in these samples. The test does not establish absence of regression. Both builds reached first view at virtual +864 ms from splash. Shutdown first-to-last draw went from 240 to 1008 ms (61 frames). EchoEmu with prepared SRAM reached the menu at 246,715,996 instructions, 51 boot frames, 1484-byte stack watermark. The release report records 246,509,758 and 51 frames. This is an instruction budget, not physical boot time.

10,000 synthetic header-only WAV paths in 1000 directories, no covers, local host filesystem, five runs. Median/max seconds: cold 2.045/2.114, unchanged 0.351/0.356, one replacement 0.371/0.387. Index 408,280 bytes. No physical library-open, underrun, gap, FPS or input measurements. The two leaf generators each used four bytes and two executed instructions per operation on 1036 input pairs per op in Unicorn. No whole-renderer native comparison is possible yet.

### Reproduce from the project root

The board harness lives in the adjacent EchoEmu checkout. `board-check` creates a build-local copy of its version-specific validator with the expected tag and minor number updated. All CRC, segment and vector checks remain enabled. The harness does not model LCD scanout, charging current, host enumeration or the radio.

```sh
make device sim visual-check visual-proof
.venv/bin/python tools/library_check.py
.venv/bin/python tools/library_bench.py
.venv/bin/python tools/sim_bench.py /path/to/built/release/checkout
.venv/bin/python tools/boot_preview.py
(cd visual && bazel build //thumb:emit)
export PYTHONPATH=../echoemu:../echoemu/ferrite/tools
../echoemu/.venv/bin/python tools/thumb_check.py
make board-check
```

## Чек-лист для Echo Mini 8 GB

- [ ] Сверить SHA-256, сохранить музыку и `.ferrite`, подготовить возврат по [инструкции](INSTALL.ru.md). Не использовать на версии 512 МБ.
- [ ] Снять на высокой частоте кадров запуск от батареи: удержание, появление первой волны, непрерывные кольца и прокрутку до меню. Проверить стыки полос и запуск с картой и без неё.
- [ ] Подключить выключенный плеер к зарядке, затем отдельно к ПК. Дисплей должен оставаться тёмным. Проверить ток и рост заряда, отсутствие нагрева и перезапусков. Отключить кабель без нажатий.
- [ ] Включить удержанием Power при подключённом кабеле. Проверить выбор USB на ПК, зарядку, DAC и безопасное извлечение обоих накопителей. Выключить с кабелем, подождать, отключить, повторить.
- [ ] Проверить выключение с ярким экраном, после ручного гашения и тайм-аута. Не должно быть вспышки старого кадра. Сверить последний кадр, длительность и позицию после включения.
- [ ] Обновить индекс на ПК, открыть «Альбомы», удержать Menu для исполнителей. Проверить одинаковые, разные и битые обложки, быстрые реверсы и переход через край. Сравнить первую и повторную загрузку.
- [ ] Под нагрузкой проверить переходы треков, звук через кабель, Bluetooth и DAC, отсутствие пропусков. Отдельно проверить медленную microSD и длинные имена. Не публиковать до проверки.
