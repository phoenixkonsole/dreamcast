# QRX OS One for Dreamcast. Needs KallistiOS (environ.sh sourced); see README.md
O := ../build/qrxos
D := ../dist/qrxos
QRXOSONE ?=
CC := kos-cc
INC := -Isdk/include
WARN := -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Wno-format-truncation -Wno-misleading-indentation
KSRC := main video qgl draw input sound net proc loader console cmds shell aros_glue
ASRC := aros_exec aros_dos aros_gfx aros_intui
KOBJ := $(KSRC:%=$(O)/k/%.o) $(ASRC:%=$(O)/k/%.o) $(O)/k/exports.o $(O)/k/data.o
PROTO := $(wildcard sdk/include/proto/*.h)

all: $(O)/qrxos.elf
$(O)/k $(O)/disc:
	mkdir -p $@
$(KSRC:%=$(O)/k/%.o): $(O)/k/%.o: kernel/%.c kernel/kernel.h sdk/include/qrx/qrx.h sdk/include/qrx/qgl.h | $(O)/k
	$(CC) -O2 $(WARN) $(INC) -I$(KOS_BASE)/addons/include -c $< -o $@
$(ASRC:%=$(O)/k/%.o): $(O)/k/%.o: kernel/%.c kernel/aros_int.h sdk/include/qrx/qrx.h $(PROTO) | $(O)/k
	$(CC) -O2 $(WARN) -Wno-pointer-sign -std=gnu17 $(INC) -c $< -o $@
$(O)/k/exports.c: tools/exports.py kernel/exports.txt sdk/include/qrx/qrx.h sdk/include/qrx/qgl.h $(PROTO) | $(O)/k
	python3 tools/exports.py $@ kernel/exports.txt sdk/include/qrx/qrx.h sdk/include/qrx/qgl.h $(PROTO)
$(O)/k/exports.o: $(O)/k/exports.c
	$(CC) -O2 -fno-builtin -c $< -o $@
$(O)/assets/fonts.bin: tools/assets.py
	python3 tools/assets.py $(O)/assets $(QRXOSONE)
$(O)/k/data.o: $(O)/assets/fonts.bin | $(O)/k
	printf '.section .rodata\n.align 5\n.globl _font_data\n_font_data: .incbin "$(O)/assets/fonts.bin"\n.align 5\n.globl _icon_data\n_icon_data: .incbin "$(O)/assets/icons.bin"\n' > $(O)/k/data.s
	kos-as $(O)/k/data.s -o $@
$(O)/qrxos.elf: $(KOBJ)
	$(CC) -o $@ $(KOBJ) -L$(KOS_BASE)/addons/lib/dreamcast -lppp -lkosutils -lm
	sh-elf-size $@

# ---- the disc's files: $(D)/sys is SYS:
SYS := $(D)/sys
CCMD := $(patsubst c/aros/%.c,$(SYS)/C/%,$(wildcard c/aros/*.c))
APPS := $(SYS)/Apps/Cube3D $(SYS)/Apps/Paint
DEMO := $(patsubst apps/aros/%.c,$(SYS)/Apps/AROS/%,$(wildcard apps/aros/*.c))
SDK := sdk/qrx-cc $(PROTO) sdk/include/qrx/qrx.h sdk/include/qrx/qgl.h
$(CCMD): $(SYS)/C/%: c/aros/%.c $(SDK)
	@mkdir -p $(@D)
	sdk/qrx-cc -w -DADATE='"24.12.2026"' -o $@ $<
$(DEMO): $(SYS)/Apps/AROS/%: apps/aros/%.c $(SDK)
	@mkdir -p $(@D)
	sdk/qrx-cc -w -o $@ $<
$(SYS)/Apps/Cube3D: apps/cube3d.c $(SDK)
	@mkdir -p $(@D)
	sdk/qrx-cc -Wall -o $@ $<
$(SYS)/Apps/Paint: apps/paint.c $(SDK)
	@mkdir -p $(@D)
	sdk/qrx-cc -Wall -Wno-pointer-sign -o $@ $<
$(SYS)/Wallpapers/Horizon.565: $(O)/assets/fonts.bin
	@mkdir -p $(@D)
	cp $(O)/assets/Wallpapers/*.565 $(@D)/
	touch $@
sys: $(CCMD) $(DEMO) $(APPS) $(SYS)/Wallpapers/Horizon.565
clean:
	rm -rf $(O)
.PHONY: all sys clean
