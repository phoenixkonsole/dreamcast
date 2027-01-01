# The Neo Geo emulator for the Dreamcast, see README.md.
#
#   source $KOS_BASE/environ.sh && make -C neogeo      build/neogeo/neogeo.elf
#   make -C neogeo creator                             program and boot sector for tools/gdicreator
#   make -C neogeo jit-test                            build/neogeo/jit.elf, checks the recompiler
#   make -C neogeo bios                                sys/bios_code.h out of sys/bios.S
#   make -C neogeo/tests                               the reference version for the PC
# For tests: KEYS="60:s 300:a" presses buttons by the picture, STATS=1 prints what a second costs (tests/speed.py), STATS=2 much more, PROFILE=n where the time goes
OUT  := ../build/neogeo
Y    := ../engine/yabause
OBJ  := $(OUT)/dc
DEFS := $(if $(STATS),-DSTATS=$(STATS)) $(if $(PROFILE),-DPROFILE=$(PROFILE)) $(if $(KEYS),'-DKEYS="$(KEYS)"') $(if $(INTERPRETER),-DINTERPRETER) $(if $(SHOT),'-DSHOT=$(SHOT)') $(EXTRA)
FLAGS := $(KOS_CFLAGS) -std=gnu11 -O2 -ffast-math -fno-strict-aliasing -Wall -Wno-misleading-indentation -Wno-unused-variable -Wno-parentheses -Wno-unused-function -Wno-char-subscripts -Wno-unused-value -MMD -MP \
         -DDREAMCAST -DC68K_NEOGEO -DHAVE_C68K -Isys -I$(Y) -I$(OUT)
CORE := mem bios cd cart z80 ym2610 draw c68k c68kexec m68kjit m68kjit_asm
DC   := video sound disc small main pack
ELF  := $(OUT)/neogeo$(NAME).elf
CO   := $(addprefix $(OBJ)/,$(addsuffix .o,$(CORE)))
DO   := $(addprefix $(OBJ)$(NAME)/,$(addsuffix .o,$(DC)))
vpath %.c sys $(Y)/c68k tests
vpath %.S sys
vpath pack.c ../saturn/sys
all: $(ELF)
$(ELF): $(CO) $(DO)
	kos-cc -o $@ $^ -lm
	@$(KOS_SIZE) $@ 2>/dev/null || true
$(OBJ)/c68k.o $(OBJ)/c68kexec.o: FLAGS += -w
$(OUT)/c68k_ini.inc: $(Y)/c68k/gen68k.c $(Y)/c68k/gen68k.inc
	@mkdir -p $(OUT)
	cc -w -DC68K_GEN -DC68K_FIXED -I$(Y) -o $(OUT)/gen68k $(Y)/c68k/gen68k.c $(Y)/c68k/c68k.c $(Y)/c68k/c68kexec.c
	cd $(OUT) && ./gen68k >/dev/null
$(OBJ)/%.o: %.c Makefile $(OUT)/c68k_ini.inc
	@mkdir -p $(OBJ)
	@$(KOS_CC) $(FLAGS) $(EXTRA) -c $< -o $@
$(OBJ)/%.o: %.S Makefile sys/m68kjit.h
	@mkdir -p $(OBJ)
	@$(KOS_CC) $(FLAGS) -c $< -o $@
ifneq ($(NAME),)
$(OBJ)$(NAME)/%.o: %.c Makefile
	@mkdir -p $(OBJ)$(NAME)
	@$(KOS_CC) $(FLAGS) $(DEFS) -c $< -o $@
endif
$(OBJ)/video.o $(OBJ)/sound.o $(OBJ)/disc.o $(OBJ)/main.o: FLAGS += $(DEFS)
creator: all
	mkdir -p ../tools/gdicreator/resources/neogeo
	$(KOS_OBJCOPY) -O binary -R .stack $(ELF) ../tools/gdicreator/resources/neogeo/1ST_READ.BIN
	$(KOS_BASE)/utils/makeip/makeip -f -g "NEO GEO EMULATOR" -c "PAPARA" ../tools/gdicreator/resources/neogeo/IP.BIN
jit-test: $(OUT)/jit.elf
$(OBJ)/jit68.o: FLAGS += -DTESTS=$(or $(TESTS),3000) -DFIRST=$(or $(FIRST),0)
$(OUT)/jit.elf: $(CO) $(OBJ)/jit68.o
	kos-cc -o $@ $^ -lm
bios:
	m68k-linux-gnu-as -m68000 -o $(OUT)/b.o sys/bios.S
	m68k-linux-gnu-ld -Ttext 0xC00000 -o $(OUT)/b.elf $(OUT)/b.o
	m68k-linux-gnu-objcopy -O binary $(OUT)/b.elf $(OUT)/b.bin
	python3 sys/bios_make.py $(OUT)/b.bin sys/bios_code.h
clean:
	rm -rf $(OBJ) $(OUT)/*.elf
.PHONY: all creator jit-test bios clean
-include $(CO:.o=.d) $(DO:.o=.d)
