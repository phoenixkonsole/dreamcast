# The emulator of Mega Drive, Mega CD and 32X for the Dreamcast, see README.md.
#
#   source $KOS_BASE/environ.sh && make -C megadrive     build/megadrive/megadrive.elf
#   make -C megadrive creator                            program and boot sector for tools/gdicreator
#   make -C megadrive/tests                              the version for the PC
OUT  := ../build/megadrive
Y    := ../engine/yabause
GEN  := $(OUT)/gen
OBJ  := $(OUT)/dc$(NAME)
DEFS := $(if $(STATS),-DSTATS=$(STATS)) $(if $(PROFILE),-DPROFILE=$(PROFILE)) $(if $(PROFILE_N),-DPROFILE_N=$(PROFILE_N)) $(if $(DISC_TEST),-DDISC_TEST=$(DISC_TEST)) $(if $(KEYS),'-DKEYS="$(KEYS)"') $(if $(HANDS),'-DHANDS="$(HANDS)"')
FLAGS := $(KOS_CFLAGS) -std=gnu11 -O2 -ffast-math -fsingle-precision-constant -fno-strict-aliasing -Wall -Wno-misleading-indentation -Wno-unused -Wno-parentheses -MMD -MP -DM68K_JIT -DSH2_JIT -Isys -I$(GEN)
OBJS := $(addprefix $(OBJ)/,$(notdir $(patsubst %.c,%.o,$(wildcard sys/*.c)) $(patsubst %.S,%.o,$(wildcard sys/*.S))) pack.o)
ELF  := $(OUT)/megadrive$(NAME).elf
vpath %.c sys ../saturn/sys
all: $(ELF)
$(ELF): $(OBJS)
	kos-cc -o $@ $^ -lm
	@$(KOS_SIZE) $@ || true
$(OBJ)/%.o: %.c Makefile $(GEN)/c68k_ini.inc
	@mkdir -p $(dir $@)
	$(KOS_CC) $(FLAGS) $(if $(filter dc_main.c,$(<F)),$(DEFS)) $(if $(filter m68k.c,$(<F)),-w) -c $< -o $@
$(OBJ)/%.o: sys/%.S Makefile sys/m68kjit.h sys/sh2jit.h
	@mkdir -p $(dir $@)
	$(KOS_CC) $(FLAGS) -c $< -o $@
$(GEN)/c68k_ini.inc:
	$(MAKE) -C tests ../$(GEN)/c68k_ini.inc
creator: all
	mkdir -p ../tools/gdicreator/resources/megadrive
	$(KOS_OBJCOPY) -O binary -R .stack $(ELF) ../tools/gdicreator/resources/megadrive/1ST_READ.BIN
	$(KOS_BASE)/utils/makeip/makeip -f -g "MEGA DRIVE EMULATOR" -c "PAPARA" ../tools/gdicreator/resources/megadrive/IP.BIN
clean:
	rm -rf $(OBJ) $(ELF)
.PHONY: all creator clean
-include $(OBJS:.o=.d)
