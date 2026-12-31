# The emulator on the PC, without Dreamcast: make -C threedo/host
#   emu         this port with Opera's plain interpreters
#   emu.sh4     the same program for a Linux on SH-4, with the recompilers (runs under qemu-sh4)
#   ref         untouched Opera, to compare with: make ref OPERA=/path/to/opera-libretro
OUT ?= build
OPERA ?=
ENG = ../engine/opera
FLAGS = -O2 -g -std=gnu11 -Wall -Wno-unused -fno-strict-aliasing -I../sys -I$(ENG) -I$(ENG)/compat -ffunction-sections -fdata-sections -Wl,--gc-sections
SRC = refhost.c ../sys/machine.c $(wildcard $(ENG)/*.c)
DEPS = $(SRC) $(wildcard ../sys/*.[chS] $(ENG)/*.h) Makefile
all: $(OUT)/emu $(OUT)/emu.sh4 $(OUT)/jit_test $(OUT)/dsp_test $(OUT)/cel_test
$(OUT)/emu: $(DEPS)
	@mkdir -p $(OUT)
	gcc $(FLAGS) -o $@ $(SRC) ../sys/arm_plain.c -lm
$(OUT)/emu.sh4: $(DEPS)
	@mkdir -p $(OUT)
	sh4-linux-gnu-gcc $(FLAGS) -static -o $@ $(SRC) ../sys/arm_jit.c ../sys/sh4emit.c -lm
$(OUT)/jit_test: $(DEPS) jit_test.c
	sh4-linux-gnu-gcc $(FLAGS) -static -o $@ jit_test.c $(wildcard $(ENG)/*.c) ../sys/arm_jit.c ../sys/sh4emit.c -lm
$(OUT)/dsp_test: $(DEPS) dsp_test.c
	sh4-linux-gnu-gcc $(FLAGS) -static -o $@ dsp_test.c ../engine/opera/opera_state.c ../sys/sh4emit.c -lm
$(OUT)/cel_test: $(DEPS) cel_test.c
	gcc $(FLAGS) -w -o $@ cel_test.c $(filter-out %/opera_madam.c,$(wildcard $(ENG)/*.c)) ../sys/machine.c ../sys/arm_plain.c -lm
test: $(OUT)/jit_test $(OUT)/dsp_test $(OUT)/cel_test
	$(OUT)/cel_test 5000
	qemu-sh4 $(OUT)/jit_test 5000
	qemu-sh4 $(OUT)/dsp_test 5000
LC = $(OPERA)/libretro-common
ref: refhost.c
	@mkdir -p $(OUT)
	gcc -O2 -g -w -I$(OPERA)/libopera -I$(LC)/include -I$(OPERA) -o $(OUT)/ref refhost.c $(filter-out %bios.c,$(wildcard $(OPERA)/libopera/*.c)) \
	  $(LC)/streams/file_stream.c $(LC)/file/*.c $(LC)/lists/*.c $(LC)/vfs/vfs_implementation.c $(LC)/compat/*.c $(LC)/string/*.c $(LC)/encodings/encoding_utf.c $(LC)/time/rtime.c -lm
clean:
	rm -rf $(OUT)
.PHONY: all ref clean
