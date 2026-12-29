# Quake II and the demo of Kingpin for the Dreamcast:
#
#   source $KOS_BASE/environ.sh && make -C quake2   build/quake2/dc/quake2.elf and kingpin.elf
#   make -C quake2 pc                               build/quake2/pc/: the program for Linux, window and server (SDL 2)
#   make -C quake2 win SDL=folder                   build/quake2/win/: the same for Windows (mingw-w64, 64 bits: include, libSDL2.a, SDL2.dll)
#   make -C quake2 creator creator-pc SDL=folder     what the Disc Creator needs
#   make -C quake2 host                             build/quake2/host/ (32-bit Linux, needs gcc-multilib)
Q   := ../engine/quake2
OUT := ../build/quake2

CLIENT := $(basename $(notdir $(wildcard $(Q)/client/*.c)))
SERVER := $(basename $(notdir $(wildcard $(Q)/server/*.c)))
QCOMMON := $(basename $(notdir $(wildcard $(Q)/qcommon/*.c)))
GAME   := $(basename $(notdir $(wildcard $(Q)/game/*.c)))
KP     := $(basename $(notdir $(wildcard kp/*.c)))
SYS    := q_files q_sys q_pad q_save r_main r_texture s_main s_music q_split q_view q_net q_online q_multi

DEFS  := -D_GNU_SOURCE -DC_ONLY -DNDEBUG $(EXTRA)
FLAGS  = $(DEFS) -include sys/q_port.h -MMD -MP -w -fpermissive -std=gnu99 -fno-strict-aliasing -fsigned-char -fwrapv -fcommon -ffunction-sections -fdata-sections

.PHONY: all dc host pc win creator creator-pc
all: dc

# $(1) platform, $(2) quake2 or kingpin
define program
$(1)_$(2)_OBJ := $$(CLIENT:%=$(OUT)/$(1)/$(2)/client/%.o) $$(SERVER:%=$(OUT)/$(1)/$(2)/server/%.o) \
  $$(QCOMMON:%=$(OUT)/$(1)/$(2)/qcommon/%.o) $$(GAME:%=$(OUT)/$(1)/$(2)/game/%.o) \
  $$(SYS:%=$(OUT)/$(1)/$(2)/sys/%.o) $$($(1)_SYS:%=$(OUT)/$(1)/$(2)/sys/%.o) $$($(2)_MORE:%=$(OUT)/$(1)/$(2)/kp/%.o)
$(OUT)/$(1)/$(2)/sys/%.o: sys/%.c
	@mkdir -p $$(dir $$@)
	@echo "$(1) $(2) $$*"; $$($(1)_CC) -c $$($(1)_OPT) $$(FLAGS) $$($(2)_DEFS) $$< -o $$@
$(OUT)/$(1)/$(2)/sys/line.o: ../racer/src/line.c
	@mkdir -p $$(dir $$@)
	$$($(1)_CC) -c -Os -std=gnu11 $(if $(ALIGN),-fsanitize=alignment) $$< -o $$@
$(OUT)/$(1)/$(2)/kp/%.o: kp/%.c
	@mkdir -p $$(dir $$@)
	@echo "$(1) $(2) $$*"; $$($(1)_CC) -c $$($(1)_OPT) $$(FLAGS) $$($(2)_DEFS) $$< -o $$@
$(OUT)/$(1)/$(2)/%.o: $(Q)/%.c
	@mkdir -p $$(dir $$@)
	@echo "$(1) $(2) $$*"; $$($(1)_CC) -c $$($(1)_OPT) $$(FLAGS) $$($(2)_DEFS) $$< -o $$@
-include $$(shell find $(OUT)/$(1)/$(2) -name '*.d' 2>/dev/null)
endef

kingpin_DEFS := -DKINGPIN
kingpin_MORE := $(KP)
PROGRAMS := quake2 $(if $(KP),kingpin)

host_CC  := gcc -m32 -fno-pie -no-pie
host_OPT ?= -O1 -g -msse2 -mfpmath=sse
host_SYS := r_soft q_pc
pc_CC    := gcc
pc_OPT   ?= -O2 -g -DQ_WINDOW $(shell pkg-config --cflags sdl2)
pc_SYS   := r_gl q_pc q_win
win_CC   := x86_64-w64-mingw32-gcc
win_OPT  ?= -O2 -DQ_WINDOW -DSDL_MAIN_HANDLED -D__USE_MINGW_ANSI_STDIO=1 -I$(SDL)/include
win_SYS  := r_gl q_pc q_win
dc_CC    := kos-cc
# the SH4 has a fast root and is slow with double
dc_OPT   ?= -Os -fno-math-errno -ffinite-math-only -fno-trapping-math -funsafe-math-optimizations -fsingle-precision-constant
dc_HOT   := $(addprefix sys/,r_main r_pvr) $(addprefix qcommon/,cmodel pmove) server/sv_world client/cl_ents client/cl_fx game/q_shared
dc_SYS   := r_pvr q_dc line
# ALIGN=1 OUT=../build/q2align, with dc or host: finds what only a real console refuses, see sys/q_align.c
ifdef ALIGN
FLAGS    += -fsanitize=alignment
SYS      += q_align
ALIGN_WRAP := $(foreach f,mat_load pvr_txr_load spu_memload spu_memread cdrom_read_sectors_ex,-Wl,--wrap=$(f))
endif
$(foreach p,host pc win dc,$(foreach g,quake2 kingpin,$(eval $(call program,$(p),$(g)))))

$(foreach g,quake2 kingpin,$(dc_HOT:%=$(OUT)/dc/$(g)/%.o)): FLAGS += -O2

host: $(PROGRAMS:%=$(OUT)/host/%.bin)
$(OUT)/host/quake2.bin: $(host_quake2_OBJ)
$(OUT)/host/kingpin.bin: $(host_kingpin_OBJ)
$(OUT)/host/%.bin:
	$(host_CC) -Wl,--gc-sections -o $@ $^ $(LIBS) -lm

pc: $(PROGRAMS:%=$(OUT)/pc/%.bin)
$(OUT)/pc/quake2.bin: $(pc_quake2_OBJ)
$(OUT)/pc/kingpin.bin: $(pc_kingpin_OBJ)
$(OUT)/pc/%.bin:
	$(pc_CC) -Wl,--gc-sections -o $@ $^ $(shell pkg-config --libs sdl2) -lGL -lm
win: $(PROGRAMS:%=$(OUT)/win/%.exe)
$(OUT)/win/quake2.exe: $(win_quake2_OBJ)
$(OUT)/win/kingpin.exe: $(win_kingpin_OBJ)
$(OUT)/win/%.exe:
	$(win_CC) -static-libgcc -s -mwindows -Wl,--gc-sections -o $@ $^ -L$(SDL) -lSDL2 -lopengl32 -lws2_32 -lm

$(OUT)/dc/quake2.elf $(OUT)/dc/kingpin.elf: LIBS := -lppp
dc: $(PROGRAMS:%=$(OUT)/dc/%.elf)
$(OUT)/dc/quake2.elf: $(dc_quake2_OBJ)
$(OUT)/dc/kingpin.elf: $(dc_kingpin_OBJ)
$(OUT)/dc/%.elf:
	kos-cc -Wl,--gc-sections $(ALIGN_WRAP) -Wl,-Map=$@.map -o $@ $^ $(LIBS) -lm
	@sh-elf-size $@

# what the image creator ships
CREATOR := ../tools/gdicreator/resources
creator: dc
	@mkdir -p $(PROGRAMS:%=$(CREATOR)/%)
	for p in $(PROGRAMS); do sh-elf-objcopy -O binary -R .stack $(OUT)/dc/$$p.elf $(CREATOR)/$$p/1ST_READ.BIN; done
	$(KOS_BASE)/utils/makeip/makeip -f -g "QUAKE II" -c "PASCAL PAPARA" $(CREATOR)/quake2/IP.BIN
	[ ! -d $(CREATOR)/kingpin ] || $(KOS_BASE)/utils/makeip/makeip -f -g "KINGPIN DEMO" -c "PASCAL PAPARA" $(CREATOR)/kingpin/IP.BIN
	chmod 644 $(PROGRAMS:%=$(CREATOR)/%/*)

# the programs for PCs, too: needs those for Linux and Windows and the folder SDL with SDL2.dll
creator-pc: pc win
	for p in $(PROGRAMS); do python3 pc/pack.py $$p $(OUT) $(SDL) $(CREATOR)/$$p/pc.zip; done

# WATCH=500: every 500 ms the log says where the game is (rtcw/tools/where.py)
ifdef WATCH
$(OUT)/dc/quake2/sys/q_dc.o $(OUT)/dc/kingpin/sys/q_dc.o: FLAGS += -DQ_WATCH=$(WATCH)
$(OUT)/dc/quake2/sys/q_dc.o $(OUT)/dc/kingpin/sys/q_dc.o: FORCE
endif
# DISC=1: reads as slowly as a real drive
ifdef DISC
$(OUT)/dc/quake2/sys/q_files.o $(OUT)/dc/kingpin/sys/q_files.o: FLAGS += -DQ_SLOWDISC
$(OUT)/dc/quake2/sys/q_files.o $(OUT)/dc/kingpin/sys/q_files.o: FORCE
endif
FORCE:
