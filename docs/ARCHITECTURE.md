# Ferrite 0.6.0-re:rendering · FRT060

For changes after the release, see [the development notes](NEXT.md). The current build places mono10 and mono12 in resident storage and retains mono8 as a fallback. The original size table below predates the final release link; use the reproduced baseline in NEXT.md for comparisons.

## Two targets, one player

[`src/player.rt`](../src/player.rt) contains the small integer decisions shared by the device and SDL. Rattle emits binary MIR. [`tools/thumb.py`](../tools/thumb.py) translates a restricted subset of MIR `178810e5606b0129` to LLVM IR. LLVM emits a Cortex‑M3 Thumb‑2 object or an x86‑64 host object. This translation is outside Rattle’s verified backend; the firmware has no AnTT proof.

The C layer owns hardware calls and state. EchoPod builds with `ECHO_ENGINE_ONLY` and `ECHO_INTERFACE=ferrite`. CMake generates integration units in the build tree for the power gate, internal storage, USB handoff, update completion and image checkpoints. The pinned checkout stays clean.

## Audio before pixels

The [player](../player/app.c) calls `hal_audio_play()` before reading tags. The [artwork worker](../player/media.c) yields during JPEG, PNG and inflate work. It has a 69 KiB arena and a 9 KiB stack on the application processor. The other core retains its audio memory. Switching tracks discards stale work. A 112 × 112 [grid](../player/grid.c) keeps image decoding independent of full source dimensions.

The [renderer](../player/display.c) groups 320 × 10 strips into 40-row transfers and compares row hashes. Its 25,600-byte output buffer is shared with visualizer updates. The visualizer uses a 512-sample integer FFT, both stereo channels, eight bands and cubic interpolation. It targets 60 updates per second; that is not a measured physical panel rate.

## The visual subsystem in Rattle

The pixel work lives in the Rattle crate [`visual/`](../visual/src/lib.rt): rectangle fills and XOR, glyph rasterizing, UTF-8, the Japanese atlas lookup, label widths and text, the FFT with band smoothing and the curve, the curve's rows, marquee timing, smoothstep, the EQ spline, the boot screen's distance field, waves and eye, string hashes and the row-hash frame diff. `player/display.c` keeps the screen layout, HAL calls, i18n strings and EchoPod's fallback font; a glyph that no atlas has is returned through `pending[]` and drawn by the engine's `text_draw`. [`player/visual.h`](../player/visual.h) declares the C ABI: each slice is a `(pointer, length)` pair and each export, listed in [`visual/EXPORTS`](../visual/EXPORTS), is named `rt_NAME`.

`make visual-proof` (Bazel, `cd visual && bazel build //:visual`) checks every contract with AnTT for a 32-bit `usize`, the Cortex-M3's: array bounds, the absence of overflow in strict arithmetic, termination of every loop, the contracts of each function, and `fill_span`'s functional contract (exactly the span changes). Nonlinear bounds are lemmas in [`visual/proofs/Bounds.antt`](../visual/proofs/Bounds.antt). Where C relied on two's-complement `unsigned` or `int16` truncation, the Rattle code says so with `wrapping_*` and `as`, so it matches C bit for bit.

What the proof does not cover: equivalence with the C it replaced, beyond those contracts, rests on tests; and the step from MIR to machine code is trusted. [`tools/mir2llvm.py`](../tools/mir2llvm.py) translates MIR to LLVM IR, refusing anything it does not support, mapping strict operations to `nsw`/`nuw` and marking functions `"no-builtins"`, since the board has no libc; LLVM then emits Thumb‑2. To check that step, `make visual-check` compares the host object with Ferrite 0.5.0's C on 2.2 million cases, and [`visual/bench/cycles.py`](../visual/bench/cycles.py) runs the ARM object and the C side by side in Unicorn, comparing every output byte and counting instructions.

## Persistent state

[`player/state.c`](../player/state.c) keeps independent alternating records for settings and resume (2 × 512 bytes) and favorites (2 × 8,192 bytes). The newest valid sequence wins. Writes are read back before being accepted. Checkpoints include shutdown, USB entry and a settled pause or stop. On resume the player checks the path and size, then waits for Play to reopen the decoder.

Favorite changes are committed immediately. The selected path is copied before moving packed entries. On failure Ferrite reverses the move without allocating a second table. Only a verified write publishes new offsets and a success notice. Bluetooth addresses and names, the power preference and the independent DAC volume occupy previously reserved bytes in the settings record.

## Connections

The [USB picker](../player/usb.c) runs the playback loop while the board waits for a decision. A host timeout selects charge only. Storage and UAC1 stop the decoder and suspend Bluetooth before loading the USB overlay. The computer keeps ownership of USB volumes until every exposed drive has been ejected and the last response has finished. Back reports outstanding volumes. It cannot flush the host’s filesystem cache.

The [radio controller](../player/bluetooth.c) snapshots up to six scan results by address and keeps four recent connections. It waits for a confirmed link before saving, holds playback for 600 ms while opening the wireless path and pauses if that path disconnects. Jack sensing is unavailable during wireless output and briefly after changing routes.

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
