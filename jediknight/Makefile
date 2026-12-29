# Jedi Knight II: Jedi Outcast and Jedi Knight: Jedi Academy for the Dreamcast:
#
#   source $KOS_BASE/environ.sh && make -C jediknight dc GAME=jk2     build/jediknight/jk2/dc/jk2.elf
#   make -C jediknight host GAME=ja                                   build/jediknight/ja/host/ja (32-bit Linux)
GAME ?= jk2
OJ  := ../engine/openjk
SP  := $(OJ)/code
OUT := ../build/jediknight/$(GAME)

ifeq ($(GAME),jk2)
GDIR  := $(OJ)/codeJK2
GDEFS := -DJK2_MODE
ICARUS := BlockStream Sequence Sequencer TaskManager Instance
GEXTRA := code/Rufl/hstring
else
GDIR  := $(OJ)/code
GDEFS :=
ICARUS := BlockStream IcarusImplementation Sequence Sequencer TaskManager
GEXTRA := code/Ratl/ratl code/Ravl/CBounds code/Ravl/CVec code/Rufl/hfile code/Rufl/hstring
endif
GREL := $(patsubst $(OJ)/%,%,$(GDIR))
rel = $(patsubst $(OJ)/%,%,$(basename $(1)))

QCOMMON := cm_load cm_patch cm_polylib cm_test cm_trace cmd common cvar files md4 msg net_chan q_shared \
           stringed_ingame stringed_interface strip persistence z_memman_pc ojk_saved_game
MAIN  := $(filter-out $(addprefix code/client/,cl_mp3 cl_cin snd_dma snd_mem snd_mix),$(call rel,$(wildcard $(SP)/client/*.cpp))) $(QCOMMON:%=code/qcommon/%) \
         $(call rel,$(wildcard $(SP)/server/*.cpp)) code/game/genericparser2 \
         $(addprefix code/ui/,ui_atoms ui_connect ui_main ui_saber ui_shared ui_syscalls)
SHARED := $(addprefix shared/qcommon/,q_color q_math q_string)
SAFE   := shared/qcommon/safe/string
MAINC  := $(SHARED) $(addprefix lib/zlib/,adler32 crc32 inffast inflate inftrees zutil) lib/minizip/ioapi lib/minizip/unzip
MAIN   += $(SAFE) shared/qcommon/safe/files

GAMEO := $(call rel,$(wildcard $(GDIR)/game/*.cpp) $(wildcard $(GDIR)/cgame/*.cpp)) $(ICARUS:%=$(GREL)/icarus/%) $(GEXTRA) \
         shared/jk/jk_split shared/jk/jk_views code/ui/gameinfo code/qcommon/tri_coll_test code/qcommon/q_shared $(SAFE) shared/qcommon/safe/files
GAMEO := $(filter-out code/game/g_vehicleLoad,$(GAMEO))
RDO   := $(filter-out code/rd-vanilla/tr_arb,$(call rel,$(wildcard $(SP)/rd-vanilla/*.cpp))) \
         $(addprefix code/rd-common/,tr_font tr_image_load tr_image_tga tr_noise) code/qcommon/matcomp code/qcommon/q_shared $(SAFE)

NDEBUG ?= -DNDEBUG
DEFS  := -DJK_PORT=1 -D_JK2EXE $(NDEBUG) -DFINAL_BUILD $(GDEFS) -DNO_GZIP -DNOCRYPT -DNOUNCRYPT -DUSE_FILE32API -DBUILD_PORTABLE $(EXTRA)
FLAGS  = $(DEFS) -Icompat -I$(OJ)/shared -I$(OJ)/lib/gsl-lite/include -I$(OJ)/lib/zlib -I$(OJ)/lib/zlib/include \
         -I$(OJ)/lib/minizip/include -I$(OJ)/lib/minizip/include/minizip -MMD -MP -w -fno-strict-aliasing -fsigned-char -fwrapv -fcommon \
         -ffunction-sections -fdata-sections
CXXFLAGS := -std=gnu++11 -fno-exceptions -fno-rtti -fno-threadsafe-statics -fno-use-cxa-atexit -fpermissive
MAINI := -I$(SP)
RDI   := -I$(SP) -I$(SP)/rd-common -I$(SP)/rd-vanilla -DRENDERER
GAMEI := -U_JK2EXE -I$(GDIR) -I$(GDIR)/game -I$(SP) -DSP_GAME

.PHONY: all dc host
.SECONDARY:
.DELETE_ON_ERROR:
all: dc

# $(1) platform, $(2) module, $(3) defines and paths
define module
$(OUT)/$(1)/$(2)/%.o: $(OJ)/%.cpp
	@mkdir -p $$(dir $$@)
	@echo "$(1) $(2) $$*"; $$($(1)_CXX) -c $$($(1)_OPT) $$(FLAGS) $(3) $$(CXXFLAGS) $$(HOT) $$< -o $$@
$(OUT)/$(1)/$(2)/%.o: $(OJ)/%.c
	@mkdir -p $$(dir $$@)
	@echo "$(1) $(2) $$*"; $$($(1)_CC) -c $$($(1)_OPT) $$(FLAGS) $(3) $$(HOT) $$< -o $$@
endef
# the renderer and the game have the same names inside as the engine: only their entry points stay visible
define platform
$(call module,$(1),main,$(MAINI))
$(call module,$(1),rd,$(RDI))
$(call module,$(1),game,$(GAMEI))
$(OUT)/$(1)/sys/%.o: sys/%.cpp
	@mkdir -p $$(dir $$@)
	@echo "$(1) $$*"; $$($(1)_CXX) -c $$($(1)_OPT) $$(FLAGS) $(MAINI) $$(CXXFLAGS) $$(HOT) $$< -o $$@
$(OUT)/$(1)/rd.o: $$(RDO:%=$(OUT)/$(1)/rd/%.o) $$(SHARED:%=$(OUT)/$(1)/rd/%.o)
$(OUT)/$(1)/game.o: $$(GAMEO:%=$(OUT)/$(1)/game/%.o) $$(SHARED:%=$(OUT)/$(1)/game/%.o)
$(OUT)/$(1)/rd.o $(OUT)/$(1)/game.o:
	@echo "$(1) $$(notdir $$@)"; $$($(1)_LD) -r -d --force-group-allocation -o $$@ $$^
	@$$($(1)_OBJCOPY) --wildcard --keep-global-symbol='$$($(1)_US)Get*API' \
	  --keep-global-symbol='$$($(1)_US)game_vmMain' --keep-global-symbol='$$($(1)_US)game_dllEntry' $$@
# edge0 game edge1: where the variables of the game are (jk_edge.cpp)
$(OUT)/$(1)/edge%.o: sys/jk_edge.cpp
	@mkdir -p $$(dir $$@)
	@$$($(1)_CXX) -c $$($(1)_OPT) $$(FLAGS) -DJK_EDGE=JK_edge$$* $$< -o $$@
$(1)_ALL := $$(MAIN:%=$(OUT)/$(1)/main/%.o) $$(MAINC:%=$(OUT)/$(1)/main/%.o) $$($(1)_SYS:%=$(OUT)/$(1)/sys/%.o) $(OUT)/$(1)/rd.o \
  $(OUT)/$(1)/edge0.o $(OUT)/$(1)/game.o $(OUT)/$(1)/edge1.o
-include $$(shell find $(OUT)/$(1) -name '*.d' 2>/dev/null)
endef

host_CC  := gcc -m32 -fno-pie -no-pie -DARCH_STRING='"i386"'
host_CXX := g++ -m32 -fno-pie -no-pie -DARCH_STRING='"i386"'
host_LD  := ld -m elf_i386
host_OBJCOPY := objcopy
host_US  :=
host_OPT ?= -O1 -g -msse2 -mfpmath=sse
host_SYS := jk_sys jk_save jk_pad jk_stubs jk_sound jk_stream jk_pieces jk_gl jk_soft jk_texture jk_pc
dc_CC    := kos-cc
dc_CXX   := kos-c++
dc_LD    := sh-elf-ld -EL -m shlelf
dc_OBJCOPY := sh-elf-objcopy
dc_US    := _
# the SH4 has a fast root and is slow with double
dc_OPT   ?= -Os -fno-asynchronous-unwind-tables -fno-unwind-tables -fno-math-errno -ffinite-math-only -fno-trapping-math -funsafe-math-optimizations -fsingle-precision-constant -DARCH_STRING='"sh4"'
dc_SYS   := jk_sys jk_save jk_pad jk_stubs jk_sound jk_stream jk_pieces jk_gl jk_pvr jk_texture jk_dc jk_small
# make ALIGN=1 OUT=../build/jkalign/ja: finds what only the real console refuses, see sys/jk_align.cpp
ifdef ALIGN
dc_OPT   += -DJK_ALIGN -fsanitize=alignment
dc_SYS   += jk_align
ALIGN_WRAP := $(foreach f,mat_load mat_store mat_apply pvr_prim pvr_txr_load sq_cpy spu_memload_sq cdrom_stream_request cdrom_read_sectors_ex,-Wl,--wrap=$(f))
endif
$(eval $(call platform,host))
$(eval $(call platform,dc))

dc_HOT   := $(addprefix rd/code/rd-vanilla/,tr_shade tr_shade_calc tr_surface tr_main tr_world tr_light tr_backend tr_ghoul2 tr_quicksprite \
    tr_mesh tr_scene tr_cmds tr_sky tr_WorldEffects G2_API G2_bones G2_surfaces) \
  $(addprefix game/$(GREL)/,cgame/cg_ents cgame/cg_predict game/bg_panimate game/bg_pmove game/bg_slidemove) \
  $(addprefix main/code/qcommon/,cm_trace cm_test cm_patch) main/code/server/sv_world main/shared/qcommon/q_math main/code/client/snd_mix main/code/client/vmachine main/code/server/sv_game main/code/qcommon/ojk_saved_game sys/jk_save sys/jk_gl sys/jk_pvr sys/jk_pieces
$(dc_HOT:%=$(OUT)/dc/%.o): HOT := -O2

host: $(OUT)/host/$(GAME)
$(OUT)/host/$(GAME): $(host_ALL)
	@$(host_CXX) -Wl,--gc-sections -o $@ $^ -lm
dc: $(OUT)/dc/$(GAME).elf
$(OUT)/dc/$(GAME).elf: $(dc_ALL)
# nothing throws: without the tables for that
	@mkdir -p $(OUT)/dc/lib && sh-elf-objcopy -R .eh_frame -R .gcc_except_table $$(kos-c++ -print-file-name=libstdc++.a) $(OUT)/dc/lib/libstdc++.a
	@kos-c++ -Wl,--gc-sections,--wrap=malloc,--wrap=free,--wrap=calloc,--wrap=realloc,--wrap=sbrk $(ALIGN_WRAP) -L$(OUT)/dc/lib -Wl,-Map=$@.map -o $@ $^ -lm
	@sh-elf-size $@

# what the image creator ships
CREATOR := ../tools/gdicreator/resources/$(GAME)
.PHONY: creator
creator: dc
	@mkdir -p $(CREATOR)
	sh-elf-objcopy -O binary -R .stack $(OUT)/dc/$(GAME).elf $(CREATOR)/1ST_READ.BIN
	$(KOS_BASE)/utils/makeip/makeip -f -g "$(if $(filter ja,$(GAME)),JEDI ACADEMY,JEDI OUTCAST)" -c "PASCAL PAPARA" $(CREATOR)/IP.BIN
	chmod 644 $(CREATOR)/*
