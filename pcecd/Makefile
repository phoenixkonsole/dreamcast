# The PC Engine CD emulator for the Dreamcast, see README.md.
#
#   source $KOS_BASE/environ.sh && make -C pcecd       build/pcecd/pcecd.elf
#   make -C pcecd creator                              program and boot sector for tools/gdicreator
#   make -C pcecd NAME=-stats STATS=1                  prints what a second costs; also KEYS, AUTO, STATE, PROFILE, see sys/main.c
#   make -C pcecd/tests                                the reference version for the PC
OUT  := ../build/pcecd
OBJ  := $(OUT)/obj$(NAME)
KEY  := pcecd
DEFS := -DDREAMCAST $(if $(STATS),-DSTATS) $(if $(PROFILE),-DPROFILE=$(PROFILE)) $(if $(STATE),-DSTATE=$(STATE)) $(if $(TEST_JIT),-DTEST_JIT=$(TEST_JIT)) $(if $(TEST_SEED),-DTEST_SEED=$(TEST_SEED)) $(if $(KEYS),'-DKEYS="$(KEYS)"') $(if $(MENU),'-DMENU="$(MENU)"') $(if $(AUTO),-DAUTO=$(AUTO) -DAUTO_FIRST=$(or $(FIRST),0) -DAUTO_STEP=$(or $(STEP),1))
FLAGS := $(KOS_CFLAGS) -std=gnu11 -O3 -ffast-math -fsingle-precision-constant -fno-strict-aliasing -Wall -Wextra -Wno-unused-parameter -Wno-misleading-indentation -MMD -MP -Isys -I$(KOS_PORTS)/include $(DEFS)
OBJS := $(addprefix $(OBJ)/,$(addsuffix .o,cpu jit jittest pce video psg cdu bios psgbios font pack dcvideo dcsound dcdisc main))
ELF  := $(OUT)/pcecd$(NAME).elf
vpath %.c sys
vpath %.S sys

all: $(ELF)
$(ELF): $(OBJS)
	kos-cc -o $@ $^ -lkosfat -lm
	@$(KOS_SIZE) $@ 2>/dev/null || true
creator: all
	mkdir -p ../tools/gdicreator/resources/$(KEY)
	$(KOS_OBJCOPY) -O binary -R .stack $(ELF) ../tools/gdicreator/resources/$(KEY)/1ST_READ.BIN
	$(KOS_BASE)/utils/makeip/makeip -f -g "PC ENGINE CD" -c "PASCAL PAPARA" ../tools/gdicreator/resources/$(KEY)/IP.BIN
$(OBJ)/%.o: %.c Makefile
	@mkdir -p $(OBJ)
	$(KOS_CC) $(FLAGS) -c $< -o $@
$(OBJ)/%.o: %.S Makefile $(wildcard sys/*.jis)
	@mkdir -p $(OBJ)
	$(KOS_CC) $(FLAGS) -c $< -o $@
clean:
	rm -rf $(OUT)/obj* $(OUT)/*.elf
.PHONY: all creator clean
-include $(OBJS:.o=.d)
