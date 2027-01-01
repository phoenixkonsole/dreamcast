# The 3DO emulator for the Dreamcast, see README.md.
#
#   source $KOS_BASE/environ.sh && make -C threedo      build/threedo/threedo.elf
#   make -C threedo creator                             program and boot sector for tools/gdicreator
#   make -C threedo/host                                the version for the PC, and the tests of the recompilers
# For tests: KEYS="60:start 300:a 320:-", STATS=1, GAME=n (starts that one of the disc), SWAP="600:1", PADS="600:lt+rt+start", PROFILE=n, GPUCHECK=n, see sys/main.c
OUT  := ../build/threedo
OBJ  := $(OUT)/dc$(NAME)
DEFS := $(if $(STATS),-DSTATS=$(STATS)) $(if $(PROFILE),-DPROFILE=$(PROFILE)) $(if $(GPUCHECK),-DGPUCHECK=$(GPUCHECK)) $(if $(KEYS),'-DKEYS="$(KEYS)"') $(if $(SWAP),'-DSWAP="$(SWAP)"') $(if $(PADS),'-DPADS="$(PADS)"') $(if $(GAME),-DGAME=$(GAME)) $(EXTRA)
FLAGS := $(KOS_CFLAGS) -std=gnu11 -O2 -ffast-math -fno-strict-aliasing -Wall -Wno-misleading-indentation -Wno-unused -Wno-parentheses -Wno-incompatible-pointer-types -MMD -MP \
	-DFAST_CELS_ONLY -ffunction-sections -fdata-sections -Isys -Iengine/opera -Iengine/opera/compat
SRC  := $(filter-out sys/arm_plain.c,$(wildcard sys/*.c)) $(wildcard engine/opera/*.c)
OBJS := $(patsubst %.c,$(OBJ)/%.o,$(notdir $(SRC)))
ELF  := $(OUT)/threedo$(NAME).elf
vpath %.c sys engine/opera
all: $(ELF)
$(ELF): $(OBJS)
	kos-cc -Wl,--gc-sections -o $@ $^ -lm
	@$(KOS_SIZE) $@ || true
$(OBJ)/%.o: %.c Makefile
	@mkdir -p $(dir $@)
	$(KOS_CC) $(FLAGS) $(DEFS) -c $< -o $@
creator: all
	mkdir -p ../tools/gdicreator/resources/threedo
	$(KOS_OBJCOPY) -O binary -R .stack $(ELF) ../tools/gdicreator/resources/threedo/1ST_READ.BIN
	$(KOS_BASE)/utils/makeip/makeip -f -g "3DO" -c "PAPARA" ../tools/gdicreator/resources/threedo/IP.BIN
clean:
	rm -rf $(OBJ) $(ELF)
.PHONY: all creator clean
-include $(OBJS:.o=.d)
