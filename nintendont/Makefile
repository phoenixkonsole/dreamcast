# Nintendon't, the N64 emulator for the Dreamcast, see README.md.
#
#   source $KOS_BASE/environ.sh && make -C nintendont      build/nintendont/nintendont.elf
#   make -C nintendont creator                             program and boot sector for tools/gdicreator
#   make -C nintendont/tests                               the version for the PC, and the tests of the recompiler
# For tests: KEYS="60:start 300:a" presses buttons by the picture, STATS=1 prints what a second costs, STATS=2 only how long it takes, PROFILE=n where the time goes
OUT  := ../build/nintendont
OBJ  := $(OUT)/dc$(NAME)
DEFS := $(if $(STATS),-DSTATS=$(STATS)) $(if $(PROFILE),-DPROFILE=$(PROFILE)) $(if $(KEYS),'-DKEYS="$(KEYS)"') $(if $(INTERPRETER),-DINTERPRETER) $(if $(TRACE),-DTRACE) $(if $(PROBE),-DPROBE) $(EXTRA) $(if $(FAULTS),-DFAULTS=$(FAULTS))
FLAGS := $(KOS_CFLAGS) -std=gnu11 -O2 -ffast-math -fsingle-precision-constant -fno-strict-aliasing -Wall -Wno-misleading-indentation -Wno-unused-variable -Wno-parentheses -MMD -MP -DDREAMCAST -DRSP_JIT -Isys
OBJS := $(addprefix $(OBJ)/,$(addsuffix .o,cpu interp mem unpack rsp rspknown rdp hle gfx alist alistf alistf_asm jit jit_asm rspjit video sound pack main))
ELF  := $(OUT)/nintendont$(NAME).elf
# ALIGN=1 NAME=-align: finds what only the real console refuses, see sys/align.cpp
ifdef ALIGN
DEFS += -DALIGN -fsanitize=alignment
OBJS += $(OBJ)/align.o
WRAP := $(foreach f,mat_load mat_store mat_apply pvr_prim pvr_txr_load sq_cpy spu_memload_sq cdrom_stream_request cdrom_read_sectors_ex,-Wl,--wrap=$(f))
endif
# printf() and its like without %f, which nobody uses here: 22 KB less
NO_FLOATS := $(foreach f,svf vf,-Wl,-u,__$(f)iprintf_r -Wl,--defsym=__$(f)printf_r=__$(f)iprintf_r)
vpath %.c sys ../saturn/sys
all: $(ELF)
$(ELF): $(OBJS)
	kos-cc -Wl,--wrap=mmu_set_sq_addr $(WRAP) $(NO_FLOATS) -o $@ $^ -lm
	@$(KOS_SIZE) $@ || true
# what is hardly used is small: each KB is missing for the game
$(OBJ)/interp.o $(OBJ)/pack.o $(OBJ)/main.o: DEFS += -Os
$(OBJ)/%.o: %.c Makefile
	@mkdir -p $(dir $@)
	$(KOS_CC) $(FLAGS) $(DEFS) -c $< -o $@
$(OBJ)/%.o: sys/%.cpp Makefile
	@mkdir -p $(dir $@)
	kos-c++ $(KOS_CPPFLAGS) -O2 -DALIGN -fsanitize=alignment -c $< -o $@
$(OBJ)/%.o: sys/%.S Makefile sys/jit.h
	@mkdir -p $(dir $@)
	$(KOS_CC) $(FLAGS) -c $< -o $@
creator: all
	mkdir -p ../tools/gdicreator/resources/nintendont
	$(KOS_OBJCOPY) -O binary -R .stack $(ELF) ../tools/gdicreator/resources/nintendont/1ST_READ.BIN
	$(KOS_BASE)/utils/makeip/makeip -f -g "NINTENDON'T" -c "PAPARA" ../tools/gdicreator/resources/nintendont/IP.BIN
clean:
	rm -rf $(OBJ) $(ELF)
.PHONY: all creator clean
-include $(OBJS:.o=.d)
