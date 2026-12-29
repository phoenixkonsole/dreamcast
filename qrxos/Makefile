# QRX OS One for Dreamcast. Needs KallistiOS (environ.sh sourced); see README.md
# make disc ALIGN=1: a disc of its own that reports accesses at addresses a real SH-4 stops at, see kernel/align.c
O := ../build/qrxos$(if $(ALIGN),-align)
D := ../dist/qrxos$(if $(ALIGN),-align)
QRXOSONE ?=
CC := kos-cc
INC := -Isdk/include
ifdef ALIGN
CC += -fsanitize=alignment -DQRX_ALIGN
export QRX_CFLAGS := -fsanitize=alignment -DQRX_ALIGN
WRAP := $(foreach f,mat_load mat_store mat_apply pvr_prim pvr_txr_load sq_cpy sq_set16 sq_set32 spu_memload spu_memload_sq cdrom_read_sectors_ex cdrom_stream_request,-Wl,--wrap=$(f))
endif
WARN := -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Wno-format-truncation -Wno-misleading-indentation
KSRC := main align video qgl qhg qflat draw input pad sound midi net proc loader ramfs console cmds shell aros_glue
ASRC := aros_exec aros_dos aros_gfx aros_intui aros_gadtools aros_gfx2
KOBJ := $(KSRC:%=$(O)/k/%.o) $(ASRC:%=$(O)/k/%.o) $(O)/k/exports.o $(O)/k/data.o
PROTO := $(wildcard sdk/include/proto/*.h)

all: $(O)/qrxos.elf
$(O)/k $(O)/disc:
	mkdir -p $@
$(KSRC:%=$(O)/k/%.o): $(O)/k/%.o: kernel/%.c kernel/kernel.h sdk/include/qrx/qrx.h sdk/include/qrx/qgl.h sdk/include/qrx/qhg.h | $(O)/k
	$(CC) -O2 $(WARN) $(INC) -I$(KOS_BASE)/addons/include -c $< -o $@
$(ASRC:%=$(O)/k/%.o): $(O)/k/%.o: kernel/%.c kernel/aros_int.h sdk/include/qrx/qrx.h $(PROTO) | $(O)/k
	$(CC) -O2 $(WARN) -Wno-pointer-sign -std=gnu17 $(INC) -c $< -o $@
$(O)/k/exports.c: tools/exports.py kernel/exports.txt sdk/include/qrx/qrx.h sdk/include/qrx/qgl.h sdk/include/qrx/qhg.h $(PROTO) | $(O)/k
	(cat kernel/exports.txt; echo $(if $(ALIGN),__ubsan_handle_type_mismatch_v1 __ubsan_handle_type_mismatch_v1_abort)) > $(O)/k/exports.txt
	python3 tools/exports.py $@ $(O)/k/exports.txt sdk/include/qrx/qrx.h sdk/include/qrx/qgl.h sdk/include/qrx/qhg.h $(PROTO)
$(O)/k/exports.o: $(O)/k/exports.c
	$(CC) -O2 -fno-builtin -c $< -o $@
$(O)/assets/fonts.bin: tools/assets.py
	python3 tools/assets.py $(O)/assets $(QRXOSONE)
$(O)/k/data.o: $(O)/assets/fonts.bin | $(O)/k
	printf '.section .rodata\n.align 5\n.globl _font_data\n_font_data: .incbin "$(O)/assets/fonts.bin"\n.align 5\n.globl _icon_data\n_icon_data: .incbin "$(O)/assets/icons.bin"\n' > $(O)/k/data.s
	kos-as $(O)/k/data.s -o $@
$(O)/qrxos.elf: $(KOBJ)
	$(CC) -Wl,--wrap=fs_read,--wrap=fs_close $(WRAP) -o $@ $(KOBJ) -L$(KOS_BASE)/addons/lib/dreamcast -lppp -lkosutils -lm
	sh-elf-size $@

# ---- the disc's files: $(D)/sys is SYS:
SYS := $(D)/sys
CCMD := $(patsubst c/aros/%.c,$(SYS)/C/%,$(wildcard c/aros/*.c))
APPS := $(SYS)/Apps/Cube3D $(SYS)/Apps/Paint
DEMO := $(patsubst apps/aros/%.c,$(SYS)/Apps/AROS/%,$(wildcard apps/aros/*.c))
SDK := sdk/qrx-cc $(PROTO) sdk/include/qrx/qrx.h sdk/include/qrx/qgl.h sdk/include/qrx/qhg.h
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
# ---- the runtimes for Linux, Windows and AmigaOS 3.x, from the sources of QRX OS One
R := $(O)/rt
RCC := sdk/qrx-cc -w -DQRX_DC $(RTDEFS)
$(O)/rt/win32/%.o: RCC += -DQRX_INPROC_HOSTAPI -I$(O)/rt/core -I$(O)/rt/win32
$(R)/.adapted: runtimes/adapt.py $(wildcard runtimes/*.h runtimes/*.c)
	python3 runtimes/adapt.py $(QRXOSONE) $(R)
	touch $@
$(R)/libqmath.a: $(R)/.adapted
	@mkdir -p $(R)/qm
	ls $(R)/qmath/*.c | xargs -P4 -I{} sh -c '$(RCC) -std=gnu99 -fno-builtin -I$(R)/qmath/include -I$(R)/qmath -c {} -o $(R)/qm/$$(basename {} .c).o'
	sh-elf-ar rcs $@ $(R)/qm/*.o
LINUX := core/qrx86core linux/qrx86linux linux/qrx_i386_main linux/qrx_x11
$(R)/%.o: $(R)/.adapted $(SDK)
	$(RCC) -I$(R)/qmath -c $(R)/$*.c -o $@
$(SYS)/Runtimes/qrx-i386: $(LINUX:%=$(R)/%.o) $(R)/libqmath.a
	@mkdir -p $(@D)
	QRX_UNSTRIPPED=$(R)/$(@F).elf sdk/qrx-cc -o $@ $^
WIN := core/qrx86core $(addprefix win32/,hle ne pe kernel user gdi ansi files dx extra threads compat com storage crypt mcifile net dplay sound_ec64 backend_headless backend_dc gpugame_dc qrx_win32_main modern wbridge hostapi_inproc qrx_hostapi qrx_hostapi_d3d qrx_hostapi_gl qrx_hostapi_glide)
$(SYS)/Runtimes/qrx-win32: $(WIN:%=$(R)/%.o) $(R)/libqmath.a
	@mkdir -p $(@D)
	QRX_UNSTRIPPED=$(R)/$(@F).elf sdk/qrx-cc -o $@ $^
OS3 := qrx-os3 qrx_mos qrx_mos_exec qrx_mos_dos qrx_mos_libs qrx_mos_gui qrx_mos_native qrx_mos_stubs qrx_mos_ahi qrx_mos_math qrx_mos_icon qrx_mos_iffparse \
	qrx_mos_os3libs qrx_mos_datatypes qrx_mos_rexxbridge qrx_mos_socket qrx_os3_bridge qrx_os4_boopsi qrx_os4_reaction qrx_os4_gfx qrx_os4_png qrx_os4_jpeg qrx_os4_ilbm qrx_os3 qrx_os3_math qrx_os3_audio qrx_os3_ocs qrx_os3_libs68 qrx_os3_handler qrx68100ec64 os3_dc
$(R)/os3/%.o: $(R)/.adapted $(SDK)
	$(RCC) -D__thread= -std=gnu99 -Wno-incompatible-pointer-types -I$(R)/os3 -c $(R)/os3/$*.c -o $@
$(SYS)/Runtimes/QRXOS3: $(OS3:%=$(R)/os3/%.o)
	@mkdir -p $(@D)
	QRX_UNSTRIPPED=$(R)/$(@F).elf sdk/qrx-cc -o $@ $^
WAPP := $(wildcard $(QRXOSONE)/qrx-os-one/*/x86-runtime-22.5.12/win32/apps/prebuilt)
$(SYS)/Windows/%.exe: $(WAPP)/%.exe
	@mkdir -p $(@D)
	cp $< $@
$(SYS)/Linux/busybox: $(wildcard $(QRXOSONE)/upstream/busybox/busybox-static_*_i386.deb)
	@mkdir -p $(@D) $(O)/bb
	dpkg-deb -x $< $(O)/bb
	cp $(O)/bb/usr/bin/busybox $@
X11SRC = $(wildcard $(QRXOSONE)/qrx-os-one/*/x86-runtime-22.5.12/tests/x11-guest.c)
$(SYS)/Linux/x11demo: $(X11SRC)
	@mkdir -p $(@D)
	gcc -m32 -nostdlib -static -fno-pie -no-pie -fno-stack-protector -O1 -s -DQRX_X11_HOLD -o $@ $<
$(SYS)/Linux/bench: apps/linux/bench.c
	@mkdir -p $(@D)
	gcc -m32 -nostdlib -static -fno-pie -no-pie -fno-stack-protector -O1 -s -o $@ $<
$(SYS)/Amiga/HippoPlayer/HiP: tools/extras.sh tools/makemod.py
	tools/extras.sh $(QRXOSONE) $(SYS) $(O)/extras
	touch $@
# MUI for the Amiga programs (AROS Public License)
$(SYS)/Amiga/Libs/muimaster.library: $(wildcard third_party/zune68/Libs/* third_party/zune68/Libs/MUI/*)
	@mkdir -p $(@D)
	cp -r third_party/zune68/Libs/. $(@D)/
	cp third_party/zune68/LICENSE $(@D)/Zune68.licence
	touch $@
$(SYS)/readme.txt: disc/readme.txt
	@mkdir -p $(@D)
	cp $< $@
runtimes: $(SYS)/Runtimes/QRXOS3 $(SYS)/Runtimes/qrx-win32 $(SYS)/Windows/qrxclock.exe $(SYS)/Windows/dxtest.exe $(SYS)/Runtimes/qrx-i386 $(SYS)/Linux/busybox $(SYS)/Linux/x11demo $(SYS)/Linux/bench
.PHONY: runtimes extras disc
extras: $(SYS)/Amiga/HippoPlayer/HiP $(SYS)/Amiga/Libs/muimaster.library
sys: $(CCMD) $(DEMO) $(APPS) $(SYS)/Wallpapers/Horizon.565 $(SYS)/readme.txt
disc: all sys runtimes extras
	tools/check-exports.sh $(O)/k/exports.c $(SYS)/Runtimes/* $(SYS)/Apps/Cube3D $(SYS)/Apps/Paint $(CCMD) $(DEMO)
	tools/make-disc.sh $(O)/qrxos.elf $(SYS) $(D)/disc
clean:
	rm -rf $(O)
.PHONY: all sys clean
