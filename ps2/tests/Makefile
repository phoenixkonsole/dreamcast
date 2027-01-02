# The emulator on a PC, see host.c:                 make -C ps2/tests
# The same with the recompiler, under qemu-sh4:     make -C ps2/tests sh4
O := ../../build/ps2
CORE := ee native machine origin kernel iop iopk gs vif vu ipu mpeg film
F := -std=gnu11 -O2 -g -fno-strict-aliasing -Wall -Wno-misleading-indentation -MMD -MP $(EXTRA)
all: $(O)/host
$(O)/host: $(addprefix $(O)/pc/,$(addsuffix .o,$(CORE) host))
	$(CC) -o $@ $^ -lm
$(O)/pc/%.o: ../sys/%.c Makefile
	@mkdir -p $(dir $@)
	$(CC) $(F) -c $< -o $@
$(O)/pc/%.o: %.c Makefile
	@mkdir -p $(dir $@)
	$(CC) $(F) -c $< -o $@
# The decoder for films against ffmpeg, in the ways a film can be written
ipu: $(O)/pc/ipu.o
	$(CC) $(F) -I../sys -o $(O)/ipu ipu.c $(O)/pc/ipu.o
	for w in "-intra_vlc 1" "-intra_vlc 0" "-alternate_scan 1 -flags +ildct" "-non_linear_quant 1 -qmax 28 -dc 10" "-dc 9 -q:v 1"; do \
		ffmpeg -v error -y -f lavfi -i testsrc2=size=320x240:duration=0.4 -pix_fmt yuv420p -c:v mpeg2video -g 1 -bf 0 -q:v 4 $$w -f mpeg2video $(O)/ipu.m2v && \
		ffmpeg -v error -y -i $(O)/ipu.m2v -sws_flags neighbor+accurate_rnd -pix_fmt rgb24 -f rawvideo $(O)/ipu.rgb && echo "$$w" && $(O)/ipu $(O)/ipu.m2v $(O)/ipu.rgb 320 240 2.5 $(O)/ipu.ppm || exit 1; done
# The player's decoder against ffmpeg, which can halve pictures while it decodes, too. FILMS: others than the made ones
mpeg: $(O)/mpeg
	for w in "-g 12 -bf 2" "-g 12 -bf 2 -flags +ildct+ilme -top 1" "-g 12 -bf 0 -intra_vlc 1 -alternate_scan 1 -non_linear_quant 1 -qmax 28 -dc 10" "-g 1 -q:v 2"; do \
		ffmpeg -v error -y -f lavfi -i testsrc2=size=640x448:duration=2 -pix_fmt yuv420p -c:v mpeg2video -b:v 6M $$w -f mpeg2video $(O)/mpeg.m2v && sh mpeg.sh "$$w" $(O)/mpeg.m2v || exit 1; done
	for f in $(FILMS); do ffmpeg -v error -y -i $$f -map 0:v -c copy -t 20 -f mpeg2video $(O)/mpeg.m2v; sh mpeg.sh $$f $(O)/mpeg.m2v || exit 1; done
$(O)/mpeg: $(O)/pc/mpeg.o $(O)/pc/mpeg_test.o
	$(CC) -o $@ $^
# The loops of native.c against the interpreter, with the code of programs that have them: build/ps2/native PROGRAM...
native: $(O)/native
$(O)/native: $(addprefix $(O)/pc/,$(addsuffix .o,ee native vu native_test))
	$(CC) -o $@ $^ -lm
SH := sh4-linux-gnu-gcc
SHO := $(O)/sh4
SHF := $(F) -DJIT -ffp-contract=off -static -Wl,-Ttext-segment=0x60000000
sh4: $(SHO)/host $(SHO)/jit $(SHO)/vu $(SHO)/native
$(SHO)/native: $(addprefix $(SHO)/,$(addsuffix .o,ee native vu sh jit jit_asm native_test))
	$(SH) $(SHF) -o $@ $^ -lm
$(SHO)/host: $(addprefix $(SHO)/,$(addsuffix .o,$(CORE) jit jit_asm vujit sh host))
	$(SH) $(SHF) -o $@ $^ -lm
$(SHO)/jit: $(addprefix $(SHO)/,$(addsuffix .o,ee native jit jit_asm vu sh test))
	$(SH) $(SHF) -o $@ $^ -lm
$(SHO)/vu: $(addprefix $(SHO)/,$(addsuffix .o,vu vujit jit_asm vutest))
	$(SH) $(SHF) -o $@ $^ -lm
$(SHO)/%.o: ../sys/%.c Makefile
	@mkdir -p $(dir $@)
	$(SH) $(SHF) -c $< -o $@
$(SHO)/%.o: ../sys/%.S ../sys/jit.h
	@mkdir -p $(dir $@)
	$(SH) -c $< -o $@
$(SHO)/%.o: %.c Makefile
	@mkdir -p $(dir $@)
	$(SH) $(SHF) -c $< -o $@
.PHONY: all sh4 native mpeg
-include $(wildcard $(SHO)/*.d)
-include $(wildcard $(O)/pc/*.d)
