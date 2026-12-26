# Ferrite 0.7.0 · FRT070 — private 8 GB test image

No release or hardware sign-off. The container is dated 2026-12-26. Identify the test build by SHA-256:

`9806254aecf06ab01a008b5032b84858c86fc020766097687d9f32061431d0cb`

This revision replaces the walk on every boot with a committed directory and adds persistent 64×64 art. The first open upgrades the old cache. Hold Play in Albums to refresh manually.

## Changelog

* Boot uses five contiguous synchronous writes (40/40/40/40/10 rows) instead of hashing and issuing up to 17 independent strip writes. The board HAL wakes the panel, sets the window and writes pixels directly over GPIO. There is no outstanding LCD DMA when `bus_pixels` returns. `hal_display_present` is empty on this board. No TE/vblank fence was found. Reducing the time between strips addresses one source of skew; physical scanout tearing remains unverified.
* Boot records up to 16 timestamped events. Three lines scroll during the interruptible 800 ms splash after Power confirmation and hardware setup. Wavefronts continue until handoff.
* Shutdown checkpoints once, primes a sleeping LCD with PWM off and restores brightness. The text and green cursor stay fixed. Only the two strips containing the contracting rule redraw during the 420 ms animation. The final frame remains for one interval. Idle and critical-battery cutoffs keep their direct path.
* The USB storage and DAC manufacturer and product descriptors return `Ferrite`. SCSI INQUIRY now reports `Ferrite ` (eight bytes including padding). The overlay, scrobbler client, simulator titles and supplemental language packs use the same name. VID/PID and serial behavior are unchanged. `make usb-check` exercises the generated descriptor handlers, SCSI reply and image strings.
* The earlier gate explicitly accepted VBUS instead of a key hold. The board records `usb_power`, `key_down` and hold GPIO state; these do not identify a PMIC reset cause. With VBUS alone the AP now waits in WFI with watchdog service before input, panel setup or app launch. Unplug requests latch release; Power starts normally. After a running shutdown on VBUS the existing parked loop retains the initialized AP. USB discovery is suppressed during shutdown and parking. No charge-controller register changes. Neither actual charging current nor thermal behavior was measured. Ferrite's existing picker exposes mass storage, DAC and charging; MTP is present in upstream code only.
* The five-sleeve reel opens in 180 ms and retargets from the last displayed position in 60–120 ms. Rattle handles phase, fade, easing, scaling and quadrants. The five 8192-byte buffers borrow three regions of the unpublished playback image, one USB notice buffer and the top of the decoder arena. PCM storage is unchanged. The two larger fonts use the resident CRC area, with an 8-pixel fallback.

## Catalogue

Open Albums. A missing or invalid snapshot, change in microSD presence, or USB storage change notification triggers a walk. A different card with the same presence and edits made outside the player require a manual refresh. Leaving during a walk cancels it. The next open reuses valid records and rebuilds the directory. The old host tool and `albums.bin` are unused.

The media coroutine yields between entries and parser reads. ARM uses a 1.5 ms checkpoint interval and a 35 ms playback buffer guard. Synchronous FAT operations can still stall. The reel checks cached images before decoding. It saves the first successful cover early and replaces it with a mosaic after four distinct covers or the last track. Leaving early can preserve just the first cover. Artist entries reuse the first album's cached sleeve. A cache miss uses a 64px decode with 53 KiB workspace; very large images may fail. Playback retains the 112px decoder and full 69 KiB arena.

`/.ferrite/index.bin` grows in 64 KiB increments. The first 64 KiB holds compact group descriptors, track order and a checksummed snapshot header committed last. Then come 512-byte track records and 8704-byte image slots allocated in encounter order. Each slot contains an epoch/album key, pixel checksum and RGB565 data. A manual walk invalidates the snapshot and art; tag reuse checks traversal position, path, size, timestamp and checksum. Same-size edits with identical timestamps may be missed. Stale paths may remain in unused sectors. Delete only `index.bin` while mounted to force a clean rebuild, then safely eject.

Limits: 10,000 songs, 1200 album groups, 14 open directory levels including root, paths under 256 bytes. Hidden files and overlong paths are skipped. Capacity and cache write failures display an index error. Albums and artists follow discovery order. Grouping uses 32-bit hashes of shortened labels (album artist preferred, folder fallback); collisions can merge groups. Within a group, track numbers 0–255 order the queue, ties follow filesystem order. Disc numbers are ignored. Artist selection jumps to its first album. Resume restores track and position, not queue boundaries.

## Verification boundary

`make visual-proof` checks the Rattle visual contracts, including termination and bounds on the new loops. `make visual-check` compares retained behavior with the C reference and checks all 801 integer boot ages, clipped sleeves at sizes 2–80, mosaic tiles and missing resident fonts. Tests of pixel equivalence are separate from safety proofs.

`cd visual && bazel build //thumb:emit` builds an experimental Rattle generator. Its total `leaf` maps three normalized op IDs to packed Thumb halfwords or returns zero for unsupported IDs. `thumb/proofs/Leaf.antt` relates the modeled result for each encoding to `RattleLanguage.Operators.binary_value` for wrapping u32 add/sub/mul. Inputs occupy r0/r1. The model observes r0 and recognizes the BX LR suffix. It trusts the instruction interpretation. It does not formalize flags, PC transitions, memory, stack, branches, register allocation, interrupts, AAPCS calls, MIR parsing, linking or the C boundary. Proof checking trusts AnTT and Rattle's logic and toolchain. The printing driver and Unicorn are outside the equivalence statement. No firmware function has been switched over; the existing LLVM translators remain trusted.

## Measurements

Rebuilding `d669aa1` reproduced the released SHA-256 `a29fff167264c2fbda63f4abb7d9e9db5081f280e4b3a5202bee3c4cf3d19cc8`. Sizes in bytes:

| Section | Release | Test |
|---|---:|---:|
| AP .code | 153528 | 157024 |
| .data + .bss | 190492 | 195928 |
| .noinit | 79960 | 79960 |
| Free DATA_RAM after alignment | 24456 | 19024 |
| HIGH_RAM | 66652 | 66652 |
| Resident | 13140 | 17716 |
| Container | 5242884 | 5242884 |

SDL headless, ten runs per script, host microseconds **p50/p95/p99/max**, virtual 16 ms ticks. No sampled draw exceeded 16.67 ms. The times exclude physical input, LCD scanout and analog/audio buffer latency.

| Sample | Prior test 933eb6a | Current |
|---|---|---|
| Boot draw, navigation script | 28/42/134/222 | 29/44/149/182 |
| Menu draw | 37/54/60/63 | 38/51/62/73 |
| Tap release to menu frame | 43/64/73/73 | 39/49/54/54 |
| Shutdown draw | 28/33/42/55 | 4/4/33/34 |
| Playback view | 67/95/109/150 | 69/90/98/127 |
| `hal_audio_play` call, 30 samples | 14/37/47/47 | 14/31/36/36 |
| Album navigation script, all views | — | 41/56/77/115 |

SDL first view at +800 ms. Shutdown first-to-last draw went from 608 to 432 ms. Some sampled menu and playback times increased. The test does not establish absence of regression.

EchoEmu reached the menu with 48 boot frames and a 1492/16384 byte main-stack watermark. The separate ARM index test started with a synthetic FAT32 eMMC containing one WAV, no index and no microSD. It observed one album, one artist, one track, writes inside the data volume and `hal_audio_play` on selection. That test stops at the call and does not measure sound output or the coroutine's stack usage.

12 albums with 256px PNGs, three long scrolls per 1150-frame headless run. Previous/current cold host time 508/97 ms; five warm runs median 498/38 ms, max 505/41 ms. Warm decoder starts fell from 149 to zero. This includes process startup and all simulated frames. These measurements preceded the USB-only branding changes.

10,000 header-only WAV paths in 1000 directories on two mounts. One 2500-frame SDL process per case: cold 0.246 s, unchanged 0.012 s, manual refresh with one replacement 0.067 s. Unchanged cache mtime verified. No physical library-open, underrun, gap, FPS or input measurements. The two leaf generators each used four bytes and two executed instructions per operation on 1036 input pairs per op in Unicorn.

### Reproduce from the project root

The board harness lives in the adjacent EchoEmu checkout. `board-check` creates a build-local copy of its version-specific validator with the expected tag and minor number updated. All CRC, segment and vector checks remain enabled. The harness does not model LCD scanout, charging current, host enumeration or the radio.

```sh
make device sim visual-check visual-proof usb-check
.venv/bin/python tools/library_check.py
.venv/bin/python tools/index_bench.py
.venv/bin/python tools/sim_bench.py /path/to/built/933eb6a
.venv/bin/python tools/reel_bench.py /path/to/built/933eb6a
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
- [ ] Открыть «Альбомы» без подготовки на ПК, дождаться счётчика и ленты. Удержать Menu для исполнителей. Проверить одинаковые, разные и битые обложки, быстрые реверсы и переход через край. Сравнить первую и повторную загрузку после перезапуска.
- [ ] Под нагрузкой проверить переходы треков, звук через кабель, Bluetooth и DAC, отсутствие пропусков. Отдельно проверить медленную microSD и длинные имена. Не публиковать до проверки.
