# Doom 3 Dreamcast port - build with KallistiOS:
#   source $KOS_BASE/environ.sh && make -C dc
#
# Targets:
#   all (default)  build/dc/doom3.elf  - the whole engine, headless (milestone M1)
#   idlib          build/dc/libidlib.a - idlib only
#   clean

ENGINE  := ../engine/neo
BUILD   := ../build/dc

# --------------------------------------------------------------- sources

IDLIB_SRC := $(filter-out %Simd_3DNow.cpp %Simd_AltiVec.cpp %Simd_MMX.cpp %Simd_SSE.cpp %Simd_SSE2.cpp %Simd_SSE3.cpp \
             %Surface_Polytope.cpp %math/Complex.cpp, \
             $(wildcard $(ENGINE)/idlib/*.cpp $(ENGINE)/idlib/*/*.cpp))

# engine modules (the SDL/OpenAL platform files are replaced by dc/sys)
ENGINE_SRC := \
	$(wildcard $(ENGINE)/framework/*.cpp) \
	$(wildcard $(ENGINE)/framework/async/*.cpp) \
	$(ENGINE)/framework/minizip/unzip.cpp \
	$(wildcard $(ENGINE)/cm/*.cpp) \
	$(wildcard $(ENGINE)/renderer/*.cpp) \
	$(wildcard $(ENGINE)/sound/*.cpp) \
	$(filter-out %GameWindow.cpp, $(wildcard $(ENGINE)/ui/*.cpp)) \
	$(filter-out %EndLevel.cpp %Callbacks.cpp, \
		$(wildcard $(ENGINE)/game/*.cpp) $(wildcard $(ENGINE)/game/*/*.cpp)) \
	$(wildcard $(ENGINE)/tools/compilers/aas/*.cpp) \
	$(ENGINE)/tools/edit_stub.cpp \
	$(ENGINE)/sys/sys_local.cpp \
	$(ENGINE)/sys/posix/posix_main.cpp \
	$(ENGINE)/sys/linux/main.cpp \
	$(ENGINE)/sys/stub/stub_gl.cpp \
	$(ENGINE)/sys/stub/openal_stub.cpp

ENGINE_CSRC := \
	$(ENGINE)/framework/minizip/ioapi.c \
	$(ENGINE)/framework/miniz/miniz.c \
	$(ENGINE)/renderer/stblib_impls.c \
	$(ENGINE)/sound/stbvorbis_impl.c

DC_SRC := $(wildcard sys/*.cpp)

IDLIB_OBJ  := $(patsubst $(ENGINE)/%.cpp,$(BUILD)/%.o,$(IDLIB_SRC))
ENGINE_OBJ := $(patsubst $(ENGINE)/%.cpp,$(BUILD)/%.o,$(ENGINE_SRC)) \
              $(patsubst $(ENGINE)/%.c,$(BUILD)/%.o,$(ENGINE_CSRC))
DC_OBJ     := $(patsubst %.cpp,$(BUILD)/dc/%.o,$(DC_SRC))

# ----------------------------------------------------------------- flags

D3_DEFS   := -DD3_IS_BIG_ENDIAN=0 -DID_DREAMCAST_PORT=1 -DIMGUI_DISABLE \
             -DD3_OSTYPE=\"dreamcast\" -DD3_ARCH=\"sh4\" -DD3_SIZEOFPTR=4 \
             -DIOAPI_NO_64 -DUSE_FILE32API
D3_INC    := -I$(ENGINE) -I$(ENGINE)/game -Iinclude
OPT       ?= -Os
D3_FLAGS  := $(OPT) -MMD -MP -fno-strict-aliasing -Wno-deprecated-declarations $(D3_INC) $(D3_DEFS)
CXX_STD   := -std=gnu++11

# ----------------------------------------------------------------- rules

all: $(BUILD)/doom3.elf

idlib: $(BUILD)/libidlib.a

$(BUILD)/libidlib.a: $(IDLIB_OBJ)
	@mkdir -p $(dir $@)
	kos-ar rcs $@ $^

$(BUILD)/doom3.elf: $(DC_OBJ) $(ENGINE_OBJ) $(BUILD)/libidlib.a
	@mkdir -p $(dir $@)
	kos-c++ -o $@ $(DC_OBJ) $(ENGINE_OBJ) $(BUILD)/libidlib.a -lpthread -lm
	@sh-elf-size $@

# Favor speed in the per-vertex loop while keeping the rest of the engine small.
AREA_OPT ?= $(if $(filter -Os,$(OPT)),-O3)
$(BUILD)/dc/sys/dc_area.o $(BUILD)/dc/tests/crowdprobe.o: Makefile
$(BUILD)/dc/sys/dc_area.o $(BUILD)/dc/tests/crowdprobe.o: D3_FLAGS += $(AREA_OPT)

$(BUILD)/dc/%.o: %.cpp
	@mkdir -p $(dir $@)
	kos-c++ -c $(D3_FLAGS) $(CXX_STD) $< -o $@

$(BUILD)/%.o: $(ENGINE)/%.cpp
	@mkdir -p $(dir $@)
	kos-c++ -c $(D3_FLAGS) $(CXX_STD) $< -o $@

$(BUILD)/%.o: $(ENGINE)/%.c
	@mkdir -p $(dir $@)
	kos-cc -c $(D3_FLAGS) $< -o $@

clean:
	rm -rf $(BUILD)

# header dependencies written by -MMD
-include $(shell find $(BUILD) -name '*.d' 2>/dev/null)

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

$(BUILD)/crowdprobe.elf: $(BUILD)/dc/tests/crowdprobe.o
	kos-c++ -o $@ $^ -lm
