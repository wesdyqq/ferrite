# Building Ferrite

Use x86-64 Linux, Git, GNU Make, CMake 3.25+, Python 3 with `venv`, LLVM with ARM support (`opt`, `llc`), and `arm-none-eabi-gcc` with binutils and newlib. The original toolchain used LLVM 23.1.7 and Arm GCC 16.2.0. The optional desktop target also needs a host C compiler and SDL2 development files.

## Rattle

Use [Rattle at `3237c1496`](https://github.com/anthropics/rattle/tree/3237c1496bb7566637d2bacf51c67d8c984d4e56/rattle#building-from-source). Follow its bootstrap prerequisites before running the commands below. The compiler and its `library/core` must come from the same checkout. A prebuilt matching checkout works too.

```sh
# Run from the Ferrite project root, with ../rattle available for a new clone.
git clone https://github.com/anthropics/rattle.git ../rattle
git -C ../rattle checkout --detach 3237c1496bb7566637d2bacf51c67d8c984d4e56
(cd ../rattle/rattle && ./bootstrap.sh)
```

## Device

```sh
python3 -m venv .venv
.venv/bin/python -m pip install -r requirements.txt
make device
sha256sum build/device/HIFIEC90.IMG
```

`RATTLE_DIR` defaults to `../rattle/rattle`. Override it with `make device RATTLE_DIR=/path/to/rattle/rattle`. Put the Arm tools on `PATH`. `JOBS` controls Ninja parallelism, default 6. The current development target is 0.7.0 (FRT070) for Echo Mini 8 GB. See [the test notes](NEXT.md) for the catalogue builder, optional ARM experiments and hardware checks.

`make proof` checks the renderer and experimental backend from the root [Bazel module](../MODULE.bazel). It needs [Bazelisk](https://github.com/bazelbuild/bazelisk) on `PATH` as `bazel`; [`.bazelversion`](../.bazelversion) pins Bazel. `make visual-proof` and `make thumb-proof` check individual packages. The Bazel override expects `../rattle/rattle` regardless of `RATTLE_DIR`. Device and desktop builds use LLVM 23 (`opt`, `llc`) and do not require Bazel.

`make help` lists common commands. `make check` runs `sim-check`, `visual-check`, `usb-check`, both proofs and the Thumb emulator tests. It builds SDL and the IMG and requires the adjacent `../echoemu/.venv` with Unicorn for `thumb-check`. Bazel places output links under `build/`, including `build/bazel-bin/compiler/thumb/emit`. `make board-check` is separate and requires the built IMG and adjacent EchoEmu checkout. See [test commands and measurement limits](NEXT.md#reproduce-from-the-project-root).

The first build fetches [EchoPod at `a2f48f0`](https://github.com/BasilSkyWalk/echopod/tree/a2f48f041e36f9ddc79a0ab2150e5d896b38b142) into `.deps/echopod`. The `sources.tar.gz` release asset already includes that tree. GitHub’s automatic source archives do not. Building the firmware requires neither the emulator nor a stock image.

The tag fixes the image header date. Changing `FERRITE_DATE=YYYY-MM-DD` changes the checksum. For a byte comparison, use a clean checkout, the original toolchain and the default date. Compare the digest with the release's `SHA256SUMS`.

## Desktop

```sh
make sim
build/sim/engine/platform/sim/echo_sim --internal /path/to/music
```

Use Up / Down, Enter or Space, M, Backspace and P. The desktop simulator is a host build of the player. The ARM captures in the releases come from a separate EchoEmu test bench.

`make clean` removes generated build files. `make sources` needs a clean Git checkout of both projects and GNU tar; it creates `build/sources.tar.gz`.
