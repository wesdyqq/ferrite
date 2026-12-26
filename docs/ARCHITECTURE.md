# Ferrite architecture

For changes after the release, see [the development notes](NEXT.md). The current build places mono10 and mono12 in resident storage and retains mono8 as a fallback. The original size table below predates the final release link; use the reproduced baseline in NEXT.md for comparisons.

## Two targets, one player

[`firmware/app/player.rt`](../firmware/app/player.rt) contains the small integer decisions shared by the device and SDL. Rattle emits binary MIR. [`compiler/llvm/player.py`](../compiler/llvm/player.py) translates a restricted subset of MIR `178810e5606b0129` to LLVM IR. LLVM emits a Cortex‑M3 Thumb‑2 object or an x86‑64 host object. The [native Thumb backend](../compiler/thumb/README.md) has its own proofs and tests. Neither firmware target links it.

## Where changes belong

* `firmware/app` coordinates events, playback and preferences. `firmware/media` owns the catalogue, image decoding and the shared worker. The private headers `index_scan.h` and `album_draw.h` are included by `media.c` and `display.c` respectively.
* `firmware/ui` composes screens and talks to the display. Pixel and motion routines live in `visual/src` beside their `visual/proofs`. Changes to the C boundary must update both `visual/EXPORTS` and `firmware/include/visual.h`.
* `firmware/board` contains the device-only overlay entry and integration headers used by generated translation units. `firmware/assets` contains inputs to the generators in `tools`, including the font licenses.
* Keep per-package proofs and differential checks with their Rattle code. Use `tests` for integration scenarios crossing components and `bench` for end-to-end timing. The old FAL2 catalogue builder is a regression fixture in `tests/sim`; the player builds its own index.
* `Makefile` drives the build from the root. `CMakeLists.txt` integrates the engine. `MODULE.bazel` selects a shared Rattle checkout. Generated files belong under `build/` or Bazel's output directories.

The C layer owns hardware calls and state. EchoPod builds with `ECHO_ENGINE_ONLY` and `ECHO_INTERFACE=ferrite`. CMake generates integration units in the build tree for the power gate, internal storage, USB handoff, update completion and image checkpoints. The pinned checkout stays clean.

## Audio before pixels

The [player](../firmware/app/app.c) calls `hal_audio_play()` before reading tags. The [artwork worker](../firmware/media/media.c) yields during JPEG, PNG and inflate work. It has a 69 KiB arena and a 9 KiB stack on the application processor. The other core retains its audio memory. Switching tracks discards stale work. The [grid](../firmware/media/grid.c) decodes to 112 × 112 for playback and 64 × 64 for the reel.

The [renderer](../firmware/ui/display.c) groups 320 × 10 strips into 40-row transfers and compares row hashes. Its 25,600-byte output buffer is shared with visualizer updates. The visualizer uses a 512-sample integer FFT, both stereo channels, eight bands and cubic interpolation. It targets 60 updates per second; that is not a measured physical panel rate.

## The visual subsystem in Rattle

The Rattle crate [`visual/`](../visual/src/lib.rt) handles rasterization, UTF-8, text, FFT, curves, motion, the reel, waves and row hashes. `firmware/ui/display.c` handles layout, HAL calls and translations. A glyph missing from the atlases is returned through `pending[]` and drawn by the engine's `text_draw`. The [C ABI](../firmware/include/visual.h) represents each slice as a `(pointer, length)` pair. Each [export](../visual/EXPORTS) is named `rt_NAME`.

`make visual-proof` (`bazel build //visual:visual`) checks contracts with AnTT for the Cortex-M3's 32-bit `usize`: array bounds, strict arithmetic, loop termination and functional contracts such as `fill_span`. Nonlinear bounds are lemmas in [`visual/proofs/Bounds.antt`](../visual/proofs/Bounds.antt).

The production step from MIR to machine code is trusted. [`compiler/llvm/visual.py`](../compiler/llvm/visual.py) translates MIR to LLVM IR, refusing unsupported operations, mapping strict arithmetic to `nsw`/`nuw` and marking functions `"no-builtins"`. `make visual-check` compares the host object with Ferrite 0.5.0's C on 2.2 million cases. [`visual/bench/cycles.py`](../visual/bench/cycles.py) runs the ARM object and C reference in Unicorn, comparing outputs and counting instructions.

## Persistent state

[`firmware/app/state.c`](../firmware/app/state.c) keeps independent alternating records for settings and resume (2 × 512 bytes) and favorites (2 × 8,192 bytes). The newest valid sequence wins. Writes are read back before being accepted. Checkpoints include shutdown, USB entry and a settled pause or stop. On resume the player checks the path and size, then waits for Play to reopen the decoder.

Favorite changes are committed immediately. The selected path is copied before moving packed entries. On failure Ferrite reverses the move without allocating a second table. Only a verified write publishes new offsets and a success notice. Bluetooth addresses and names, the power preference and the independent DAC volume occupy previously reserved bytes in the settings record.

## Connections

The [USB picker](../firmware/app/usb.c) runs the playback loop while the board waits for a decision. A host timeout selects charge only. Storage and UAC1 stop the decoder and suspend Bluetooth before loading the USB overlay. The computer keeps ownership of USB volumes until every exposed drive has been ejected and the last response has finished. Back reports outstanding volumes. It cannot flush the host’s filesystem cache.

The [radio controller](../firmware/app/bluetooth.c) snapshots up to six scan results by address and keeps four recent connections. It waits for a confirmed link before saving, holds playback for 600 ms while opening the wireless path and pauses if that path disconnects. Jack sensing is unavailable during wireless output and briefly after changing routes.

[FiiO](https://fiio.com/echomini_parameters) specifies SBC transmission. The external module has its own stack. [The board driver](https://github.com/BasilSkyWalk/echopod/blob/a2f48f041e36f9ddc79a0ab2150e5d896b38b142/docs/hardware.md) routes analogue audio **from** the DAC to the module. [UART1 commands](https://github.com/BasilSkyWalk/echopod/blob/a2f48f041e36f9ddc79a0ab2150e5d896b38b142/platform/device/logic/bt_module.c) control discovery, links and streaming at 115200 baud. Neither a reverse audio path nor an A2DP Sink command is documented. The interface exposes no OBEX Object Push endpoint or incoming file data channel. A [comparison of stock firmware](https://ap30.ensui.dev/related/snowsky_echo_mini) also found only transmit-side Bluetooth strings. Identifying additional module firmware features would require a protocol specification or hardware captures.

## Build measurements

Remaining `DATA_RAM` was measured on FRT060; the other rows are from FRT050 and were not re-measured.

| FRT060 | Bytes |
|---|---:|
| AP code | 147,508 / 157,292 |
| AP `.data` + `.bss` | 190,500 |
| AP `.noinit` | 79,960 |
| Remaining `DATA_RAM` | 24,456 |
| Playback `HIGH_RAM` | 66,652 / 72,192 |
| USB overlay with `.bss` | 63,348 / 72,192 |
| Resident tables | 13,140 / 18,432 |
| Largest active language pack | 9,992 / 12,288 |
| Update container | 5,242,884 |

The linker aligns `.noinit` to eight bytes after `.bss`. Fetch reports AP data headroom, not total SRAM. Playback and USB reuse the same `HIGH_RAM` window. The 40-row LCD buffer lives there during playback; USB messages use a separate 10-row buffer in `DATA_RAM`. The three terminal fonts are bit-packed. The largest lives in the CRC-checked resident tables, with a smaller built-in font as fallback. The PCM ring remains 112,000 bytes. See also the [display design notes in Russian](DESIGN.md).
