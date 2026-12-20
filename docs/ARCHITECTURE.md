# Ferrite 0.4.0 · FRT040

## Two targets, one player

[`src/player.rt`](../src/player.rt) contains the small integer decisions shared by the device and SDL. Rattle emits binary MIR. [`tools/thumb.py`](../tools/thumb.py) translates a restricted subset of MIR `178810e5606b0129` to LLVM IR. LLVM emits a Cortex‑M3 Thumb‑2 object or an x86‑64 host object. This translation is outside Rattle’s verified backend; the firmware has no AnTT proof.

The C layer owns hardware calls and state. EchoPod builds with `ECHO_ENGINE_ONLY` and `ECHO_INTERFACE=ferrite`. CMake generates integration units in the build tree for the power gate, internal storage, USB handoff, update completion and image checkpoints. The pinned checkout stays clean.

## Audio before pixels

The [player](../player/app.c) calls `hal_audio_play()` before reading tags. The [artwork worker](../player/media.c) yields during JPEG, PNG and inflate work. It has a 69 KiB arena and a 9 KiB stack on the application processor. The other core retains its audio memory. Switching tracks discards stale work. A 112 × 112 [grid](../player/grid.c) keeps image decoding independent of full source dimensions.

The [renderer](../player/display.c) groups 320 × 10 strips into 40-row transfers and compares row hashes. Its 25,600-byte output buffer is shared with visualizer updates. The [visualizer](../player/wave.c) uses a 512-sample integer FFT, both stereo channels, eight bands and cubic interpolation. It targets 60 updates per second; that is not a measured physical panel rate.

## Persistent state

[`player/state.c`](../player/state.c) keeps independent alternating records for settings and resume (2 × 512 bytes) and favorites (2 × 8,192 bytes). The newest valid sequence wins. Writes are read back before being accepted. Checkpoints include shutdown, USB entry and a settled pause or stop. On resume the player checks the path and size, then waits for Play to reopen the decoder.

The computer keeps ownership of USB volumes until every exposed drive has been ejected and the last response has finished. Back reports outstanding volumes. It cannot flush the host’s filesystem cache.

## Build measurements

| FRT040 | Bytes |
|---|---:|
| AP code | 153,444 / 157,292 |
| AP `.data` + `.bss` | 208,656 |
| AP `.noinit` | 79,960 |
| Remaining `DATA_RAM` | 6,296 |
| Largest active language pack | 8,742 / 12,288 |
| Update container | 5,242,884 |

These are separate linker regions, not a total SRAM figure. The audio modules, overlays and stack have their own allocations. See also the [display design notes in Russian](DESIGN.md).
