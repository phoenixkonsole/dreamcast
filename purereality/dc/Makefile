# PureReality for the Dreamcast, with the village Morgenau inside.
#   source $KOS_BASE/environ.sh && make     -> ../../build/purereality/purereality.elf
#   make disc                              -> also purereality.cdi and gdi/disc.gdi there
#   make PILOT=1                            -> plays by itself, for tests (tests/shots.py)
B  := ../../build/purereality$(if $(PILOT),-pilot)
CF := -O2 -ffast-math -std=gnu11 -Wall -Wextra -Wno-missing-field-initializers -MMD -MP -Wa,-I$(B) $(if $(PILOT),-DPILOT)

all: $(B)/purereality.elf
$(B)/world.bin: $(wildcard ../vm/*.py ../scan/*.py) ../demo/morgenau.py
	@mkdir -p $(B)
	python3 -B ../demo/morgenau.py --bundle $@
$(B)/font.bin: pack.py
	python3 -B pack.py $(B)
$(B)/%.o: %.c Makefile $(B)/world.bin $(B)/font.bin
	kos-cc $(CF) -c $< -o $@
$(B)/purereality.elf: $(B)/main.o $(B)/pr.o
	kos-cc -o $@ $^ -lm
	@sh-elf-size $@
disc: $(B)/purereality.elf
	sh-elf-objcopy -O binary -R .stack $< $(B)/1ST_READ.BIN
	DC_COMPACT_GDI=1 python3 -B disc.py $(B)/1ST_READ.BIN $(B)
# shows what convert/convert.py made: make view-disc SCENE=file
view: $(B)/view.elf
$(B)/view.elf: $(B)/view.o $(B)/scene.o $(B)/stage.o
	kos-cc -o $@ $^ -lm
	@sh-elf-size $@
view-disc: $(B)/view.elf
	sh-elf-objcopy -O binary -R .stack $< $(B)/VIEW.BIN
	mkdir -p $(B)/view
	DC_COMPACT_GDI=1 python3 -B disc.py $(B)/VIEW.BIN $(B)/view $(SCENE)
clean:
	rm -rf $(B)
.PHONY: all disc view view-disc clean
-include $(wildcard $(B)/*.d)
