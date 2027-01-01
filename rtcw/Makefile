# Return to Castle Wolfenstein (single player) for the Dreamcast:
#
#   source $KOS_BASE/environ.sh && make -C rtcw   build/rtcw/dc/rtcw.elf
#   make -C rtcw host                             build/rtcw/host/rtcw (32-bit Linux, needs g++-multilib)
RT  := ../engine/rtcw
NDEBUG ?= -DNDEBUG
OUT := ../build/rtcw

QCOMMON := cm_load cm_patch cm_polylib cm_test cm_trace cmd common cvar files huffman md4 md5 msg net_chan \
           q_math q_shared vm vm_none puff
CLIENT  := cl_cgame cl_console cl_input cl_keys cl_main cl_net_chan cl_parse cl_scrn cl_ui cl_avi \
           snd_main
SERVER  := sv_bot sv_ccmds sv_client sv_game sv_init sv_main sv_net_chan sv_snapshot sv_world
BOTLIB  := $(basename $(notdir $(wildcard $(RT)/botlib/*.c)))
RENDER  := $(filter-out tr_altivec tr_bloom tr_image_jpg tr_image_png tr_image_bmp tr_image_pcx tr_model_iqm tr_subs,$(basename $(notdir $(wildcard $(RT)/renderer/*.c))))
SPLINES := math_angles math_matrix math_quaternion math_vector q_parse splines util_str
ZLIB    := adler32 crc32 inffast inflate inftrees zutil ioapi unzip
CGAME   := $(filter-out cgame/cg_syscalls,$(patsubst $(RT)/%.c,%,$(wildcard $(RT)/cgame/*.c))) cgame/cg_syscalls \
           game/bg_animation game/bg_misc game/bg_pmove game/bg_slidemove ui/ui_shared qcommon/q_math qcommon/q_shared
QAGAME  := $(filter-out game/bg_lib game/g_sv_entities,$(patsubst $(RT)/%.c,%,$(wildcard $(RT)/game/*.c))) qcommon/q_math qcommon/q_shared
UI      := ui/ui_main ui/ui_atoms ui/ui_gameinfo ui/ui_players ui/ui_shared ui/ui_syscalls game/bg_misc qcommon/q_math qcommon/q_shared

MAIN := $(QCOMMON:%=qcommon/%) $(CLIENT:%=client/%) $(SERVER:%=server/%) $(BOTLIB:%=botlib/%) \
        $(RENDER:%=renderer/%) $(ZLIB:%=zlib-1.2.11/%)

DEFS  := -DRTCW_PORT=1 -DC_ONLY $(NDEBUG) -DNO_VM_COMPILED -DPRODUCT_VERSION='"1.51c"' -DBOTLIB -DNO_GZIP -DNOCRYPT -DUSE_FILE32API $(EXTRA)
FLAGS  = $(DEFS) -Icompat -I$(RT)/zlib-1.2.11 -MMD -MP -w -fno-strict-aliasing -fsigned-char -fwrapv -fcommon -ffunction-sections -fdata-sections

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
$(OUT)/$(1)/cgame.o: $$(CGAME:%=$(OUT)/$(1)/cgame/%.o)
$(OUT)/$(1)/qagame.o: $$(QAGAME:%=$(OUT)/$(1)/qagame/%.o)
$(OUT)/$(1)/ui.o: $$(UI:%=$(OUT)/$(1)/ui/%.o)
$(OUT)/$(1)/cgame.o $(OUT)/$(1)/qagame.o $(OUT)/$(1)/ui.o:
	$$($(1)_LD) -r -d -o $$@.tmp $$^
	$$($(1)_OBJCOPY) --keep-global-symbol=$$($(1)_US)vmMain --keep-global-symbol=$$($(1)_US)dllEntry $$@.tmp
	$$($(1)_OBJCOPY) --redefine-sym $$($(1)_US)vmMain=$$($(1)_US)$$(basename $$(notdir $$@))_vmMain \
	  --redefine-sym $$($(1)_US)dllEntry=$$($(1)_US)$$(basename $$(notdir $$@))_dllEntry $$@.tmp $$@
	@rm $$@.tmp
# edge0 qagame edge1 cgame edge2 ui edge3: where the variables of each module are (rt_edge.c)
$(OUT)/$(1)/edge%.o: sys/rt_edge.c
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
host_SYS := rt_sys rt_pad rt_auto rt_save rt_stubs rt_cin rt_gl rt_soft rt_texture rt_sound rt_input_pc
dc_CC    := kos-cc
dc_CXX   := kos-c++
dc_LD    := sh-elf-ld -EL -m shlelf
dc_OBJCOPY := sh-elf-objcopy
dc_US    := _
# the SH4 has a fast root and is slow with double
dc_OPT   ?= -Os -fno-math-errno -ffinite-math-only -fno-trapping-math -funsafe-math-optimizations -fsingle-precision-constant
dc_HOT   := $(addprefix main/renderer/,tr_shade tr_shade_calc tr_surface tr_animation tr_main tr_world tr_light tr_mesh tr_cmesh tr_marks tr_backend tr_model) \
  $(addprefix main/qcommon/,cm_trace cm_test q_math vm) $(addprefix main/,server/sv_world server/sv_game client/cl_cgame) sys/rt_gl sys/rt_pvr
dc_SYS   := rt_sys rt_aim rt_pad rt_auto rt_save rt_stubs rt_cin rt_gl rt_pvr rt_texture rt_sound rt_dc
# ALIGN=1 OUT=../build/rtcwalign: finds what only the real console refuses, see sys/rt_align.cpp
ifdef ALIGN
dc_OPT   += -DRTCW_ALIGN -fsanitize=alignment
ALIGN_WRAP := $(foreach f,mat_load mat_store mat_apply pvr_prim pvr_txr_load sq_cpy spu_memload_sq spu_memload spu_memread cdrom_stream_request cdrom_read_sectors_ex,-Wl,--wrap=$(f))
ALIGN_OBJ := $(OUT)/dc/sys/rt_align.o
$(ALIGN_OBJ): sys/rt_align.cpp
	@mkdir -p $(dir $@)
	$(dc_CXX) -c -Os $(DEFS) -DRTCW_ALIGN -fsanitize=alignment $< -o $@
endif
$(eval $(call platform,host))
$(eval $(call platform,dc))

$(dc_HOT:%=$(OUT)/dc/%.o): FLAGS += -O2

host: $(OUT)/host/rtcw
$(OUT)/host/rtcw: $(host_ALL)
	$(host_CXX) -Wl,--gc-sections -o $@ $^ -lm

dc: $(OUT)/dc/rtcw.elf
$(OUT)/dc/rtcw.elf: $(dc_ALL) $(ALIGN_OBJ)
	kos-c++ -Wl,--gc-sections $(ALIGN_WRAP) -Wl,-Map=$@.map -o $@ $^ -lm
	@sh-elf-size $@

# what the image creator ships
CREATOR := ../tools/gdicreator/resources/rtcw
.PHONY: creator
creator: dc
	@mkdir -p $(CREATOR)
	sh-elf-objcopy -O binary -R .stack $(OUT)/dc/rtcw.elf $(CREATOR)/1ST_READ.BIN
	$(KOS_BASE)/utils/makeip/makeip -f -g "WOLFENSTEIN" -c "PASCAL PAPARA" $(CREATOR)/IP.BIN
	chmod 644 $(CREATOR)/*

clean:
	rm -rf $(OUT)

# WATCH=500: every 500 ms the log says where the game is (tools/where.py)
ifdef WATCH
$(OUT)/dc/sys/rt_dc.o: FLAGS += -DRT_WATCH=$(WATCH)
$(OUT)/dc/sys/rt_dc.o: FORCE
endif
# CHECK=1: memory is full of rubbish at the start, and the log tells what the picture needs ([TA])
ifdef CHECK
$(OUT)/dc/sys/rt_dc.o $(OUT)/dc/sys/rt_pvr.o $(OUT)/dc/sys/rt_aim.o: FLAGS += -DRT_CHECK
$(OUT)/dc/sys/rt_dc.o $(OUT)/dc/sys/rt_pvr.o $(OUT)/dc/sys/rt_aim.o: FORCE
endif
# DISC=1: reads as slowly as a real drive
ifdef DISC
$(OUT)/dc/sys/rt_dc.o: FLAGS += -DRT_DISC
$(OUT)/dc/sys/rt_dc.o: FORCE
endif
FORCE:
