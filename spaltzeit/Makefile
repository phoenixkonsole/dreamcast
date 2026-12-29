# SPALTZEIT für Dreamcast.
#   make assets   Insel, Texturen, Modelle, Töne (Python mit numpy und Pillow)
#   make          build/spaltzeit/spaltzeit.elf (KallistiOS-Umgebung nötig)
#   make tour     dasselbe mit festen Ansichten für Bilder und Messungen
#   make offen    Rundreise ohne Verdeckung, zum Bildvergleich
#   make pilot    das Spiel mit Testspieler, für den Lauf in Flycast; mit KAP=2 bis 9 ab dort
# Das Spiel liest seine Pakete von der Disc (scripts/make-disc.sh). Rundreise und
# offen tragen sie bei sich, mit KAP=2 bis 9 die von dort.
#   make test     spielt das Kapitel auf dem PC durch
OUT  := ../build/spaltzeit
RD   := $(OUT)/romdisk
PK   := $(OUT)/pakete
KAP  := 1
SRC  := main game night valley ice city war shore impact neon ring world render creature assets music text save
HDR  := $(wildcard src/*.h) src/town.inc src/field.inc src/strand.inc src/impact.inc src/neon.inc src/ring.inc
# make ALIGN=1 OUT=../build/spaltalign pilot: findet Zugriffe, die nur die echte Konsole
# ablehnt, siehe src/align.cpp. Pakete vorher aus $(OUT) dorthin kopieren.
ifdef ALIGN
SRC  += align
endif
OBJ  := $(SRC:%=$(OUT)/%.o)
REST := $(filter-out $(OUT)/main.o,$(OBJ))
FLAGS := -std=gnu++20 -O2 -ffast-math $(if $(KOS_BASE),-mfsrra -mfsca) -Wall -Wextra -Wno-missing-field-initializers
ifdef ALIGN
FLAGS += -DSPALT_ALIGN -fsanitize=alignment -O1 -mno-fsca      # sonst bricht GCC 15.2 ab
LINK := $(foreach f,mat_load mat_store mat_apply pvr_prim pvr_txr_load sq_cpy spu_memload_sq cdrom_stream_request cdrom_read_sectors_ex snd_sfx_load_buf,-Wl,--wrap=$(f))
endif

all: $(OUT)/spaltzeit.elf
tour: $(OUT)/tour$(KAP).elf
offen: $(OUT)/offen$(KAP).elf
pilot: $(OUT)/pilot$(KAP).elf
assets: $(PK)/gemein.pak

$(RD)/world.bin: tools/make_assets.py $(wildcard art/* art/sfx/*)
	rm -rf $(RD)
	python3 tools/make_assets.py $(RD)

$(RD)/night.bin: tools/make_night.py src/night.h $(RD)/world.bin
	python3 tools/make_night.py $(RD)

$(RD)/valley.bin: tools/make_valley.py tools/make_pyramid.py src/valley.h $(RD)/world.bin
	python3 tools/make_pyramid.py $(RD) & python3 tools/make_valley.py $(RD) && wait $$!

$(RD)/ice.bin: tools/make_ice.py src/ice.h $(RD)/world.bin
	python3 tools/make_ice.py $(RD)

$(RD)/city.bin: tools/make_city.py src/city.h $(RD)/world.bin
	python3 tools/make_city.py $(RD)

$(RD)/war.bin: tools/make_war.py src/war.h art/crowd5.png $(RD)/world.bin
	python3 tools/make_war.py $(RD)

$(RD)/shore.bin: tools/make_shore.py tools/make_war.py src/shore.h $(wildcard art/crowd6.png) $(RD)/world.bin
	python3 tools/make_shore.py $(RD)

$(RD)/impact.bin: tools/make_impact.py tools/make_war.py src/impact.h $(wildcard art/crowd7.png) $(RD)/world.bin
	python3 tools/make_impact.py $(RD)

$(RD)/neon.bin: tools/make_neon.py tools/make_city.py src/neon.h art/neon.png art/noren.png $(wildcard art/crowd8.png) $(RD)/world.bin
	python3 tools/make_neon.py $(RD)

$(RD)/ring.bin: tools/make_ring.py tools/make_neon.py tools/make_city.py src/ring.h $(wildcard art/crowd9*.png) $(RD)/world.bin $(RD)/impact.bin
	python3 tools/make_ring.py $(RD)

$(PK)/gemein.pak: tools/make_packs.py $(RD)/world.bin $(RD)/night.bin $(RD)/valley.bin $(RD)/ice.bin $(RD)/city.bin $(RD)/war.bin $(RD)/shore.bin $(RD)/impact.bin $(RD)/neon.bin $(RD)/ring.bin
	python3 tools/make_packs.py $(RD) $(PK)

# Rundreisen haben alles im Programm; damit der Speicher reicht, ohne Musik
$(OUT)/romdisk%.o: $(PK)/gemein.pak
	rm -rf $(OUT)/rd$* $(OUT)/still$*
	mkdir -p $(OUT)/rd$*
	STUMM=1 python3 tools/make_packs.py $(RD) $(OUT)/still$* > /dev/null
	mv $(OUT)/still$*/gemein.pak $(OUT)/still$*/kapitel$*.pak $(OUT)/rd$*
	rm -rf $(OUT)/still$*
	$(KOS_GENROMFS) -a 32 -f $(OUT)/romdisk$*.img -d $(OUT)/rd$*
	$(KOS_BASE)/utils/bin2o/bin2o $(OUT)/romdisk$*.img romdisk $@
	rm -rf $(OUT)/romdisk$*.img $(OUT)/rd$*

$(OUT)/%.o: src/%.cpp $(HDR)
	kos-c++ $(FLAGS) -c $< -o $@
# GCC 15.2 bricht an dieser Datei mit -mfsca intern ab
$(OUT)/creature.o: FLAGS += -mno-fsca
# der Testspieler ebenso
$(OUT)/main-tour%.o $(OUT)/main-offen%.o $(OUT)/main-pilot%.o: FLAGS += -mno-fsca
$(OUT)/start.o: src/start.c
	kos-cc -c $< -o $@
$(OUT)/start-rd.o: src/start.c
	kos-cc -DROMDISK -c $< -o $@
# -O1: GCC 15.2 bricht hier mit -O2 intern ab. Betrifft nur die Rundreise.
$(OUT)/main-tour%.o: src/main.cpp $(HDR)
	kos-c++ $(FLAGS) -O1 -DTOUR=$* $(if $(VIEW),-DVIEW='"$(VIEW)"') -c $< -o $@

# Rundreise ohne Verdeckung: die Bilder müssen denen von „tour“ gleichen
$(OUT)/main-offen%.o: src/main.cpp $(HDR)
	kos-c++ $(FLAGS) -O1 -DTOUR=$* $(if $(VIEW),-DVIEW='"$(VIEW)"') -DOFFEN -c $< -o $@

$(OUT)/main-pilot%.o: src/main.cpp $(HDR) tests/pilot.h
	kos-c++ $(FLAGS) -DPILOT=$* $(EXTRA) -c $< -o $@

$(OUT)/spaltzeit.elf: $(OBJ) $(OUT)/start.o | $(PK)/gemein.pak
	kos-c++ $(LINK) -o $@ $^ -lm
	sh-elf-size $@
$(OUT)/pilot%.elf: $(OUT)/main-pilot%.o $(REST) $(OUT)/start.o
	kos-c++ $(LINK) -o $@ $^ -lm
$(OUT)/tour%.elf: $(OUT)/main-tour%.o $(REST) $(OUT)/start-rd.o $(OUT)/romdisk%.o
	kos-c++ $(LINK) -o $@ $^ -lm
$(OUT)/offen%.elf: $(OUT)/main-offen%.o $(REST) $(OUT)/start-rd.o $(OUT)/romdisk%.o
	kos-c++ $(LINK) -o $@ $^ -lm
.PRECIOUS: $(OUT)/main-pilot%.o $(OUT)/romdisk%.o $(OUT)/main-tour%.o $(OUT)/main-offen%.o

# Alle Kapitel zugleich, die Ausgabe von 2 bis 9 folgt am Ende
test: texts $(RD)/world.bin $(RD)/night.bin $(RD)/valley.bin $(RD)/ice.bin $(RD)/city.bin $(RD)/war.bin $(RD)/shore.bin $(RD)/impact.bin $(RD)/neon.bin $(RD)/ring.bin
	g++ -std=c++20 -O1 -g -Wall -Wextra -fsanitize=address,undefined tests/playthrough.cpp src/game.cpp src/night.cpp src/valley.cpp src/ice.cpp src/city.cpp src/war.cpp src/shore.cpp src/impact.cpp src/neon.cpp src/ring.cpp src/world.cpp src/text.cpp -o $(OUT)/playthrough
	rm -f $(OUT)/misslungen; \
	for k in "2 0" "3 0" "4 0" "s1 0" "s2 0" "s3 0" "s4 0" "s5 0" "s6 0" "s7 0" "s8 0" "s9 0" "5 1" "5 2" "5 3" "6 1" "6 2" "6 3" "7 1" "7 2" "7 3" "8 1" "8 2" "8 3" "9 1" "9 2" "9 3"; do echo "$$k"; done | xargs -P 3 -I{} sh -c 'set -- {}; $(OUT)/playthrough $(RD) $$1 $$2 > $(OUT)/kapitel$$1-$$2.txt 2>&1 || touch $(OUT)/misslungen' & \
	$(OUT)/playthrough $(RD); ok=$$?; wait; cat $(OUT)/kapitel[2-9]-[0-3].txt $(OUT)/kapitels[1-9]-0.txt; ! rm $(OUT)/misslungen 2>/dev/null && exit $$ok

# Ist jeder Text übersetzt, und passt er auf den Bildschirm?
texts: $(RD)/world.bin
	python3 tests/texts.py $(RD)/font.tab
.PHONY: texts

clean:
	rm -rf $(OUT)
.PHONY: all tour offen pilot assets test clean

# für den Creator, samt der Namensliste der Vorlagen
CREATOR := ../tools/gdicreator/resources/spaltzeit
.PHONY: creator
creator: all
	@mkdir -p $(CREATOR)
	sh-elf-objcopy -O binary -R .stack $(OUT)/spaltzeit.elf $(CREATOR)/1ST_READ.BIN
	cp $(PK)/*.pak $(CREATOR)/
	cp CREDITS.md $(CREATOR)/CREDITS.TXT
	$(KOS_BASE)/utils/makeip/makeip -f -g "SPALTZEIT" -c "PASCAL PAPARA" $(CREATOR)/IP.BIN
	chmod 644 $(CREATOR)/*
