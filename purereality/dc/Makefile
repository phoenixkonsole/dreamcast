# PureReality for the Dreamcast, with the village Morgenau inside.
#   source $KOS_BASE/environ.sh && make     -> ../../build/purereality/purereality.elf
#   make disc                              -> also purereality.cdi and gdi/disc.gdi there
#   make PILOT=1                            -> plays by itself, for tests (tests/shots.py)
B  := ../../build/purereality$(if $(PILOT),-pilot)
CF := -O2 -ffast-math -std=gnu11 -Wall -Wextra -Wno-missing-field-initializers -MMD -MP -Wa,-I$(B) $(if $(PILOT),-DPILOT)

# the compiler stops with an error of its own at the many sines in there otherwise
$(B)/noise.o: CF += -fno-fast-math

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
# what convert/convert.py made, and a world inside it (demo/alltag.py), if one is given: make play-disc SCENE=file [WORLD=file]
play: $(B)/play.elf
$(B)/play.elf: $(B)/play.o $(B)/hud.o $(B)/act.o $(B)/noise.o $(B)/scene.o $(B)/stage.o $(B)/pr.o
	kos-cc -o $@ $^ -lm
	@sh-elf-size $@
play-disc: $(B)/play.elf
	sh-elf-objcopy -O binary -R .stack $< $(B)/PLAY.BIN
	mkdir -p $(B)/play
	python3 -B ../demo/music.py $(B)/music
	DC_COMPACT_GDI=1 python3 -B disc.py $(B)/PLAY.BIN $(B)/play $(SCENE) $(WORLD) $(B)/music/TAG.PRM $(B)/music/NACHT.PRM $(B)/music/KAMPF.PRM
# a level of a game with its own Blueprints (convert/game.py): make live-disc SCENE=file.prs LOGIC=file.prg [SCRIPT=PILOT.TXT]
# or several levels, the first one begins: make live-disc LEVELS="--level Menu menu --level Map1 map1" for menu.prs, menu.prg ...
live: $(B)/live.elf
$(B)/live.elf: $(B)/live.o $(B)/noise.o $(B)/game.o $(B)/scene.o $(B)/stage.o
	kos-cc -o $@ $^ -lm
	@sh-elf-size $@
live-disc: $(B)/live.elf
	sh-elf-objcopy -O binary -R .stack $< $(B)/LIVE.BIN
	mkdir -p $(B)/live
	DC_COMPACT_GDI=1 python3 -B disc.py $(B)/LIVE.BIN $(B)/live $(LEVELS) $(SCENE) $(LOGIC) $(SCRIPT)
# New York to fly over, walk and drive in: make city-disc CITY=directory with CITY.IDX, CITY.DAT, FACES.DAT (newyork/) and cast.prs, cast.prt (convert/cast.py)
city: $(B)/city.elf
$(B)/stage_town.o: stage.c town_draw.h marks_draw.h town.h view.h hide.h fine.h
	kos-cc $(KOS_CFLAGS) -DTOWN -fno-inline-functions-called-once -c $< -o $@
$(B)/city.o: KOS_CFLAGS += -fno-inline-functions-called-once     # all of it in main() is more than the compiler can take
$(B)/city.elf: $(B)/city.o $(B)/noise.o $(B)/scene.o $(B)/stage_town.o
	kos-cc -o $@ $^ -lm
	@sh-elf-size $@
city-disc: $(B)/city.elf
	sh-elf-objcopy -O binary -R .stack $< $(B)/CITY.BIN
	mkdir -p $(B)/city
	python3 -B ../demo/music.py $(B)/music
	DC_COMPACT_GDI=1 python3 -B disc.py $(B)/CITY.BIN $(B)/city $(CITY)/cast.prs $(CITY)/cast.prt $(CITY)/CITY.IDX $(CITY)/CITY.DAT $(CITY)/FACES.DAT $(wildcard $(CITY)/MARKS.DAT) $(B)/music/TAG.PRM
# the program and what else the disc creator needs (tools/gdicreator)
CREATOR := ../../tools/gdicreator/resources/purereality
creator: $(B)/play.elf
	sh-elf-objcopy -O binary -R .stack $< $(CREATOR)/1ST_READ.BIN
	python3 -B ../demo/music.py $(CREATOR)
	python3 -B disc.py --ip $(CREATOR)/IP.BIN
clean:
	rm -rf $(B)

.PHONY: all disc play play-disc live live-disc city city-disc creator clean
-include $(wildcard $(B)/*.d)
