# SPALTZEIT für Dreamcast.
#   make assets   Insel, Texturen, Modelle, Töne (Python mit numpy und Pillow)
#   make          build/spaltzeit/spaltzeit.elf (KallistiOS-Umgebung nötig)
#   make tour     dasselbe mit festen Ansichten für Bilder und Messungen
#   make offen    Rundreise ohne Verdeckung, zum Bildvergleich
#   make pilot    dasselbe mit Testspieler, für den Lauf in Flycast
#   make test     spielt das Kapitel auf dem PC durch
OUT  := ../build/spaltzeit
RD   := $(OUT)/romdisk
SRC  := main game night world render creature
HDR  := $(wildcard src/*.h)
FLAGS := -std=gnu++20 -O2 -ffast-math $(if $(KOS_BASE),-mfsrra -mfsca) -Wall -Wextra -Wno-missing-field-initializers

all: $(OUT)/spaltzeit.elf
tour: $(OUT)/tour.elf
offen: $(OUT)/offen.elf
pilot: $(OUT)/pilot.elf
assets: $(RD)/world.bin $(RD)/night.bin

$(RD)/world.bin: tools/make_assets.py $(wildcard art/* art/sfx/*)
	rm -rf $(RD)
	python3 tools/make_assets.py $(RD)

$(RD)/night.bin: tools/make_night.py src/night.h $(RD)/world.bin
	python3 tools/make_night.py $(RD)

$(OUT)/romdisk.o: $(RD)/world.bin $(RD)/night.bin
	$(KOS_GENROMFS) -f $(OUT)/romdisk.img -d $(RD)
	$(KOS_BASE)/utils/bin2o/bin2o $(OUT)/romdisk.img romdisk $@
	rm -f $(OUT)/romdisk.img

$(OUT)/%.o: src/%.cpp $(HDR)
	kos-c++ $(FLAGS) -c $< -o $@
# GCC 15.2 bricht an dieser Datei mit -mfsca intern ab
$(OUT)/creature.o: FLAGS += -mno-fsca
$(OUT)/start.o: src/start.c
	kos-cc -c $< -o $@
# -O1: GCC 15.2 bricht hier mit -O2 intern ab. Betrifft nur die Rundreise.
$(OUT)/main-tour.o: src/main.cpp $(HDR)
	kos-c++ $(FLAGS) -O1 -DTOUR $(if $(VIEW),-DVIEW='"$(VIEW)"') -c $< -o $@

# Rundreise ohne Verdeckung: die Bilder müssen denen von „tour“ gleichen
$(OUT)/main-offen.o: src/main.cpp $(HDR)
	kos-c++ $(FLAGS) -O1 -DTOUR $(if $(VIEW),-DVIEW='"$(VIEW)"') -DOFFEN -c $< -o $@

$(OUT)/main-pilot.o: src/main.cpp $(HDR) tests/pilot.h
	kos-c++ $(FLAGS) -DPILOT -c $< -o $@

$(OUT)/spaltzeit.elf: $(SRC:%=$(OUT)/%.o) $(OUT)/start.o $(OUT)/romdisk.o
	kos-c++ -o $@ $^ -lm
	sh-elf-size $@
$(OUT)/tour.elf: $(OUT)/main-tour.o $(filter-out $(OUT)/main.o,$(SRC:%=$(OUT)/%.o)) $(OUT)/start.o $(OUT)/romdisk.o
	kos-c++ -o $@ $^ -lm
$(OUT)/offen.elf: $(OUT)/main-offen.o $(filter-out $(OUT)/main.o,$(SRC:%=$(OUT)/%.o)) $(OUT)/start.o $(OUT)/romdisk.o
	kos-c++ -o $@ $^ -lm
$(OUT)/pilot.elf: $(OUT)/main-pilot.o $(filter-out $(OUT)/main.o,$(SRC:%=$(OUT)/%.o)) $(OUT)/start.o $(OUT)/romdisk.o
	kos-c++ -o $@ $^ -lm

test: $(RD)/world.bin $(RD)/night.bin
	g++ -std=c++20 -O1 -g -Wall -Wextra -fsanitize=address,undefined tests/playthrough.cpp src/game.cpp src/night.cpp src/world.cpp -o $(OUT)/playthrough
	$(OUT)/playthrough $(RD)

clean:
	rm -rf $(OUT)
.PHONY: all tour offen pilot assets test clean
