# Descent 3 for the Dreamcast.
#   make -C descent3 host    32-bit Linux build with a software renderer (tests)
#   make -C descent3         Dreamcast build (needs KOS_BASE, see docs/BUILDING.md)
ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/..)
ENG  := $(ROOT)/engine/descent3
PORT := $(ROOT)/descent3
TARGET ?= dreamcast
OUT  := $(ROOT)/build/descent3-$(TARGET)

DIRS := 2dlib bitmap cfile ddebug ddio fix grtext lib logger manage md5 misc \
        model module music networking physics renderer rtperformance sndlib stream_audio \
        ui vecmat linux Descent3 AudioEncode libacm
INC  := -I$(PORT)/shim -I$(PORT)/sys $(addprefix -I$(ENG)/,$(DIRS)) -I$(ENG) -I$(ENG)/scripts

# Left out: platform code replaced by descent3/sys.
SKIP := %/aencode.cpp %/encoder.cpp %/windebug.cpp %/winmono.cpp %/winfile.cpp \
        %/sdljoy.cpp %/lnxcon.cpp %/lnxcon_raw.cpp \
        %/mock_timer.cpp %/HardwareOpenGL.cpp %/sdlmain.cpp %/log.cpp \
        %/mission_download.cpp %/module.cpp \
        %/lnxapp.cpp %/d3movie.cpp %/file.cpp %/chrono_timer.cpp %/directplay.cpp \
        %/sdlsound.cpp %/mixer.cpp %/sdlgeometry.cpp
SRC  := $(filter-out $(SKIP),$(foreach d,$(DIRS),$(wildcard $(ENG)/$(d)/*.cpp)))
SYS  := $(filter-out $(PORT)/sys/host_% $(PORT)/sys/dc_%,$(wildcard $(PORT)/sys/*.cpp))

DEFS := -DPOSIX -D__LINUX__ -DD3_PORT -DDEMO -DRELEASE -DPRIMARY_HOG='"d3-linux.hog"' \
        -DCHECKSUM=2273873310UL
WARN := -w
CXXSTD := -std=gnu++17

ifeq ($(TARGET),host)
CXX := g++ -m32
CC  := gcc -m32
LD  := ld -m elf_i386
OBJCOPY := objcopy
AR := ar
SYS += $(wildcard $(PORT)/sys/host_*.cpp)
OPT ?= -O1 -g -fno-strict-aliasing -fno-omit-frame-pointer -msse2 -mfpmath=sse
LIBS := -lm -lpthread
else
CXX := kos-c++
CC  := kos-cc
LD  := $(KOS_CC_PREFIX)-ld -m shlelf
OBJCOPY := $(KOS_CC_PREFIX)-objcopy
AR := $(KOS_CC_PREFIX)-ar
SYMPFX := _
SYS += $(wildcard $(PORT)/sys/dc_*.cpp)
OPT ?= -Os -ffast-math -fno-finite-math-only -fno-strict-aliasing -ffunction-sections -fdata-sections
DEFS += -DD3_LOG_MAX=4
FASTOPT := -O2
# The engine mixes int and int32_t, which is long in this toolchain.
DEFS += -U__INT32_TYPE__ -D__INT32_TYPE__=int -U__UINT32_TYPE__ '-D__UINT32_TYPE__=unsigned int'
LIBS := -Wl,--gc-sections -lm
# make ALIGN=1 OUT=.../build/d3align all: finds what only the real console refuses, see sys/dc_align.cpp
ifdef ALIGN
OPT  += -DD3_ALIGN -fsanitize=alignment
LIBS += $(foreach f,mat_load mat_store mat_apply pvr_prim pvr_txr_load sq_cpy spu_memload_sq cdrom_stream_request cdrom_read_sectors_ex,-Wl,--wrap=$(f))
endif
endif

CXXFLAGS += $(CXXSTD) $(OPT) $(WARN) $(DEFS) $(INC) -include $(PORT)/shim/d3_port.h -MMD -MP
OBJ := $(patsubst $(ROOT)/%.cpp,$(OUT)/%.o,$(SRC) $(SYS)) $(OUT)/libacm.o

all: $(OUT)/descent3.elf
host: ; $(MAKE) -C $(PORT) TARGET=host all

# Where most of the time goes is made for speed (-O2 for everything takes 390 KB
# and leaves too little memory), the rest has to be small.
FAST := descent3/sys/gr_common descent3/sys/dc_pvr engine/descent3/libacm $(addprefix engine/descent3/, \
        renderer/HardwareTransforms renderer/HardwarePoints renderer/HardwareDraw renderer/HardwareBaseGPU \
        physics/findintersection physics/newstyle_fi physics/physics vecmat/vector fix/fix model/newstyle \
        model/polymodel Descent3/render Descent3/renderobject Descent3/BOA Descent3/aipath Descent3/viseffect \
        Descent3/terrainrender Descent3/TerrainSearch Descent3/object_lighting Descent3/lighting)
$(FAST:%=$(OUT)/%.o): CXXFLAGS += $(FASTOPT)

# Only where something is thrown or caught: the tables for it take 400 KB. Errors
# that pass through any other file (the disc cannot be read) end the program.
ifneq ($(TARGET),host)
THROW := $(shell grep -lE '\<(try|catch|throw)\>' $(SRC) $(SYS))
$(patsubst $(ROOT)/%.cpp,$(OUT)/%.o,$(filter-out $(THROW),$(SRC) $(SYS))): CXXFLAGS += -fno-exceptions -fno-asynchronous-unwind-tables -fno-unwind-tables
$(OUT)/engine/descent3/scripts/%.o: CXXFLAGS += -fno-exceptions -fno-asynchronous-unwind-tables -fno-unwind-tables
endif

$(OUT)/%.o: $(ROOT)/%.cpp
	@mkdir -p $(@D)
	@echo "  C++  $(<F)"; $(CXX) $(CXXFLAGS) -c $< -o $@

$(OUT)/libacm.o: $(ENG)/libacm/decode.c
	@mkdir -p $(@D)
	$(CC) $(OPT) $(WARN) -I$(ENG)/libacm -c $< -o $@

include $(PORT)/scripts.mk

$(OUT)/descent3.elf: $(OBJ) $(SCRIPT_OBJ) $(if $(OVERLAYS),$(OUT)/overlay.syms)
	@echo "  LD   $@"; $(CXX) -o $@ $(filter %.o,$^) $(patsubst %,@%,$(filter %.syms,$^)) $(LIBS)
all: $(OVERLAYS)

# what tools/gdicreator ships
CREATOR := $(ROOT)/tools/gdicreator/resources/descent3
creator: $(OUT)/descent3.elf $(OVERLAYS)
	@mkdir -p $(CREATOR)
	$(OBJCOPY) -O binary -R .stack $< $(CREATOR)/1ST_READ.BIN
	$(KOS_BASE)/utils/makeip/makeip -f -g "DESCENT 3" -c "PASCAL PAPARA" $(CREATOR)/IP.BIN
	cp $(OVERLAYS) $(CREATOR)/
	chmod 644 $(CREATOR)/*

test: ; @mkdir -p $(ROOT)/build
	g++ -O1 -g -fsanitize=address,undefined -Wall -Wextra -I$(PORT)/sys $(PORT)/tests/savepack_test.cpp $(PORT)/sys/savepack.cpp -o $(ROOT)/build/savepack_test
	$(ROOT)/build/savepack_test

objects: $(OBJ)
clean: ; rm -rf $(OUT)
.PHONY: all host clean objects creator test
-include $(OBJ:.o=.d)
