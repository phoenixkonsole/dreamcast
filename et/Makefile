# Wolfenstein: Enemy Territory for the Dreamcast:
#
#   source $KOS_BASE/environ.sh && make -C et   build/et/dc/et.elf
#   make -C et host                             build/et/host/et (32-bit Linux, needs g++-multilib)
RT  := ../engine/et
NDEBUG ?= -DNDEBUG
OUT := ../build/et

QCOMMON := cm_level cm_polylib cm_test cm_trace cmd common cvar dl_main_stubs files huffman md4 msg net_chan unzip vm
CLIENT  := cl_cgame cl_console cl_input cl_keys cl_main cl_net_chan cl_parse cl_scrn cl_split cl_ui snd_adpcm snd_dma snd_mem snd_mix snd_wavelet
SERVER  := sv_bot sv_ccmds sv_client sv_game sv_init sv_main sv_net_chan sv_snapshot sv_split sv_world
# only the parser of scripts: the maps of the game have no navigation data for bots
BOTLIB  := botlib_stub l_crc l_libvar l_log l_memory l_precomp l_script l_struct
# tr_level has what these did
RENDER  := $(filter-out tr_bsp tr_marks tr_curve tr_flares,$(basename $(notdir $(wildcard $(RT)/renderer/*.c))))
SPLINES := math_angles math_matrix math_quaternion math_vector q_parse splines util_str
SHARED  := q_math q_shared
CGAME   := $(patsubst $(RT)/%.c,%,$(wildcard $(RT)/cgame/*.c)) ui/ui_shared \
           $(addprefix game/,bg_animation bg_animgroup bg_character bg_classes bg_misc bg_pmove bg_slidemove bg_sscript bg_stats bg_tracemap $(SHARED))
QAGAME  := $(filter-out game/bg_shared,$(patsubst $(RT)/%.c,%,$(wildcard $(RT)/game/*.c)))
# our own small menu instead of the one of the game
UI      := et_ui ui/ui_syscalls $(SHARED:%=game/%)

MAIN := $(QCOMMON:%=qcommon/%) $(CLIENT:%=client/%) $(SERVER:%=server/%) $(BOTLIB:%=botlib/%) \
        $(RENDER:%=renderer/%) $(SHARED:%=game/%) game/bg_shared

DEFS  := -DET_PORT=1 -DC_ONLY $(NDEBUG) -DNO_BOT_SUPPORT -DBOTLIB $(EXTRA)
FLAGS  = $(DEFS) -Icompat -MMD -MP -w -fno-strict-aliasing -fsigned-char -fwrapv -fcommon -ffunction-sections -fdata-sections

.PHONY: all dc host clean
.SECONDARY:
all: dc

# $(1) platform; the three modules have the same names inside: only their entry points stay visible
define platform
$(1)_MAIN := $$(MAIN:%=$(OUT)/$(1)/main/%.o) $$(SPLINES:%=$(OUT)/$(1)/splines/%.o) $$($(1)_SYS:%=$(OUT)/$(1)/sys/%.o)
$(OUT)/$(1)/main/%.o: $(RT)/%.c
	@mkdir -p $$(dir $$@)
	@echo "$(1) $$*"; $$($(1)_CC) -c $$($(1)_OPT) $$(FLAGS) $$< -o $$@
$(OUT)/$(1)/splines/%.o: $(RT)/splines/%.cpp
	@mkdir -p $$(dir $$@)
	@echo "$(1) $$*"; $$($(1)_CXX) -c $$($(1)_OPT) $$(FLAGS) -std=gnu++98 -fno-exceptions -fno-rtti $$< -o $$@
$(OUT)/$(1)/sys/%.o: sys/%.c
	@mkdir -p $$(dir $$@)
	@echo "$(1) $$*"; $$($(1)_CC) -c $$($(1)_OPT) $$(FLAGS) $$< -o $$@
$(OUT)/$(1)/cgame/%.o: $(RT)/%.c
	@mkdir -p $$(dir $$@)
	@echo "$(1) cgame $$*"; $$($(1)_CC) -c $$($(1)_OPT) $$(FLAGS) -DCGAMEDLL $$< -o $$@
$(OUT)/$(1)/qagame/%.o: $(RT)/%.c
	@mkdir -p $$(dir $$@)
	@echo "$(1) qagame $$*"; $$($(1)_CC) -c $$($(1)_OPT) $$(FLAGS) -DGAMEDLL $$< -o $$@
$(OUT)/$(1)/ui/%.o: $(RT)/%.c
	@mkdir -p $$(dir $$@)
	@echo "$(1) ui $$*"; $$($(1)_CC) -c $$($(1)_OPT) $$(FLAGS) -DUI $$< -o $$@
$(OUT)/$(1)/ui/%.o: sys/%.c
	@mkdir -p $$(dir $$@)
	@echo "$(1) ui $$*"; $$($(1)_CC) -c $$($(1)_OPT) $$(FLAGS) -DUI $$< -o $$@
$(OUT)/$(1)/cgame.o: $$(CGAME:%=$(OUT)/$(1)/cgame/%.o)
$(OUT)/$(1)/qagame.o: $$(QAGAME:%=$(OUT)/$(1)/qagame/%.o)
$(OUT)/$(1)/ui.o: $$(UI:%=$(OUT)/$(1)/ui/%.o)
$(OUT)/$(1)/cgame.o $(OUT)/$(1)/qagame.o $(OUT)/$(1)/ui.o:
	$$($(1)_LD) -r -d -o $$@.tmp $$^
	$$($(1)_OBJCOPY) --keep-global-symbol=$$($(1)_US)vmMain --keep-global-symbol=$$($(1)_US)dllEntry $$@.tmp
	$$($(1)_OBJCOPY) --redefine-sym $$($(1)_US)vmMain=$$($(1)_US)$$(basename $$(notdir $$@))_vmMain \
	  --redefine-sym $$($(1)_US)dllEntry=$$($(1)_US)$$(basename $$(notdir $$@))_dllEntry $$@.tmp $$@
	@rm $$@.tmp
# edge0 qagame edge1 cgame edge2 ui edge3: where the variables of each module are (et_edge.c)
$(OUT)/$(1)/edge%.o: sys/et_edge.c
	@mkdir -p $$(dir $$@)
	@$$($(1)_CC) -c $$($(1)_OPT) $$(FLAGS) -DRT_EDGE=RT_edge$$* $$< -o $$@
$(1)_ALL := $$($(1)_MAIN) $(OUT)/$(1)/edge0.o $(OUT)/$(1)/qagame.o $(OUT)/$(1)/edge1.o $(OUT)/$(1)/cgame.o \
  $(OUT)/$(1)/edge2.o $(OUT)/$(1)/ui.o $(OUT)/$(1)/edge3.o
-include $$(shell find $(OUT)/$(1) -name '*.d' 2>/dev/null)
endef

host_CC  := gcc -m32 -fno-pie -no-pie -DARCH_STRING='"i386"'
host_CXX := g++ -m32 -fno-pie -no-pie -DARCH_STRING='"i386"'
host_LD  := ld -m elf_i386
host_OBJCOPY := objcopy
host_US  :=
host_OPT ?= -O1 -g -msse2 -mfpmath=sse
host_SYS := et_sys et_pack et_pad et_stubs et_cin et_gl et_soft et_texture et_input_pc
dc_CC    := kos-cc
dc_CXX   := kos-c++
dc_LD    := sh-elf-ld -EL -m shlelf
dc_OBJCOPY := sh-elf-objcopy
dc_US    := _
# the SH4 has a fast root and is slow with double
dc_OPT   ?= -Os -fno-math-errno -ffinite-math-only -fno-trapping-math -funsafe-math-optimizations -fsingle-precision-constant
dc_HOT   := $(addprefix main/renderer/,tr_shade tr_shade_calc tr_surface tr_animation_mdm tr_main tr_world tr_light tr_mesh tr_cmesh tr_level tr_backend tr_model) \
  $(addprefix main/qcommon/,cm_trace cm_test) main/game/q_math main/client/snd_mix main/client/snd_adpcm sys/et_gl sys/et_pvr
dc_SYS   := et_sys et_pack et_pad et_stubs et_cin et_gl et_pvr et_texture et_dc
# make ALIGN=1 OUT=../build/etalign: finds what only the real console refuses, see sys/et_align.cpp
ifdef ALIGN
dc_OPT   += -DET_ALIGN -fsanitize=alignment
ALIGN_OBJ := $(OUT)/dc/sys/et_align.o
ALIGN_WRAP := $(foreach f,mat_load mat_store mat_apply pvr_prim pvr_txr_load sq_cpy spu_memload spu_memread spu_memload_sq cdrom_stream_request cdrom_read_sectors_ex,-Wl,--wrap=$(f))
$(ALIGN_OBJ): sys/et_align.cpp
	@mkdir -p $(dir $@)
	kos-c++ -c -O2 -DET_ALIGN -fsanitize=alignment $< -o $@
endif

$(eval $(call platform,host))
$(eval $(call platform,dc))

$(dc_HOT:%=$(OUT)/dc/%.o): FLAGS += -O2

host: $(OUT)/host/et
$(OUT)/host/et: $(host_ALL)
	$(host_CXX) -Wl,--gc-sections -o $@ $^ -lm

dc: $(OUT)/dc/et.elf
$(OUT)/dc/et.elf: $(dc_ALL) $(ALIGN_OBJ)
	kos-c++ -Wl,--gc-sections $(ALIGN_WRAP) -Wl,-Map=$@.map -o $@ $^ -lm
	@sh-elf-size $@

# what the image creator ships
CREATOR := ../tools/gdicreator/resources/et
.PHONY: creator
creator: dc
	@mkdir -p $(CREATOR)
	sh-elf-objcopy -O binary -R .stack $(OUT)/dc/et.elf $(CREATOR)/1ST_READ.BIN
	$(KOS_BASE)/utils/makeip/makeip -f -g "WOLFENSTEIN" -c "PASCAL PAPARA" $(CREATOR)/IP.BIN
	chmod 644 $(CREATOR)/*

clean:
	rm -rf $(OUT)

# WATCH=500: every 500 ms the log says where the game is (tools/where.py)
ifdef WATCH
$(OUT)/dc/sys/et_dc.o: FLAGS += -DRT_WATCH=$(WATCH)
$(OUT)/dc/sys/et_dc.o: FORCE
endif
# DISC=1: every access to the disc takes as long as with a real drive
ifdef DISC
$(OUT)/dc/sys/et_dc.o: FLAGS += -DRT_DISC
$(OUT)/dc/sys/et_dc.o: FORCE
endif
FORCE:
