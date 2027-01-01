# The Amiga CD32 emulator for the Dreamcast, see README.md.
#
#   source $KOS_BASE/environ.sh && make -C cd32            build/cd32/cd32.elf
#   make -C cd32 creator                                   program and boot sector for tools/gdicreator
#   make -C cd32/tests                                     the version for the PC, and the tests of the recompiler
# For tests: KEYS="60:red 300:lmb" presses buttons by the picture, MENU=".d.a" those of the menu, STATS=1 prints what a second costs,
# PROFILE=n where the time goes, DISC=n starts that disc
OUT  := ../build/cd32
OBJ  := $(OUT)/dc$(NAME)
MU   := ../engine/musashi
GEN  := $(OUT)/mu
DEFS := $(if $(STATS),-DSTATS=$(STATS)) $(if $(PROFILE),-DPROFILE=$(PROFILE)) $(if $(DISC),-DDISC=$(DISC)) $(if $(KEYS),'-DKEYS="$(KEYS)"') $(if $(MENU),'-DMENU="$(MENU)"') $(EXTRA)
FLAGS := $(KOS_CFLAGS) -std=gnu11 -O2 -fno-strict-aliasing -Wall -Wno-misleading-indentation -Wno-parentheses -Wno-unused-function -MMD -MP -DCD32_JIT -Isys -I$(MU) -I$(GEN)
OBJS := $(addprefix $(OBJ)/,$(addsuffix .o,machine poll chip lisa paula cia floppy akiko rawcd cpu state dcdisc dcvideo dcsound dcmain m68kcpu m68kops))
ELF  := $(OUT)/cd32$(NAME).elf
# ALIGN=1 NAME=-align: finds what only the real console refuses, see ../saturn/sys/align.c
ifdef ALIGN
DEFS += -DALIGN -fsanitize=alignment
OBJS += $(OBJ)/align.o
WRAP := $(foreach f,sq_fast_cpy spu_memload_sq cdrom_read_sectors_ex,-Wl,--wrap=$(f))
endif
all: $(ELF)
$(ELF): $(OBJS)
	kos-cc $(WRAP) -o $@ $^ -lm
	@$(KOS_SIZE) $@ || true
$(GEN)/m68kops.h: $(MU)/m68kmake.c $(MU)/m68k_in.c
	@mkdir -p $(GEN)
	cc -w -O1 -o $(GEN)/make $<
	$(GEN)/make $(GEN) $(MU)/m68k_in.c >/dev/null
# other settings, other objects
$(OBJ)/defs: FORCE
	@mkdir -p $(OBJ); echo '$(subst ','\'',$(DEFS))' | cmp -s - $@ || echo '$(subst ','\'',$(DEFS))' > $@
FORCE:
$(OBJ)/%.o: sys/%.c $(GEN)/m68kops.h Makefile $(OBJ)/defs
	@mkdir -p $(dir $@)
	$(KOS_CC) $(FLAGS) $(DEFS) -c $< -o $@
$(OBJ)/m68kcpu.o: $(MU)/m68kcpu.c $(GEN)/m68kops.h Makefile
	@mkdir -p $(dir $@)
	$(KOS_CC) $(FLAGS) -w -Wno-incompatible-pointer-types -c $< -o $@
$(OBJ)/m68kops.o: $(GEN)/m68kops.h Makefile
	@mkdir -p $(dir $@)
	$(KOS_CC) $(FLAGS) -Os -w -Wno-incompatible-pointer-types -c $(GEN)/m68kops.c -o $@
$(OBJ)/align.o: ../saturn/sys/align.c Makefile
	@mkdir -p $(dir $@)
	echo '#include "dc.h"' > $(OBJ)/saturn.h; cp $< $(OBJ)/align.c
	$(KOS_CC) $(FLAGS) -DALIGN -I$(OBJ) -c $(OBJ)/align.c -o $@
creator: all
	mkdir -p ../tools/gdicreator/resources/cd32
	$(KOS_OBJCOPY) -O binary -R .stack $(ELF) ../tools/gdicreator/resources/cd32/1ST_READ.BIN
	$(KOS_BASE)/utils/makeip/makeip -f -g "AMIGA CD32" -c "PAPARA" ../tools/gdicreator/resources/cd32/IP.BIN
clean:
	rm -rf $(OBJ) $(ELF)
.PHONY: all creator clean FORCE
-include $(wildcard $(OBJ)/*.d)
