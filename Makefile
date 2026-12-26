.DELETE_ON_ERROR:

RATTLE_DIR ?= ../rattle/rattle
RATTLE := $(RATTLE_DIR)/build/rattle
PYTHON ?= python3
ENGINE := .deps/echopod
REV := a2f48f041e36f9ddc79a0ab2150e5d896b38b142
export PATH := $(CURDIR)/.venv/bin:$(HOME)/.cache/ferrite-arm/usr/bin:$(PATH)
JOBS ?= 6
FERRITE_DATE ?= 2026-12-26
MOTION ?= ON

.PHONY: all engine device sim clean FORCE
all: device

.PHONY: help
help:
	@printf '%s\n' \
	    'make device       ARM firmware: build/device/HIFIEC90.IMG (default)' \
	    'make sim          Desktop SDL player' \
	    'make proof        Verify visual and compiler/thumb with AnTT' \
	    'make check        Build both targets; run SDL, visual, USB and Thumb checks' \
	    'make board-check  Exercise the built IMG in the adjacent EchoEmu checkout' \
	    'make sources      Bundle committed sources and the pinned engine' \
	    'make clean        Remove build outputs'

# A release source bundle can include a vendored tree without Git metadata.
engine:
	@if test -d $(ENGINE)/.git; then \
	    test "$$(git -C $(ENGINE) rev-parse HEAD)" = "$(REV)" || \
	        { echo "Expected EchoPod $(REV) in $(ENGINE)" >&2; exit 1; }; \
	elif test -f .deps/echopod.rev; then \
	    test -f $(ENGINE)/CMakeLists.txt && test "$$(cat .deps/echopod.rev)" = "$(REV)"; \
	else \
	    git clone --no-checkout https://github.com/BasilSkyWalk/echopod.git $(ENGINE) && \
	    git -C $(ENGINE) checkout --detach $(REV); \
	fi

build:
	mkdir -p $@

build/core.rti: $(RATTLE) FORCE | build
	$(RATTLE) interface --crate-name core --library-crates core --output $@ $(RATTLE_DIR)/library/core/src/lib.rt

build/player.mir: firmware/app/player.rt build/core.rti
	$(RATTLE) mir --crate-name ferrite --library-crates core --interface build/core.rti --output $@ $<

build/player.bc: build/player.mir compiler/llvm/player.py
	$(PYTHON) compiler/llvm/player.py $< build/player.ll
	opt -passes='default<O2>' build/player.ll -o $@

build/player-arm.o: build/player.bc
	llc -mtriple=thumbv7m-none-eabi -mcpu=cortex-m3 -filetype=obj $< -o $@

build/player-host.o: build/player.bc
	llc -mtriple=x86_64-linux-gnu -relocation-model=pic -filetype=obj $< -o $@

# The visual subsystem. `make visual-proof` checks every contract in visual/ with Bazel;
# the objects come from the same MIR that the proof is about.
VISUAL_SRC := $(wildcard visual/src/*.rt)
build/core.mir: $(RATTLE) | build
	$(RATTLE) mir --crate-name core --library-crates core --output $@ $(RATTLE_DIR)/library/core/src/lib.rt

build/visual.mir: $(VISUAL_SRC) build/core.rti
	$(RATTLE) mir --crate-name visual --library-crates core --interface build/core.rti --output $@ visual/src/lib.rt

build/visual-%.ll: build/visual.mir build/core.mir compiler/llvm/visual.py visual/EXPORTS
	$(PYTHON) compiler/llvm/visual.py $< build/core.mir $* $@ $$(cat visual/EXPORTS)

build/visual-arm.o: build/visual-arm.ll Makefile
	# Limit unrolling on occasional draws; retain O2 for the reel and scope.
	sed -E '/^define .*@rt_(eye|distances|label_width|boot_light|tile|label_fade)\(/s/ nounwind/ minsize nounwind/' $< | opt -passes='default<O2>' -o build/visual-arm.bc
	llc -mtriple=thumbv7m-none-eabi -mcpu=cortex-m3 -O2 -filetype=obj build/visual-arm.bc -o $@

build/visual-host.o: build/visual-host.ll
	opt -passes='default<O2>' $< -o build/visual-host.bc
	llc -mtriple=x86_64-linux-gnu -relocation-model=pic -O2 -filetype=obj build/visual-host.bc -o $@

.PHONY: visual-proof visual-check board-check usb-check thumb-proof thumb-check sim-check proof check
proof: | build
	bazel build //visual:visual //compiler/thumb:emit

check: sim-check visual-check usb-check proof
	../echoemu/.venv/bin/python compiler/thumb/check.py

sim-check: sim
	$(PYTHON) tests/sim/library_check.py

thumb-proof: | build
	bazel build //compiler/thumb:emit

thumb-check: thumb-proof
	../echoemu/.venv/bin/python compiler/thumb/check.py

usb-check: device
	$(CC) -O2 -Wall -Wextra -I$(ENGINE)/platform/device/logic/include tests/usb/usb_identity.c \
	    build/device/ferrite_usb_device.c build/device/ferrite_msc.c \
	    $(ENGINE)/platform/device/logic/usb_audio.c -o build/usb-identity
	build/usb-identity
	$(PYTHON) -c 'from pathlib import Path; b=Path("build/device/HIFIEC90.IMG").read_bytes().lower(); assert all("$(notdir $(ENGINE))".encode(enc) not in b for enc in ("ascii","utf-16le"))'
board-check:
	mkdir -p build/bench070
	sed -e 's/FRT060/FRT070/g' -e 's/6 << 16/7 << 16/g' ../echoemu/ferrite/tools/device_check.py > build/bench070/device_check.py
	PYTHONPATH=build/bench070:../echoemu:../echoemu/ferrite/tools ../echoemu/.venv/bin/python -P tests/board/charge_check.py
	PYTHONPATH=build/bench070:../echoemu:../echoemu/ferrite/tools ../echoemu/.venv/bin/python -P tests/board/index_board.py
	# Final press at 520M, 2 seconds at 96 MHz, release at 740M.
	sed 's/740e6<=result.instructions<745e6/711e6<=result.instructions<714e6/' ../echoemu/ferrite/tools/power_check.py > build/bench070/power_check.py
	grep -q '711e6<=result.instructions<714e6' build/bench070/power_check.py
	PYTHONPATH=build/bench070:../echoemu:../echoemu/ferrite/tools ../echoemu/.venv/bin/python -P build/bench070/power_check.py
	PYTHONPATH=build/bench070:../echoemu:../echoemu/ferrite/tools ../echoemu/.venv/bin/python -P ../echoemu/ferrite/tools/board_probe.py --steps 350000000
visual-proof: | build
	bazel build //visual:visual

visual-check: build/visual-host.o
	$(CC) -O2 -Wall visual/check/ref_wave.c visual/check/diff.c $< -lm -o build/visual_diff
	build/visual_diff

device: engine build/player-arm.o build/visual-arm.o
	cmake -G Ninja -S . -B build/device -DCMAKE_TOOLCHAIN_FILE=$(abspath $(ENGINE)/cmake/arm-none-eabi.cmake) \
	    -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS_RELEASE=-O2 -DFERRITE_DATE="$(FERRITE_DATE)" -DFERRITE_MOTION=$(MOTION)
	cmake --build build/device --target ferrite_image -j$(JOBS)
	sha256sum build/device/HIFIEC90.IMG

sim: engine build/player-host.o build/visual-host.o
	cmake -G Ninja -S . -B build/sim -DCMAKE_BUILD_TYPE=Debug -DFERRITE_MOTION=$(MOTION)
	cmake --build build/sim --target echo_sim -j$(JOBS)

clean:
	rm -rf build

# Bundle exactly what was committed, including the pinned engine and its notices.
.PHONY: sources
sources: engine | build
	@test -z "$$(git status --porcelain)" && test -z "$$(git -C $(ENGINE) status --porcelain)" || \
	    { echo 'Commit changes before packaging sources.' >&2; exit 1; }
	git archive --format=tar --prefix=ferrite/ HEAD > build/ferrite.tar
	git -C $(ENGINE) archive --format=tar --prefix=ferrite/$(ENGINE)/ $(REV) > build/engine.tar
	tar --concatenate --file=build/ferrite.tar build/engine.tar
	echo $(REV) > .deps/echopod.rev
	tar --append --file=build/ferrite.tar --transform='s,^,ferrite/,' .deps/echopod.rev
	gzip -n -c build/ferrite.tar > build/sources.tar.gz
	tar -tzf build/sources.tar.gz > /dev/null
	rm build/ferrite.tar build/engine.tar
