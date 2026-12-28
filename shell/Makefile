# Background play's part in SceShellUI: dist/spot5-shell.elf (see README.md). From Dcord's
# control-center/Makefile (same author). SPDX-License-Identifier: GPL-3.0-or-later
PS5_PAYLOAD_SDK ?= ../.deps/payload-sdk-v0.50
SDK := $(abspath $(PS5_PAYLOAD_SDK))
CXX_PS5 := $(SDK)/bin/prospero-clang++
CC_PS5 := $(SDK)/bin/prospero-clang

VENDOR := vendor/shellui-loader
HARDEN := -fstack-protector-strong -Wformat -Wformat-security
FLAGS := -O2 -march=znver2 -fPIC -std=c++20 -fno-exceptions -fno-rtti -fno-threadsafe-statics -Wall -Wextra -Werror $(HARDEN) -fno-omit-frame-pointer -Isrc -I$(VENDOR)
WORKER_FLAGS := $(filter-out -fstack-protector-strong,$(FLAGS))
LOADER_LDFLAGS := -Wl,--wrap=__kernel_init -Wl,--wrap=__crt_syscall

WORKER_OBJS := build/worker.o build/capture_js.o build/panel_js.o
LOADER_OBJS := build/parent.o build/pt.o build/loader.o build/injector.o build/remote-call.o build/kernel-1423-shim.o build/worker_blob.o build/assets.o

.PHONY: all test clean inspect

all: dist/spot5-shell.elf inspect

build/capture_js.c: scripts/capture.js tools/embed.py
	python3 tools/embed.py $< $@ spot5_capture_js --text

build/panel_js.c: scripts/panel.js tools/embed.py
	python3 tools/embed.py $< $@ spot5_shell_js --text

build/capture_js.o: build/capture_js.c
	$(CC_PS5) -O2 -fPIC -c $< -o $@

build/panel_js.o: build/panel_js.c
	$(CC_PS5) -O2 -fPIC -c $< -o $@

build/worker.o: src/worker.cpp src/protocol.hpp src/link.hpp src/hook.hpp src/log_rotation.hpp $(VENDOR)/prologue.hpp
	@mkdir -p build
	$(CXX_PS5) $(WORKER_FLAGS) -c $< -o $@

build/spot5-worker.elf: $(WORKER_OBJS)
	$(CXX_PS5) $(WORKER_FLAGS) -nostdlib++ -shared -Wl,-e,elf_main -Wl,-Bsymbolic -Wl,--hash-style=sysv $^ -lkernel_sys -lSceLibcInternal -o $@

build/worker_blob.c: build/spot5-worker.elf tools/embed.py
	python3 tools/embed.py $< $@ spot5_worker_blob

build/worker_blob.o: build/worker_blob.c
	$(CC_PS5) -O2 -fPIC -c $< -o $@

build/assets.c: $(wildcard assets/*.png) tools/embed_assets.py
	python3 tools/embed_assets.py assets $@

build/assets.o: build/assets.c src/assets.h
	$(CC_PS5) -O2 -fPIC -Isrc -c $< -o $@

build/pt.o: $(VENDOR)/pt.c $(VENDOR)/pt.h
	@mkdir -p build
	$(CC_PS5) -O2 -fPIC -Wall -Wextra -Werror $(HARDEN) -I$(VENDOR) -c $< -o $@

build/loader.o: $(VENDOR)/stable_elfldr_bridge.c $(VENDOR)/elfldr.c $(VENDOR)/payload_args.inc $(VENDOR)/payload_resources.h
	@mkdir -p build
	$(CC_PS5) -O2 -fPIC $(HARDEN) -I$(VENDOR) -c $< -o $@

build/injector.o: $(VENDOR)/stable_shellui_injector.cpp $(VENDOR)/payload_resources.h
	@mkdir -p build
	$(CXX_PS5) $(FLAGS) -c $< -o $@

build/remote-call.o: $(VENDOR)/remote_call.cpp
	@mkdir -p build
	$(CXX_PS5) $(FLAGS) -c $< -o $@

build/kernel-1423-shim.o: ../helper/kernel_1423_shim.c
	@mkdir -p build
	$(CC_PS5) -std=gnu11 -O2 -fPIC -Wall -Wextra -Werror $(HARDEN) -c $< -o $@

build/parent.o: src/parent.cpp src/assets.h src/protocol.hpp src/shellui_lock.hpp src/log_rotation.hpp
	@mkdir -p build
	$(CXX_PS5) $(FLAGS) -c $< -o $@

dist/spot5-shell.elf: $(LOADER_OBJS)
	@mkdir -p dist
	$(CXX_PS5) $(FLAGS) $(LOADER_LDFLAGS) $^ -o $@

inspect: build/spot5-worker.elf
	python3 tools/check_elf.py $<

test:
	node tests/test_panel.mjs

clean:
	rm -rf build dist

# Any header here can change any of these.
build/parent.o build/worker.o build/pt.o build/loader.o build/injector.o build/remote-call.o: \
	$(wildcard src/*.h src/*.hpp $(VENDOR)/*.h $(VENDOR)/*.hpp $(VENDOR)/*.inc)
