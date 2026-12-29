# Cro-Mag Rally for the Dreamcast.
#
#   source $KOS_BASE/environ.sh && make -C cromag      build/cromag/cromag.elf
#   make -C cromag creator                             program and boot sector for tools/gdicreator
#
# The game itself is not in this repository: fetch.sh gets it from its author.
# For tests: TRACK=1..17 starts in a race, PLAYERS=1..4 as many share the screen,
# BOT=1..4 lets as many controllers play by themselves, STATS=1 prints what a picture costs, STATS=2 also what the chip has to keep (slow),
# PROFILE=1 where the time goes, KEYS=1 presses buttons by the clock, see sys/sdl.c,
# QUIET=1 leaves the music out.
# ALIGN=1 finds what only the real console refuses, see sys/align.cpp; Flycast needs Dreamcast.RamMod32MB=yes then:
#   CONFIG=config:Dreamcast.RamMod32MB=yes tools/shots.sh ..., the log has to have the two lines of align.cpp itself:
#   one with its name and "mat_load".
OUT  := ../build/cromag
UP   := $(OUT)/upstream
KEY  := cromag
DEFS := $(strip $(if $(TRACK),-DCM_TRACK=$(TRACK)) $(if $(PLAYERS),-DCM_PLAYERS=$(PLAYERS)) $(if $(BOT),-DCM_BOT=$(BOT)) $(if $(STATS),-DCM_STATS=$(STATS)) $(if $(PROFILE),-DCM_PROFILE=1) $(if $(KEYS),-DCM_KEYS=1) $(if $(QUIET),-DCM_QUIET=1) $(if $(ALIGN),-DCM_ALIGN=1))
NAME := $(subst =,,$(subst $() ,,$(subst -DCM_,-,$(DEFS))))
OBJ  := $(OUT)/obj$(NAME)

FLAGS := $(KOS_CFLAGS) -std=gnu11 -Iinclude -Isys -I$(UP)/Source/Headers -O2 -ffast-math -fsingle-precision-constant -fno-strict-aliasing \
         -fsigned-char -Wno-multichar -Wno-unused -Wno-unknown-pragmas -MMD -MP $(DEFS)
ifdef ALIGN
FLAGS += -fsanitize=alignment
WRAP  := $(foreach f,mat_load mat_store mat_apply pvr_prim pvr_txr_load sq_cpy sq_fast_cpy spu_memload_sq cdrom_stream_request cdrom_read_sectors_ex,-Wl,--wrap=$(f))
CHECK := $(OBJ)/sys/align.o
endif

GAME := $(filter-out %/stb_image.c,$(wildcard $(UP)/Source/*/*.c))
OBJS := $(patsubst $(UP)/Source/%.c,$(OBJ)/%.o,$(GAME)) $(patsubst sys/%.c,$(OBJ)/sys/%.o,$(wildcard sys/*.c))
ELF  := $(OUT)/cromag$(NAME).elf

.PHONY: all elf creator clean
all: $(UP)/.patched
	@$(MAKE) --no-print-directory elf
$(UP)/.patched: fetch.sh patches/cromag.patch
	./fetch.sh $(UP)
elf: $(ELF)
$(ELF): $(OBJS) $(CHECK)
	kos-cc $(WRAP) -o $@ $(OBJS) $(CHECK) -lm
	@$(KOS_SIZE) $@ 2>/dev/null || true
$(OBJ)/sys/align.o: sys/align.cpp
	@mkdir -p $(dir $@)
	$(KOS_CCPLUS) $(KOS_CFLAGS) $(KOS_CPPFLAGS) -O2 -fsanitize=alignment $(DEFS) -Wall -c $< -o $@
$(OBJ)/sys/%.o: sys/%.c
	@mkdir -p $(dir $@)
	$(KOS_CC) $(FLAGS) -Wall -c $< -o $@
$(OBJ)/%.o: $(UP)/Source/%.c
	@mkdir -p $(dir $@)
	$(KOS_CC) $(FLAGS) -c $< -o $@

# GCC 15.2 stops with an internal error in this file otherwise
$(OBJ)/Player/Player_Car.o: FLAGS += -mno-fsca

creator: all
	mkdir -p ../tools/gdicreator/resources/$(KEY)
	$(KOS_OBJCOPY) -O binary -R .stack $(ELF) ../tools/gdicreator/resources/$(KEY)/1ST_READ.BIN
	$(KOS_BASE)/utils/makeip/makeip -f -g "CRO-MAG RALLY" -c "PASCAL PAPARA" ../tools/gdicreator/resources/$(KEY)/IP.BIN
clean:
	rm -rf $(OUT)/obj* $(OUT)/*.elf
-include $(OBJS:.o=.d)
