# spot5 app. Build/packaging and UI kit from ps5-homebrew-ui
# (GPL-3.0-or-later).
#
#   make            PS5 app folder in dist/
#   make deps       rebuild mbedTLS + bell/cspot libraries (after cspot changes)
#   make deploy PS5_HOST=<ip>

SHELL := /bin/bash
.DEFAULT_GOAL := app

PS5_CLANG ?= clang
USE_CCACHE ?= 0
PS5_HOST ?=
FTP_PORT ?= 2121
PS5_FTP_USER ?= anonymous
PS5_FTP_PASSWORD ?= anonymous
DEPLOY_DRY_RUN ?= 0

CSPOT := third_party/cspot/cspot
BELL := $(CSPOT)/bell
OPENGL_SDK := .deps/ps5-opengl/current

# Defines that change class layouts must match tools/build-deps.sh exactly.
# cspot is vendored (third_party/cspot/VERSION says which commit); About shows it.
CSPOT_REV := ps5_$(shell awk '/^cspot/{print $$2}' third_party/cspot/VERSION)
APP_DEFINITIONS := CSPOT_REV=$(CSPOT_REV) GL_GLEXT_PROTOTYPES=1 BELL_TASK_MIN_STACK=1048576 \
	CSPOT_CDN_CHUNK_SIZE=262144 BELL_DISABLE_FMT BELL_DISABLE_REGEX \
	PB_ENABLE_MALLOC PB_FIELD_32BIT MBEDTLS_THREADING_C MBEDTLS_THREADING_PTHREAD
APP_INCLUDE_PATHS := src build/generated $(OPENGL_SDK)/include \
	$(BELL)/main/io/include $(BELL)/main/utilities/include $(BELL)/main/platform \
	$(BELL)/external/nanopb $(BELL)/external/nlohmann_json/include $(BELL)/external/tremor \
	$(BELL)/external/drflac $(BELL)/external/civetweb/include $(CSPOT)/include $(CSPOT)/src third_party/cspot/generated \
	.deps/src/mbedtls-3.6.4/include \
	.deps/src/libwebp-1.4.0/src .deps/src/harfbuzz-11.2.1/src
APP_STATIC_ARCHIVES := build/deps/libbell.a build/deps/libmbedtls.a build/deps/libwebpdec.a build/deps/libharfbuzz.a \
	.deps/ps5-opengl/libps5opengl-group.a
APP_IMPORT_STUBS := $(OPENGL_SDK)/lib/libSceAgc.so $(OPENGL_SDK)/lib/libSceAgcDriver.so build/stubs/libSceVideodec2.so

export PS5_CLANG USE_CCACHE PS5_HOST FTP_PORT PS5_FTP_USER PS5_FTP_PASSWORD DEPLOY_DRY_RUN
export APP_DEFINITIONS APP_INCLUDE_PATHS APP_STATIC_ARCHIVES APP_IMPORT_STUBS

.PHONY: app deps opengl deploy clean helper core shell FORCE
# The PS5 SDK first, once: the other steps compile with it (and would race to fetch it).
SDK_READY := .deps/native/ps5-payload-sdk/bin/prospero-clang
$(SDK_READY):
	@bash tools/setup-native-dependencies.sh
# The SDK has no stub for the video decoder: one empty function for each call we make, under the module's name.
# Only these: a name the firmware lacks would keep the app from loading.
build/stubs/libSceVideodec2.so: Makefile | $(SDK_READY)
	@mkdir -p $(@D)
	@for call in QueryComputeMemoryInfo AllocateComputeQueue ReleaseComputeQueue QueryDecoderMemoryInfo \
		CreateDecoder DeleteDecoder Reset Decode Flush; do echo "void sceVideodec2$$call(void) {}"; done > $(@:.so=.c)
	@$(SDK_READY) -shared -nostdlib -nodefaultlibs -fPIC -Wl,-soname,libSceVideodec2.sprx -o $@ $(@:.so=.c)
app: build/deps/libbell.a opengl helper core build/stubs/libSceVideodec2.so
	@bash tools/build.sh
# The mDNS helper payload (sent to elfldr while pairing): payload SDK, plain C.
MDNSSVC := $(BELL)/external/mdnssvc
# Payloads have a newer SDK than the app; the shim starts them on 14.xx.
PAYLOAD_SDK := $(abspath .deps/payload-sdk-v0.50)
PAYLOAD_SDK_READY := $(PAYLOAD_SDK)/bin/prospero-clang
PAYLOAD_CC := PS5_PAYLOAD_SDK=$(PAYLOAD_SDK) $(PAYLOAD_SDK)/bin/prospero-clang -O2 -Wall
PAYLOAD_CXX := PS5_PAYLOAD_SDK=$(PAYLOAD_SDK) $(PAYLOAD_SDK)/bin/prospero-clang++ -std=c++20 -O2 -Wall
PAYLOAD_LDFLAGS := -Wl,--wrap=__kernel_init -Wl,--wrap=__crt_syscall
$(PAYLOAD_SDK_READY):
	@bash tools/setup-payload-sdk.sh
helper: build/mdns-helper.elf
build/mdns-helper.elf: helper/mdns_helper.c helper/kernel_1423_shim.c $(MDNSSVC)/mdns.c $(MDNSSVC)/mdnsd.c | $(PAYLOAD_SDK_READY)
	@mkdir -p build
	$(PAYLOAD_CC) -I$(MDNSSVC) $(PAYLOAD_LDFLAGS) -o $@ $^ -lpthread

# What we change of cspot and bell; a new libbell.a and build id follow.
CSPOT_DIRS := third_party/cspot/cspot/src third_party/cspot/cspot/include $(BELL)/main third_party/cspot/generated \
	$(addprefix $(BELL)/external/,civetweb tremor drflac) $(wildcard $(BELL)/external/nanopb/pb*)

# Background play: the core payload, with the SceShellUI part (shell/) inside it.
CORE_SOURCES := helper/core.cpp helper/shell_sink.cpp helper/core_system.cpp \
	src/service/local_engine.cpp src/service/now_note.cpp src/audio/player.cpp helper/kernel_1423_shim.c \
	src/platform/entropy_ps5.c build/generated/shell_elf.c build/generated/x509_bundle.c \
	helper/update_task.cpp helper/update_install.cpp helper/update_zip.cpp helper/update_verify.cpp \
	src/service/update_release.cpp src/service/update_http.cpp \
	src/service/log_report.cpp src/service/log_share.cpp \
	helper/card_menu.cpp src/service/browser.cpp src/service/home.cpp src/service/library.cpp src/service/lyrics.cpp \
	src/service/page_store.cpp \
	src/app/config.cpp
# The updater unpacks release zips and the logs go into one: zlib, from the source the deps step fetches.
ZLIB := .deps/native/zlib/zlib-1.3.2
ZLIB_OBJECTS := $(patsubst %,build/core/zlib/%.o,adler32 crc32 deflate inffast inflate inftrees trees zutil)
CORE_OBJECTS := $(patsubst %,build/core/%.o,$(CORE_SOURCES))
core: build/spot5-core.elf
shell: | $(PAYLOAD_SDK_READY)
	@$(MAKE) --no-print-directory -C shell PS5_PAYLOAD_SDK=$(PAYLOAD_SDK)
# The app and the core tell by this whether they are of the same build.
# spot5: assets/playplay is in the hash - an asset-only release (a token
# rotation) must not let a running core keep its stale in-memory resources.
build/generated/build_id.h: FORCE
	@mkdir -p $(@D)
	@echo "#define SPOT5_BUILD_ID \"$$(find $(CSPOT_DIRS) src helper shell/src shell/scripts shell/assets shell/vendor $(wildcard shell/tools/*.py) shell/Makefile Makefile assets/x509_bundle.bin assets/playplay -type f | LC_ALL=C sort | xargs cat | sha256sum | cut -c1-12)\"" > $@.new
	@cmp -s $@.new $@ || cp $@.new $@
build/generated/shell_elf.c: shell
	@mkdir -p $(@D)
	@python3 shell/tools/embed.py shell/dist/spot5-shell.elf $@.new spot5_shell_elf
	@cmp -s $@.new $@ || cp $@.new $@
build/generated/x509_bundle.c: assets/x509_bundle.bin
	@python3 shell/tools/embed.py $< $@ spot5_x509_bundle
# The defines come from this file, and change class layouts.
build/core/%.cpp.o: %.cpp Makefile | build/generated/build_id.h build/deps/libbell.a $(PAYLOAD_SDK_READY)
	@mkdir -p $(@D)
	$(PAYLOAD_CXX) -Wno-deprecated-literal-operator -MMD $(addprefix -D,$(APP_DEFINITIONS)) \
		$(addprefix -I,$(APP_INCLUDE_PATHS)) -I$(ZLIB) -c $< -o $@
build/core/%.c.o: %.c | $(PAYLOAD_SDK_READY)
	@mkdir -p $(@D)
	$(PAYLOAD_CC) -c $< -o $@
-include $(wildcard $(CORE_OBJECTS:.o=.d))
$(ZLIB)/inflate.c: | $(SDK_READY)
	@bash tools/setup-native-dependencies.sh
$(ZLIB_OBJECTS): build/core/zlib/%.o: | $(ZLIB)/inflate.c $(PAYLOAD_SDK_READY)
	@mkdir -p $(@D)
	$(PAYLOAD_CC) -I$(ZLIB) -c $(ZLIB)/$*.c -o $@
$(filter build/core/helper/update_%,$(CORE_OBJECTS)): | $(ZLIB)/inflate.c
build/spot5-core.elf: $(CORE_OBJECTS) $(ZLIB_OBJECTS) build/deps/libbell.a build/deps/libmbedtls.a
	$(PAYLOAD_CXX) $(PAYLOAD_LDFLAGS) -o $@ $^ -lpthread
deps: | $(SDK_READY)
	@bash tools/build-deps.sh
build/deps/libbell.a: $(shell find $(CSPOT_DIRS) -type f) src/platform/mbedtls_ps5_config.h tools/build-deps.sh | $(SDK_READY)
	@bash tools/build-deps.sh
build/deps/libmbedtls.a: | build/deps/libbell.a # the same script makes both
	@test -f $@ || bash tools/build-deps.sh
opengl: | $(SDK_READY)
	@bash tools/prepare-opengl.sh
deploy:
	@bash tools/deploy.sh
clean:
	rm -rf build dist
