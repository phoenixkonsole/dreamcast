# The Nintendo DS on the Dreamcast, see README.md.
#
#   source $KOS_BASE/environ.sh && make -C nds      build/nds/nds.elf
#   make -C nds creator                             program and boot sector for tools/gdicreator
#   make -C nds/tests                               the version for the PC, and the tests of the recompiler
# For tests: KEYS="60:start 300:a 310:t128/96" presses buttons by the picture, STATS=1 prints what a second costs, PROFILE=n where the time goes
OUT  := ../build/nds
OBJ  := $(OUT)/dc$(NAME)
DEFS := $(if $(STATS),-DSTATS=$(STATS)) $(if $(PROFILE),-DPROFILE=$(PROFILE)) $(if $(KEYS),'-DKEYS="$(KEYS)"') $(EXTRA)
FLAGS := $(KOS_CFLAGS) -std=gnu11 -O2 -ffast-math -fsingle-precision-constant -fno-strict-aliasing -Wall -Wno-misleading-indentation -Wno-unused-variable -Wno-parentheses -Wno-unused-function -MMD -MP -DDREAMCAST -DJIT -Isys
OBJS := $(addprefix $(OBJ)/,$(addsuffix .o,arm mem quiet bios nds gpu gx sound disk jit jit_asm hle video pack main))
ELF  := $(OUT)/nds$(NAME).elf
# ALIGN=1 NAME=-align: finds what only the real console refuses, see ../nintendont/sys/align.cpp
ifdef ALIGN
DEFS += -DALIGN -fsanitize=alignment
OBJS += $(OBJ)/align.o
WRAP := $(foreach f,mat_load mat_store mat_apply pvr_prim pvr_txr_load sq_cpy spu_memload_sq cdrom_stream_request cdrom_read_sectors_ex,-Wl,--wrap=$(f))
endif
vpath %.c sys ../saturn/sys
all: $(ELF)
$(ELF): $(OBJS)
	kos-cc -Wl,--wrap=mmu_set_sq_addr $(WRAP) -o $@ $^ -lm
	@$(KOS_SIZE) $@ || true
$(OBJ)/%.o: %.c Makefile
	@mkdir -p $(dir $@)
	$(KOS_CC) $(FLAGS) $(DEFS) -c $< -o $@
$(OBJ)/%.o: ../nintendont/sys/%.cpp Makefile
	@mkdir -p $(dir $@)
	kos-c++ $(KOS_CPPFLAGS) -O2 -DALIGN -fsanitize=alignment -c $< -o $@
$(OBJ)/%.o: sys/%.S Makefile sys/jit.h
	@mkdir -p $(dir $@)
	$(KOS_CC) $(FLAGS) -c $< -o $@
creator: all
	mkdir -p ../tools/gdicreator/resources/nds
	$(KOS_OBJCOPY) -O binary -R .stack $(ELF) ../tools/gdicreator/resources/nds/1ST_READ.BIN
	$(KOS_BASE)/utils/makeip/makeip -f -g "NINTENDO DS" -c "PAPARA" ../tools/gdicreator/resources/nds/IP.BIN
clean:
	rm -rf $(OBJ) $(ELF)
.PHONY: all creator clean
-include $(OBJS:.o=.d)
