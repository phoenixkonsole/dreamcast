# Server, scripts and game logic of OpenMoHAA (engine/mohaa) in one program.
#
#   source $KOS_BASE/environ.sh && make -C mohaa -f game.mk dc    build/mohaa/dc/mohgame.elf
#   make -C mohaa -f game.mk host        build/mohaa/host/mohgame (32-bit Linux, needs g++-multilib)
#   make -C mohaa -f game.mk bake        build/mohaa/bake/mohbake, converts the movements (like host)
E := ../engine/mohaa/code
OUT := ../build/mohaa
include game-sources.mk

DEFS  := -DMOHAA_PORT=1 -DNDEBUG -DNO_GZIP -DNOCRYPT -DUSE_FILE32API -DTARGET_GAME_TYPE=0 $(EXTRA)
INC   := -Icompat -Icompat/inc $(addprefix -I$(E)/,qcommon script fgame corepp tiki skeletor parser server thirdparty/zlib-1.3.1 \
         thirdparty/recastnavigation/Recast/Include thirdparty/recastnavigation/Detour/Include thirdparty/recastnavigation/DetourCrowd/Include)
FLAGS  = -include compat/platform.h $(DEFS) $(INC) -MMD -MP -w -fno-strict-aliasing -fsigned-char -fwrapv -ffunction-sections -fdata-sections
CXXSTD := -std=gnu++17 -fno-rtti
MAIN_DEFS := -DAPP_MODULE -DDEDICATED
GAME_DEFS := -DGAME_DLL -DWITH_SCRIPT_ENGINE -DARCHIVE_SUPPORTED

all: host dc bake
.PHONY: all host dc bake
.SECONDARY:
host: $(OUT)/host/mohgame
dc: $(OUT)/dc/mohgame.elf
bake: $(OUT)/bake/mohbake

# $(1) platform, $(2) module, $(3) its definitions
define rules
$(OUT)/$(1)/$(2)/%.c.o: $(E)/%.c
	@mkdir -p $$(dir $$@)
	@$$($(1)_CC) -c $$($(1)_OPT) $$($(1)_COPT) $$(FLAGS) $(3) $$< -o $$@
$(OUT)/$(1)/$(2)/%.cpp.o: $(E)/%.cpp
	@mkdir -p $$(dir $$@)
	@$$($(1)_CXX) -c $$($(1)_OPT) $$(FLAGS) $$(CXXSTD) $(3) $$< -o $$@
endef

# The game has functions of the same names as the server: only GetGameAPI stays visible.
define platform
$(call rules,$(1),main,$$(MAIN_DEFS))
$(call rules,$(1),game,$$(GAME_DEFS))
$(OUT)/$(1)/sys/%.o: sys/%.cpp
	@mkdir -p $$(dir $$@)
	$$($(1)_CXX) -c $$($(1)_OPT) $$(FLAGS) $$(CXXSTD) $$(MAIN_DEFS) $$< -o $$@
$(OUT)/$(1)/game/%.o: sys/%.cpp
	@mkdir -p $$(dir $$@)
	@$$($(1)_CXX) -c $$($(1)_OPT) $$(FLAGS) $$(CXXSTD) $$(GAME_DEFS) $$< -o $$@
$(OUT)/$(1)/game-all.o: $$(GAME:%=$(OUT)/$(1)/game/%.o) $(OUT)/$(1)/game/moh_nobots.o $(OUT)/$(1)/game/moh_route.o
	@$$($(1)_LD) -r --force-group-allocation -o $$@ $$^
$(OUT)/$(1)/game.o: $(OUT)/$(1)/game-all.o
	$$($(1)_OBJCOPY) --keep-global-symbol=$$($(1)_US)GetGameAPI $$< $$@
$(1)_ALL := $$(MAIN:%=$(OUT)/$(1)/main/%.o) $$($(1)_SYS:%=$(OUT)/$(1)/sys/%.o) $(OUT)/$(1)/game.o
-include $$(shell find $(OUT)/$(1) -name '*.d' 2>/dev/null)
endef

host_CC  := gcc -m32 -fno-pie
host_CXX := g++ -m32 -fno-pie -fno-gnu-unique
host_LD  := ld -m elf_i386
host_OBJCOPY := objcopy
host_US  :=
host_OPT ?= -O1 -g -msse2 -mfpmath=sse
host_SYS := moh_sys moh_disc moh_anim moh_pool moh_play moh_save moh_walk moh_host moh_profile moh_map moh_look
bake_CC  := $(host_CC) -DMOHAA_BAKE
bake_CXX := $(host_CXX) -DMOHAA_BAKE
bake_LD  := $(host_LD)
bake_OBJCOPY := objcopy
bake_US  :=
bake_OPT := $(host_OPT)
bake_SYS := moh_sys moh_disc moh_save moh_bake
dc_CC    := kos-cc
dc_CXX   := kos-c++
dc_LD    := sh-elf-ld -EL -m shlelf
dc_OBJCOPY := sh-elf-objcopy
dc_US    := _
dc_OPT   ?= -Os -fno-math-errno -fstack-usage
# ALIGN=1: reports addresses that the console stops at and Flycast does not (moh_align.cpp)
ifeq ($(ALIGN),1)
dc_OPT   += -DMOH_ALIGN -fsanitize=alignment
ALIGN_WRAP := $(foreach f,mat_load mat_store mat_apply pvr_txr_load sq_cpy spu_memload_sq spu_dma_transfer cdrom_stream_request cdrom_read_sectors_ex,-Wl,--wrap=$(f))
endif
dc_COPT  := -fno-unwind-tables -fno-asynchronous-unwind-tables
dc_SYS   := moh_sys moh_disc moh_anim moh_pool moh_play moh_save moh_card moh_walk moh_map moh_draw moh_view moh_sound moh_stream moh_effects moh_hud moh_events moh_party moh_dc moh_small moh_align moh_sample moh_crash
$(eval $(call platform,host))
$(eval $(call platform,bake))
$(eval $(call platform,dc))

# What runs for every corner of the picture is made for speed, not for size.
$(OUT)/dc/sys/moh_draw.o: dc_OPT := -O2 -ffast-math -finline-functions -finline-limit=400
$(OUT)/dc/sys/moh_view.o $(OUT)/dc/sys/moh_map.o: dc_OPT := -O2 -fno-math-errno -finline-functions
# And what the game does most: hits against the map, boxes, bones.
FAST := main/qcommon/cm_trace.c main/qcommon/cm_test.c main/qcommon/cm_patch.c main/qcommon/cm_fencemask.c main/server/sv_world.c main/qcommon/q_math.c game/fgame/g_phys.cpp game/fgame/animate.cpp game/fgame/g_utils.cpp
$(FAST:%=$(OUT)/dc/%.o) $(patsubst %,$(OUT)/dc/main/%.o,$(filter skeletor/%,$(MAIN))): dc_OPT := -O2 -fno-math-errno

$(OUT)/host/mohgame: $(host_ALL)
	g++ -m32 -no-pie -Wl,--wrap=malloc,--wrap=free,--wrap=calloc,--wrap=realloc -Wl,--gc-sections -Wl,-Map=$@.map -o $@ $^ -lm

$(OUT)/bake/mohbake: $(bake_ALL)
	g++ -m32 -no-pie -Wl,--gc-sections -o $@ $^ -lm

$(OUT)/dc/mohgame.elf: $(dc_ALL)
	@kos-c++ -Wl,--wrap=malloc,--wrap=free,--wrap=calloc,--wrap=realloc,--wrap=abort $(ALIGN_WRAP) -Wl,--gc-sections -Wl,-Map=$@.map -o $@ $^ -lm
	@sh-elf-size $@
