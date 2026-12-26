# Ferrite 0.7.0 · FRT070 — private 8 GB test image

No release or hardware sign-off. The container is dated 2026-12-26. Identify the test build by SHA-256:

`cdecfe3af8e73c3d9744bed7f722cf3fb494a7ebd727ba187b1c3a4504447c4f`

The previous FRT070 test required a host-built catalogue. It displayed “No music” on hardware without that file. This revision scans on the player and changes the splash/shutdown targets from 850/1000 to 1200/600 ms.

## Changelog

* Boot uses five contiguous synchronous writes (40/40/40/40/10 rows) instead of hashing and issuing up to 17 independent strip writes. The board HAL wakes the panel, sets the window and writes pixels directly over GPIO. There is no outstanding LCD DMA when `bus_pixels` returns. `hal_display_present` is empty on this board. No TE/vblank fence was found. Reducing the time between strips addresses one source of skew; physical scanout tearing remains unverified.
* Boot records up to 12 timestamped events, including input, display, overlay, mixer and language setup. At most three lines are visible. The 1200 ms splash follows Power confirmation and hardware setup. Seven wavefronts cover the interval, 37 pixels apart. Input interrupts boot.
* Shutdown checkpoints once before animation, primes the sleeping LCD with PWM off, restores the configured backlight, then measures `HALT_MS` (600) from the HAL clock. The endpoint is explicitly drawn and retained for a frame before blanking. The idle and critical-battery cutoffs keep their direct path. List positions, marquees, FFT smoothing, boot, shutdown and the reel use clock deltas. There is no optical feedback from the display.
* The earlier gate explicitly accepted VBUS instead of a key hold. The board records `usb_power`, `key_down` and hold GPIO state; these do not identify a PMIC reset cause. With VBUS alone the AP now waits in WFI with watchdog service before input, panel setup or app launch. Unplug requests latch release; Power starts normally. After a running shutdown on VBUS the existing parked loop retains the initialized AP. USB discovery is suppressed during shutdown and parking. No charge-controller register changes. Neither actual charging current nor thermal behavior was measured. Ferrite's existing picker exposes mass storage, DAC and charging; MTP is present in upstream code only.
* Album/artist browsing uses a five-record sliding cache. Rattle handles phase, fade, easing, scale and clipped thumbnail pixels. C owns key events, navigation, HAL and layout. The repeat intervals remain 210/140/90/55 ms. Reversals retarget the last displayed position. The two larger fonts use the resident CRC area, with an 8-pixel fallback. Peak artwork and PCM buffers remain separate from the sleeve cache.

## Catalogue

Open Albums. The first visit after startup or USB storage release walks internal storage and microSD. Leaving during the scan cancels it; reopening restarts the walk and reuses valid records. After a successful scan the directory stays available for this session. Restart after swapping a card. The old host tool and its `albums.bin` are no longer used by firmware.

The worker shares the existing media coroutine, stack and 69 KiB arena with artwork decoding. It yields between directory entries and parser reads; ARM uses a 1.5 ms checkpoint interval and a 35 ms playback buffer guard. A synchronous FAT call can still take longer. Playback metadata is reloaded when leaving the browser. Artwork is decoded on demand, with five RAM slots. The first four distinct downsampled covers form a mosaic; artist entries show the first track's artwork. The on-disk cache holds metadata only.

`/.ferrite/index.bin` on internal storage grows in 64 KiB increments. Its first 64 KiB holds compact group descriptors and a permutation of track IDs. Each following 512-byte record holds path, size, modification stamp, album, artist, track number and checksum. Entries are validated by traversal position, path, size, timestamp and checksum. Reordering files can invalidate subsequent entries. Same-size edits with identical timestamps may be missed. Group pages are reconstructed each scan. Interrupted writes can be rebuilt. Stale paths may remain in unused sectors. Delete only `index.bin` while mounted to force refresh, then safely eject.

Limits: 10,000 songs, 1200 album groups, 14 open directory levels including root, paths under 256 bytes. Hidden files and overlong paths are skipped. Capacity and cache write failures display an index error. Albums and artists follow discovery order. Grouping uses 32-bit hashes of shortened labels (album artist preferred, folder fallback); collisions can merge groups. Within a group, track numbers 0–255 order the queue, ties follow filesystem order. Disc numbers are ignored. Artist selection jumps to its first album. Resume restores track and position, not queue boundaries.

## Verification boundary

`make visual-proof` checks the Rattle visual contracts, including termination and bounds on the new loops. `make visual-check` compares retained behavior with the C reference and checks all 1201 integer boot ages, clipped sleeves at sizes 2–80 and missing resident fonts. Tests of pixel equivalence are separate from safety proofs.

`cd visual && bazel build //thumb:emit` builds an experimental Rattle generator. Its total `leaf` maps three normalized op IDs to packed Thumb halfwords or returns zero for unsupported IDs. `thumb/proofs/Leaf.antt` relates the modeled result for each encoding to `RattleLanguage.Operators.binary_value` for wrapping u32 add/sub/mul. Inputs occupy r0/r1. The model observes r0 and recognizes the BX LR suffix. It trusts the instruction interpretation. It does not formalize flags, PC transitions, memory, stack, branches, register allocation, interrupts, AAPCS calls, MIR parsing, linking or the C boundary. Proof checking trusts AnTT and Rattle's logic and toolchain. The printing driver and Unicorn are outside the equivalence statement. No firmware function has been switched over; the existing LLVM translators remain trusted.

## Measurements

Rebuilding `d669aa1` reproduced the released SHA-256 `a29fff167264c2fbda63f4abb7d9e9db5081f280e4b3a5202bee3c4cf3d19cc8`. Sizes in bytes:

| Section | Release | Test |
|---|---:|---:|
| AP .code | 153528 | 155632 |
| .data + .bss | 190492 | 209860 |
| .noinit | 79960 | 79960 |
| Free DATA_RAM after alignment | 24456 | 5088 |
| HIGH_RAM | 66652 | 66652 |
| Resident | 13140 | 17716 |
| Container | 5242884 | 5242884 |

SDL headless, ten runs per script, host microseconds **p50/p95/p99/max**, virtual 16 ms ticks. No sampled draw exceeded 16.67 ms. The times exclude physical input, LCD scanout and analog/audio buffer latency.

| Sample | Release | Test |
|---|---|---|
| Boot draw, navigation script | 68/94/198/246 | 34/44/161/189 |
| Menu draw | 45/63/83/92 | 46/62/69/73 |
| Tap release to menu frame | 45/66/80/80 | 52/73/75/75 |
| Shutdown draw | 35/42/44/94 | 34/43/53/70 |
| Playback view | 84/129/145/290 | 81/109/136/186 |
| `hal_audio_play` call, 30 samples | 19/46/50/50 | 19/37/51/51 |
| Album navigation script, all views | — | 49/57/79/140 |

Scripted input interrupts the new splash at +1168 ms. Shutdown first-to-last draw went from 240 to 608 ms (37 frames). Some tail latencies increased in these samples. The test does not establish absence of regression.

EchoEmu reached the menu with 72 boot frames, 280,316,473 instructions and a 1492/16384 byte main-stack watermark. The separate ARM index test started with a synthetic FAT32 eMMC containing one WAV, no index and no microSD. It observed one album, one artist, one track, writes inside the data volume and `hal_audio_play` on selection. That test stops at the call and does not measure sound output or the coroutine's stack usage.

10,000 synthetic header-only WAV paths in 1000 directories split between two mounts. One 2500-frame headless SDL process per case, including startup: cold 0.301 s, unchanged 0.081 s, one replacement 0.082 s. Unchanged cache mtime verified. Index 5,242,880 bytes. No physical library-open, underrun, gap, FPS or input measurements. The two leaf generators each used four bytes and two executed instructions per operation on 1036 input pairs per op in Unicorn. No whole-renderer native comparison is possible yet.

### Reproduce from the project root

The board harness lives in the adjacent EchoEmu checkout. `board-check` creates a build-local copy of its version-specific validator with the expected tag and minor number updated. All CRC, segment and vector checks remain enabled. The harness does not model LCD scanout, charging current, host enumeration or the radio.

```sh
make device sim visual-check visual-proof
.venv/bin/python tools/library_check.py
.venv/bin/python tools/index_bench.py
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
- [ ] Открыть «Альбомы» без подготовки на ПК, дождаться счётчика и ленты. Удержать Menu для исполнителей. Проверить одинаковые, разные и битые обложки, быстрые реверсы и переход через край. Сравнить первую и повторную загрузку после перезапуска.
- [ ] Под нагрузкой проверить переходы треков, звук через кабель, Bluetooth и DAC, отсутствие пропусков. Отдельно проверить медленную microSD и длинные имена. Не публиковать до проверки.
