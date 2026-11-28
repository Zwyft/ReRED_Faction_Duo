# ReRed Faction II build. Host:  make            (x86-64, for bring-up)
#                   Device: make ARCH=aarch64 (inside docker rered-cross:bookworm)
#                   Android: make ARCH=android (NDK; native lib for android/,
#                            see scripts/setup_android.sh and README)
ARCH   ?= host
GEN    ?= build/gen
OUT    ?= build/$(ARCH)
ifeq ($(ARCH),aarch64)
CC     := aarch64-linux-gnu-gcc
TUNE   := -mcpu=cortex-a53
else ifeq ($(ARCH),android)
# The APK's game library: libmain.so, loaded by SDLActivity (android/).
# Dependencies (SDL2, SDL2_ttf, FFmpeg) come from scripts/setup_android.sh.
ANDROID_NDK ?= $(HOME)/android/ndk
ANDROID_ABI ?= arm64-v8a
ANDROID_API ?= 24
DEPS        ?= build/android-deps/$(ANDROID_ABI)
CC     := $(ANDROID_NDK)/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android$(ANDROID_API)-clang
TUNE   := -mcpu=cortex-a53
PIC    := -fPIC
else
CC     ?= cc
TUNE   :=
endif
ifeq ($(ARCH),android)
SDL_CFLAGS := -I$(DEPS)/include        # <SDL2/SDL.h>
SDL_LIBS   := -L$(DEPS)/lib -lSDL2 -lSDL2_ttf -lGLESv2 -llog -landroid
FFMPEG     := $(DEPS)
# bionic has no separate libpthread (the NDK dropped the stub library)
BASE_LIBS  := -lm -ldl
else
SDL_CFLAGS := $(shell pkg-config --cflags sdl2 SDL2_ttf)
SDL_LIBS   := $(shell pkg-config --libs sdl2 SDL2_ttf)
FFMPEG     := build/ffmpeg/$(ARCH)
BASE_LIBS  := -lpthread -lm -ldl
endif
OPT    ?= -O2
MEMBASE ?= 0x100000000ull
PC     := third_party/pcrecomp
CFLAGS := $(if $(filter 1,$(ICALL_TRACE)),-DRECOMP_ICALL_TRACE) $(if $(filter 1,$(TRACK_CUR_FUNC)),-DRECOMP_TRACK_CUR_FUNC) $(OPT) -g1 $(TUNE) $(PIC) -fno-strict-aliasing -fwrapv -DRECOMP_MEM_BASE=$(MEMBASE) \
          -I$(PC)/recomp32 -I$(PC)/win32hle -Iruntime $(SDL_CFLAGS)
LOCAL_REGS ?= 1
NONVOLATILE_MEM ?= 1
ICALL_TRACE ?= 0
TRACK_CUR_FUNC ?= 0
GENFLAGS := $(CFLAGS) -w $(if $(filter 1,$(LOCAL_REGS)),-DRECOMP_LOCAL_REGS) $(if $(filter 1,$(NONVOLATILE_MEM)),-DRECOMP_NONVOLATILE_MEM)
LIBS   := $(SDL_LIBS) $(BASE_LIBS)
# PGO=gen: instrumented build (counters written on the device under
# GCOV_PREFIX, see tools/pgo.sh); PGO=use: optimised with those counters.
PGO ?=
PGO_DIR ?= /src/build/pgo-data
ifeq ($(PGO),gen)
CFLAGS   += -fprofile-generate=$(PGO_DIR) -fprofile-update=single -DRERED_PGO_GEN
GENFLAGS += -fprofile-generate=$(PGO_DIR) -fprofile-update=single
LIBS     += -fprofile-generate=$(PGO_DIR)
endif
ifeq ($(PGO),use)
CFLAGS   += -fprofile-use=$(PGO_DIR) -fprofile-partial-training -Wno-missing-profile -Wno-coverage-mismatch
GENFLAGS += -fprofile-use=$(PGO_DIR) -fprofile-partial-training -Wno-missing-profile -Wno-coverage-mismatch
endif
# minimal static FFmpeg (scripts/build_ffmpeg.sh): Bink movies, Miles MP3
ifneq ($(wildcard $(FFMPEG)/lib/libavcodec.a),)
CFLAGS += -DHLE_WITH_FFMPEG -I$(FFMPEG)/include
LIBS   := $(FFMPEG)/lib/libavformat.a $(FFMPEG)/lib/libavcodec.a $(FFMPEG)/lib/libswresample.a $(FFMPEG)/lib/libavutil.a $(LIBS)
endif

HLE_SRC := $(filter-out %_selftest.c,$(wildcard $(PC)/win32hle/*.c))
RT_EXCLUDE ?=
RT_SRC  := $(filter-out $(RT_EXCLUDE),$(wildcard runtime/*.c))
GEN_SRC := $(wildcard $(GEN)/*/f_*.c) $(GEN)/dispatch.c

obj = $(patsubst %.c,$(OUT)/%.o,$(1))
OBJS := $(call obj,$(HLE_SRC)) $(call obj,$(RT_SRC)) $(call obj,$(GEN_SRC))

ifeq ($(ARCH),android)
# -Bsymbolic: FFmpeg's NEON assembly reaches static tables with absolute
# relocations, which a shared library only accepts when the symbols are bound
# locally (nothing here wants interposition).
# 16 KB segments: required to load on Android 15+ devices with 16 KB pages.
$(OUT)/libmain.so: $(OBJS)
	$(CC) -shared -Wl,-Bsymbolic -Wl,-soname,libmain.so \
	    -Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384 -o $@ $^ $(LIBS)

# The libs the APK ships: libmain.so and the SDL libraries it needs.
android-jni: $(OUT)/libmain.so
	@mkdir -p build/android/jniLibs/$(ANDROID_ABI)
	cp $(OUT)/libmain.so $(DEPS)/lib/libSDL2.so $(DEPS)/lib/libSDL2_ttf.so build/android/jniLibs/$(ANDROID_ABI)/
	@ls -l build/android/jniLibs/$(ANDROID_ABI)
.PHONY: android-jni
else
$(OUT)/rered: $(OBJS)
	$(CC) -o $@ $^ $(LIBS)
endif

$(OUT)/$(GEN)/%.o: $(GEN)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(GENFLAGS) -MMD -MP -I$(dir $<) -c $< -o $@

$(OUT)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -Wall -MMD -MP -c $< -o $@

clean:
	rm -rf $(OUT)
.PHONY: clean

-include $(OBJS:.o=.d)
