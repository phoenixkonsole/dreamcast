# The PlayStation emulator for the Dreamcast, see README.md.
#
#   source $KOS_BASE/environ.sh && make -C playstation    build/playstation/playstation.elf
#   make -C playstation creator                           program and boot sector for tools/gdicreator
#   make -C playstation NAME=-t STATS=1                  for tests, see tests/
OUT  := ../build/playstation
E    := ../engine/bloom
P    := $(E)/pcsx
KEY  := playstation
OBJ  := $(OUT)/obj
CODE_MB := 3
DEFS := $(if $(STATS),-DSTATS) $(if $(PROFILE),-DPROFILE=$(PROFILE) $(if $(PROFILE_LAST),-DPROFILE_LAST=$(PROFILE_LAST))) $(if $(DEBUG),-DDEBUG=1) $(if $(TRACE),-DTRACE=$(TRACE))

BASE := $(KOS_CFLAGS) -O2 -fno-strict-aliasing -MMD -MP -w
# the compiler for the PlayStation's code is what takes the time when a program loads something
JITOPT := -O3 -DNDEBUG
LIGHTNING := lightning jit_disasm jit_fallback jit_memory jit_names jit_note jit_print jit_rewind jit_size
LIGHTREC := blockcache constprop emitter interpreter lightrec memmanager optimizer regcache recompiler reaper tlsf
CORE := cdrom cheat database decode_xa gpu gte gte_nf gte_divider mdec misc pad plugins ppf psxbios psxcommon \
        psxcounters psxdma psxevents psxhw psxinterpreter psxmem r3000a sio spu
ZLIB := adler32 crc32 deflate inffast inflate inftrees trees zutil compress uncompr
CDEFS := -DLIGHTREC -DLIGHTREC_CUSTOM_MAP=1 -DLIGHTREC_CODE_INV=1 -DNO_SOCKET -DDISABLE_MEM_LUTS -DCODE_BUFFER_SIZE=0x$(CODE_MB)00000 \
        '-DLIGHTREC_PROG_NAME=""' -DUSE_ASYNC_CDROM -DUSE_C11_THREADS -DGPUSTATUS_POLLING_THRESHOLD=350 \
        -DGTE_USE_NATIVE_DIVIDE -DGTE_MAC123_FLAGLESS
CINC := -I$(P)/include -I$(P) -I$(P)/plugins -I$(E)/lightrec -Isys -I$(OBJ)/lightning -I$(E)/lightning/include -I$(E)/zlib

SYS  := $(patsubst sys/%.c,%,$(wildcard sys/*.c)) fast
o = $(patsubst %,$(OBJ)/$(1)/%.o,$(2))
LIBS := $(call o,lightning,$(LIGHTNING)) $(call o,lightrec,$(LIGHTREC)) $(call o,core,$(CORE) gte_sh4 emu_if plugin prim gpulib vout_pl) $(call o,z,$(ZLIB))
MINE := $(patsubst %,$(OBJ)/sys$(NAME)/%.o,$(SYS))
ELF  := $(OUT)/playstation$(NAME).elf

all: $(ELF)
$(ELF): $(LIBS) $(MINE) $(E)/openbios/openbios.bin
	kos-cc -o $@.tmp $(LIBS) $(MINE) -lpthread -lm
	@# OpenBIOS lies where the program's empty data begins; it is moved away before that is cleared
	a=$$($(KOS_CC_PREFIX)-nm $@.tmp | awk '$$3=="__bss_start"{print $$1}'); \
	$(KOS_OBJCOPY) --add-section .bios=$(E)/openbios/openbios.bin --change-section-address .bios=0x$$a --set-section-flags .bios=contents,alloc,load,data $@.tmp $@
	@rm $@.tmp
$(OBJ)/lightning/lightning.h: $(E)/lightning/include/lightning.h.in
	@mkdir -p $(dir $@)
	sed 's/@MAYBE_INCLUDE_STDINT_H@/#include <stdint.h>/' $< > $@
$(OBJ)/lightning/%.o: $(E)/lightning/lib/%.c $(OBJ)/lightning/lightning.h Makefile
	$(KOS_CC) $(BASE) $(JITOPT) -DHAVE_MMAP=0 -DSH_HAS_FPU=0 $(CINC) -c $< -o $@
$(OBJ)/lightrec/tlsf.o: $(E)/lightrec/tlsf/tlsf.c Makefile
	@mkdir -p $(dir $@)
	$(KOS_CC) $(BASE) $(CINC) -c $< -o $@
$(OBJ)/lightrec/%.o: $(E)/lightrec/%.c $(OBJ)/lightning/lightning.h Makefile sys/lightrec-config.h
	@mkdir -p $(dir $@)
	$(KOS_CC) $(BASE) $(JITOPT) -std=gnu11 -DLIGHTREC_STATIC -DLOG_LEVEL=WARNING_L -I$(E)/lightrec/tlsf $(CINC) -c $< -o $@
$(OBJ)/z/%.o: $(E)/zlib/%.c
	@mkdir -p $(dir $@)
	$(KOS_CC) $(BASE) -c $< -o $@
core = @mkdir -p $(dir $@) && $(KOS_CC) $(BASE) $(CDEFS) $(1) $(CINC) -c $< -o $@
$(OBJ)/core/psxmem.o: $(P)/libpcsxcore/psxmem.c Makefile
	$(call core,-DpsxMemReset=psxMemReset_dummy)
$(OBJ)/core/emu_if.o: $(P)/libpcsxcore/new_dynarec/emu_if.c Makefile
	$(call core)
$(OBJ)/core/plugin.o: $(P)/libpcsxcore/lightrec/plugin.c Makefile
	$(call core)
$(OBJ)/core/gpulib.o: $(P)/plugins/gpulib/gpu.c Makefile
	$(call core)
$(OBJ)/core/prim.o $(OBJ)/core/vout_pl.o: $(OBJ)/core/%.o: $(P)/plugins/gpulib/%.c Makefile
	$(call core)
$(OBJ)/core/%.o: $(P)/libpcsxcore/%.S Makefile
	$(call core)
$(OBJ)/core/%.o: $(P)/libpcsxcore/%.c Makefile
	$(call core)
$(OBJ)/sys$(NAME)/%.o: sys/%.c Makefile
	@mkdir -p $(dir $@)
	$(KOS_CC) $(BASE) $(CDEFS) $(DEFS) $(CINC) -c $< -o $@
$(OBJ)/sys$(NAME)/%.o: sys/%.s Makefile
	@mkdir -p $(dir $@)
	$(KOS_CC) $(BASE) -c $< -o $@
creator: all
	mkdir -p ../tools/gdicreator/resources/$(KEY)
	$(KOS_OBJCOPY) -O binary -R .stack $(ELF) ../tools/gdicreator/resources/$(KEY)/1ST_READ.BIN
	$(KOS_BASE)/utils/makeip/makeip -f -g "PS EMULATOR" -c "PAPARA" ../tools/gdicreator/resources/$(KEY)/IP.BIN
clean:
	rm -rf $(OUT)/obj $(OUT)/*.elf
.PHONY: all creator clean
.SECONDARY:
-include $(LIBS:.o=.d) $(MINE:.o=.d)
