# Doom 3 Dreamcast port - build with KallistiOS:
#   source $KOS_BASE/environ.sh && make -C dc
#
# Targets:
#   all (default)  build/dc/doom3.elf  - the whole engine, headless (milestone M1)
#   idlib          build/dc/libidlib.a - idlib only
#   wasm           build/wasm/*.wasm - converter helpers for every system
#   clean

# make GAME=tdm: The Dark Mod (engine/tdm) in place of the game of Doom 3,
# the same engine otherwise. Its files go to build/tdm and build/tdm-analysis.

ENGINE  := ../engine/neo
GAME    ?= doom3
ifeq ($(GAME),tdm)
BUILD     := ../build/tdm
ANA_BUILD ?= ../build/tdm-analysis
else
BUILD     := ../build/dc
endif

# --------------------------------------------------------------- sources

IDLIB_SRC := $(filter-out %Simd_3DNow.cpp %Simd_AltiVec.cpp %Simd_MMX.cpp %Simd_SSE.cpp %Simd_SSE2.cpp %Simd_SSE3.cpp \
             %Surface_Polytope.cpp %math/Complex.cpp, \
             $(wildcard $(ENGINE)/idlib/*.cpp $(ENGINE)/idlib/*/*.cpp))

ifeq ($(GAME),tdm)
TDM      := ../engine/tdm
TDM_SRC  := $(filter-out %/TypeInfo.cpp %/Callbacks.cpp %/precompiled_game.cpp %/userintf.cpp %/mother.cpp %/ranrotb.cpp, \
            $(shell find $(TDM) -name '*.cpp' | sort))
else
GAME_SRC := $(filter-out %EndLevel.cpp %Callbacks.cpp, \
            $(wildcard $(ENGINE)/game/*.cpp) $(wildcard $(ENGINE)/game/*/*.cpp))
endif

# engine modules (the SDL/OpenAL platform files are replaced by dc/sys)
ENGINE_SRC := \
	$(wildcard $(ENGINE)/framework/*.cpp) \
	$(wildcard $(ENGINE)/framework/async/*.cpp) \
	$(ENGINE)/framework/minizip/unzip.cpp \
	$(wildcard $(ENGINE)/cm/*.cpp) \
	$(wildcard $(ENGINE)/renderer/*.cpp) \
	$(wildcard $(ENGINE)/sound/*.cpp) \
	$(filter-out %GameWindow.cpp, $(wildcard $(ENGINE)/ui/*.cpp)) \
	$(GAME_SRC) \
	$(wildcard $(ENGINE)/tools/compilers/aas/*.cpp) \
	$(ENGINE)/tools/edit_stub.cpp \
	$(ENGINE)/sys/sys_local.cpp \
	$(ENGINE)/sys/posix/posix_main.cpp \
	$(ENGINE)/sys/linux/main.cpp \
	$(ENGINE)/sys/stub/stub_gl.cpp

ENGINE_CSRC := \
	$(ENGINE)/framework/minizip/ioapi.c \
	$(ENGINE)/framework/miniz/miniz.c \
	$(ENGINE)/renderer/stblib_impls.c

DC_SRC := $(wildcard sys/*.cpp)

# host analysis build (make analysis): engine plus the portable platform files
ANA_BUILD ?= ../build/analysis
ANA_SRC   := sys/dc_sys.cpp sys/dc_input.cpp sys/dc_threads.cpp sys/dc_net.cpp sys/dc_sound.cpp tests/host_analysis.cpp

IDLIB_OBJ  := $(patsubst $(ENGINE)/%.cpp,$(BUILD)/%.o,$(IDLIB_SRC))
ENGINE_OBJ := $(patsubst $(ENGINE)/%.cpp,$(BUILD)/%.o,$(ENGINE_SRC)) \
              $(patsubst $(ENGINE)/%.c,$(BUILD)/%.o,$(ENGINE_CSRC))
TDM_OBJ    := $(patsubst $(TDM)/%.cpp,$(BUILD)/tdm/%.o,$(TDM_SRC))
ENGINE_OBJ += $(TDM_OBJ)
DC_OBJ     := $(patsubst %.cpp,$(BUILD)/dc/%.o,$(DC_SRC))

# ----------------------------------------------------------------- flags

D3_DEFS   := -DD3_IS_BIG_ENDIAN=0 -DID_DREAMCAST_PORT=1 -DIMGUI_DISABLE \
             -DD3_OSTYPE=\"dreamcast\" -DD3_ARCH=\"sh4\" -DD3_SIZEOFPTR=4 \
             -DIOAPI_NO_64 -DUSE_FILE32API -DUSE_LIBC_MALLOC=1
ifeq ($(GAME),tdm)
D3_DEFS   += -DDC_TDM
D3_INC    := -I$(TDM) -I$(TDM)/game -I$(TDM)/idlib -I$(TDM)/compat \
             -I$(ENGINE) -I$(ENGINE)/framework -I$(ENGINE)/framework/async -Iinclude
else
D3_INC    := -I$(ENGINE) -I$(ENGINE)/game -Iinclude
endif
OPT       ?= -Os
# saves 0.9 MB, see D3_TRY in idlib/Lib.h
NO_EXC    := -fno-exceptions -fno-asynchronous-unwind-tables -DDC_NO_EXCEPTIONS
D3_FLAGS  := $(OPT) -MMD -MP -fno-strict-aliasing -Wno-deprecated-declarations $(D3_INC) $(D3_DEFS)
CXX_STD   := -std=gnu++11
# make PROFILE=1 BUILD=../build/prof: samples the program counter, see sys/dc_main.cpp
ifdef PROFILE
D3_FLAGS  += -DDC_PROFILE
endif
# make CRASHTEST=20000: stops after 20 s, to look at the screen of sys/dc_crash.cpp
ifdef CRASHTEST
D3_FLAGS  += -DDC_CRASHTEST=$(CRASHTEST)
endif
# make ALIGN=1 BUILD=../build/align: finds what only the real console refuses, see sys/dc_align.cpp
ifdef ALIGN
D3_FLAGS  += -DDC_ALIGN -fsanitize=alignment
ALIGN_WRAP := $(foreach f,mat_load mat_store mat_apply pvr_prim pvr_txr_load sq_cpy spu_memload_sq cdrom_stream_request cdrom_read_sectors_ex,-Wl,--wrap=$(f))
endif

# ----------------------------------------------------------------- rules

all: $(BUILD)/doom3.elf

idlib: $(BUILD)/libidlib.a

$(BUILD)/libidlib.a: $(IDLIB_OBJ)
	@mkdir -p $(dir $@)
	kos-ar rcs $@ $^

# see dc_cdwait.cpp
CD_WRAP := -Wl,--wrap=syscall_gdrom_dma_check

$(BUILD)/doom3.elf: $(DC_OBJ) $(ENGINE_OBJ) $(BUILD)/libidlib.a
	@mkdir -p $(dir $@)
	kos-c++ $(CD_WRAP) $(ALIGN_WRAP) -o $@ $(DC_OBJ) $(ENGINE_OBJ) $(BUILD)/libidlib.a -lpthread -lm
	@sh-elf-size $@

# Favor speed in the per-vertex loop while keeping the rest of the engine small.
AREA_OPT ?= $(if $(filter -Os,$(OPT)),-O3)
$(BUILD)/dc/sys/dc_area.o $(BUILD)/dc/tests/crowdprobe.o: Makefile
$(BUILD)/dc/sys/dc_area.o $(BUILD)/dc/tests/crowdprobe.o: D3_FLAGS += $(AREA_OPT)
$(BUILD)/dc/sys/dc_world.o: D3_FLAGS += $(AREA_OPT)
# the same for poses and collisions of the monsters
HOT := idlib/math/Simd_Generic idlib/math/Quat game/anim/Anim tdm/game/anim/Anim cm/CollisionModel_translate cm/CollisionModel_trace cm/CollisionModel_contents \
  game/physics/Physics_AF tdm/game/physics/Physics_AF idlib/math/Lcp cm/CollisionModel_rotate cm/CollisionModel_contacts
$(HOT:%=$(BUILD)/%.o): D3_FLAGS += $(if $(filter -Os,$(OPT)),-O2)

$(BUILD)/dc/%.o: %.cpp
	@mkdir -p $(dir $@)
	kos-c++ -c $(D3_FLAGS) $(NO_EXC) $(CXX_STD) $< -o $@

$(BUILD)/tdm/%.o: ../engine/tdm/%.cpp
	@mkdir -p $(dir $@)
	kos-c++ -c $(D3_FLAGS) $(NO_EXC) -w $(CXX_STD) $< -o $@

$(BUILD)/%.o: $(ENGINE)/%.cpp
	@mkdir -p $(dir $@)
	kos-c++ -c $(D3_FLAGS) $(NO_EXC) $(CXX_STD) $< -o $@

$(BUILD)/%.o: $(ENGINE)/%.c
	@mkdir -p $(dir $@)
	kos-cc -c $(D3_FLAGS) $< -o $@

# ------------------------------------------------- host analysis build
# 32-bit Linux build of the same engine for valgrind/massif, see
# tests/host_analysis.cpp. Needs g++-multilib.

ANA_OBJ := $(patsubst $(ENGINE)/%.cpp,$(ANA_BUILD)/%.o,$(IDLIB_SRC) $(ENGINE_SRC)) \
           $(patsubst $(ENGINE)/%.c,$(ANA_BUILD)/%.o,$(ENGINE_CSRC)) \
           $(patsubst $(TDM)/%.cpp,$(ANA_BUILD)/tdm/%.o,$(TDM_SRC)) \
           $(patsubst %.cpp,$(ANA_BUILD)/dc/%.o,$(ANA_SRC))
ANA_FLAGS = -m32 -O1 -g -MMD -MP -fno-strict-aliasing -Wno-deprecated-declarations \
            -D_arch_dreamcast -DDC_HOST_ANALYSIS $(D3_INC) $(D3_DEFS) $(ANA_EXTRA)

.PHONY: analysis
analysis: $(ANA_BUILD)/doom3-analysis

$(ANA_BUILD)/doom3-analysis: $(ANA_OBJ)
	g++ -m32 $(ANA_EXTRA) -o $@ $^ -lpthread -lm

$(ANA_BUILD)/dc/%.o: %.cpp
	@mkdir -p $(dir $@)
	g++ -c $(ANA_FLAGS) $(NO_EXC) $(CXX_STD) $< -o $@

$(ANA_BUILD)/tdm/%.o: ../engine/tdm/%.cpp
	@mkdir -p $(dir $@)
	g++ -c $(ANA_FLAGS) $(NO_EXC) -w $(CXX_STD) $< -o $@

$(ANA_BUILD)/%.o: $(ENGINE)/%.cpp
	@mkdir -p $(dir $@)
	g++ -c $(ANA_FLAGS) $(NO_EXC) $(CXX_STD) $< -o $@

$(ANA_BUILD)/%.o: $(ENGINE)/%.c
	@mkdir -p $(dir $@)
	gcc -c $(ANA_FLAGS) $< -o $@

# ------------------------------------------------- WebAssembly helpers
# The two native helpers of the converter as WASI programs, which run on
# Windows, macOS and Linux alike (tools/d3dc needs neither KOS nor g++ then):
#   pvrtex.wasm      KallistiOS' texture compressor (utils/pvrtex)
#   adpcm.wasm       sounds for the AICA
#   doomscript.wasm  this engine, up to the compiled game scripts
# Needs zig (pip install ziglang).

WASM    ?= $(if $(filter tdm,$(GAME)),../build/tdm-wasm,../build/wasm)
ZIG     ?= python3 -m ziglang
W_DIR   := ../tools/gdicreator/wasm
W_FLAGS := -target wasm32-wasi -w -fno-strict-aliasing -fno-sanitize=undefined -MMD -MP
W_ENG   := $(W_FLAGS) -O1 -D_arch_dreamcast -DDC_HOST_ANALYSIS -DDC_WASM -include $(W_DIR)/compat.h \
           -D_WASI_EMULATED_SIGNAL -D_WASI_EMULATED_PROCESS_CLOCKS -D_WASI_EMULATED_MMAN -D_WASI_EMULATED_GETPID \
           $(D3_INC) $(D3_DEFS)
W_LIBS  := -lwasi-emulated-signal -lwasi-emulated-process-clocks -lwasi-emulated-mman -lwasi-emulated-getpid
W_OBJ   := $(patsubst $(ANA_BUILD)/%,$(WASM)/%,$(ANA_OBJ))
W_PVR   := $(KOS_BASE)/utils/pvrtex
W_PVROBJ := $(addprefix $(WASM)/pvrtex/,elbg.o mem.o log.o bprint.o avstring.o lfg.o crc.o md5.o stb_image_impl.o \
           stb_image_write_impl.o stb_image_resize_impl.o optparse_impl.o pvr_texture.o dither.o tddither.o \
           vqcompress.o mycommon.o palette.o file_common.o file_pvr.o file_tex.o file_dctex.o \
           pvr_texture_encoder.o pvr_texture_decoder.o main.o)
W_PVRFLAGS := $(W_FLAGS) -O3 -msimd128 -I$(W_PVR)/libavutil -I$(W_PVR) -DCONFIG_MEMORY_POISONING=0 -DHAVE_FAST_UNALIGNED=0

.PHONY: wasm
wasm: $(WASM)/pvrtex.wasm $(WASM)/doomscript.wasm $(WASM)/adpcm.wasm

$(WASM)/adpcm.wasm: $(W_DIR)/adpcm.cpp
	@mkdir -p $(@D)
	$(ZIG) c++ $(W_FLAGS) -fno-exceptions -O3 -s -o $@ $<

$(WASM)/doomscript.wasm: $(W_OBJ) $(W_DIR)/runtime.cpp
	$(ZIG) c++ -target wasm32-wasi -O2 -s -o $@ $^ $(W_LIBS) -Wl,-z,stack-size=8388608

$(WASM)/pvrtex.wasm: $(W_PVROBJ)
	$(ZIG) c++ -target wasm32-wasi -O3 -s -o $@ $^

$(WASM)/pvrtex/%.o: $(W_PVR)/%.c
	@mkdir -p $(dir $@)
	$(ZIG) cc -c $(W_PVRFLAGS) -std=gnu17 $< -o $@

$(WASM)/pvrtex/%.o: $(W_PVR)/%.cpp
	@mkdir -p $(dir $@)
	$(ZIG) c++ -c $(W_PVRFLAGS) $< -o $@

$(WASM)/dc/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(ZIG) c++ -c $(W_ENG) -fignore-exceptions $(CXX_STD) $< -o $@

$(WASM)/tdm/%.o: $(TDM)/%.cpp
	@mkdir -p $(dir $@)
	$(ZIG) c++ -c $(W_ENG) -fignore-exceptions $(CXX_STD) $< -o $@

$(WASM)/%.o: $(ENGINE)/%.cpp
	@mkdir -p $(dir $@)
	$(ZIG) c++ -c $(W_ENG) -fignore-exceptions $(CXX_STD) $< -o $@

$(WASM)/%.o: $(ENGINE)/%.c
	@mkdir -p $(dir $@)
	$(ZIG) cc -c $(W_ENG) $< -o $@

# ------------------------------------------------- image creator
# what tools/gdicreator ships: this build, the boot block and the helpers
CREATOR := ../tools/gdicreator/resources

.PHONY: creator
ifeq ($(GAME),tdm)
creator: $(BUILD)/doom3.elf $(WASM)/doomscript.wasm
	@mkdir -p $(CREATOR)/tdm
	sh-elf-objcopy -O binary -R .stack $(BUILD)/doom3.elf $(CREATOR)/tdm/1ST_READ.BIN
	$(KOS_BASE)/utils/makeip/makeip -f -g "THE DARK MOD" -c "PASCAL PAPARA" $(CREATOR)/tdm/IP.BIN
	cp $(WASM)/doomscript.wasm $(CREATOR)/tdm/
	chmod 644 $(CREATOR)/tdm/*
else
creator: $(BUILD)/doom3.elf wasm
	@mkdir -p $(CREATOR)
	sh-elf-objcopy -O binary -R .stack $(BUILD)/doom3.elf $(CREATOR)/1ST_READ.BIN
	$(KOS_BASE)/utils/makeip/makeip -f -g "DOOM 3" -c "PASCAL PAPARA" $(CREATOR)/IP.BIN
	cp $(WASM)/pvrtex.wasm $(WASM)/doomscript.wasm $(WASM)/adpcm.wasm $(CREATOR)/
	chmod 644 $(CREATOR)/*.*
endif

clean:
	rm -rf $(BUILD)

# header dependencies written by -MMD
-include $(shell find $(BUILD) $(ANA_BUILD) $(WASM) -name '*.d' 2>/dev/null)

.PHONY: all idlib clean

# Flycast 2.7 rejects ELF files over 16 MiB, including debug symbols.
.PHONY: flycast
flycast: $(BUILD)/doom3-flycast.elf

$(BUILD)/doom3-flycast.elf: $(BUILD)/doom3.elf
	sh-elf-strip -o $@ $<

# Standalone renderer without the PC game session or its data files.
.PHONY: viewer
viewer: $(BUILD)/viewer.elf

$(BUILD)/viewer.elf: $(BUILD)/dc/viewer/main.o $(BUILD)/dc/sys/dc_area.o
	kos-c++ -o $@ $^ -lm
	@sh-elf-size $@

.PHONY: crowdprobe
crowdprobe: $(BUILD)/crowdprobe.elf

# reads files that end just before a sector does, with and without dc_cdwait.cpp
$(BUILD)/cdtail.elf: $(BUILD)/dc/tests/cdtail.o $(BUILD)/dc/sys/dc_cdwait.o
	kos-c++ $(CD_WRAP) $(ALIGN_WRAP) -o $@ $^
$(BUILD)/cdtail-plain.elf: $(BUILD)/dc/tests/cdtail.o
	kos-c++ -o $@ $^

$(BUILD)/crowdprobe.elf: $(BUILD)/dc/tests/crowdprobe.o
	kos-c++ -o $@ $^ -lm
