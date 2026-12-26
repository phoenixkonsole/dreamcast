# From the files of the demo to a disc. The parts: game.mk (program), tools/ (data).
#
#   make -C mohaa data DEMO=~/mohaa-demo          reads the .pk3 files below DEMO, writes ../out/mohaa
#   make -C mohaa check                           plays 600 steps on the PC with this data
#   source $KOS_BASE/environ.sh && make -C mohaa disc
#
# "data" needs Python 3, numpy, Pillow and miniaudio, "names" and "check" a 32-bit g++ (g++-multilib).
MAP  := m3l3
DATA := ../out/mohaa
FULL := $(DATA)/full
PROGRAMS := ../build/mohaa
TOUR :=
.PHONY: data names check disc program creator spearhead

data:
	@test -d "$(DEMO)" || { echo "DEMO=folder with the unpacked demo is missing"; exit 1; }
	@mkdir -p $(FULL)/main $(DATA)
	find "$(realpath $(DEMO))" \( -iname '*.pk3' -o -iname '*.wav' -o -iname '*.mp3' \) -exec ln -sf {} $(abspath $(FULL)/main)/ \;
	PYTHONPATH=tools python3 -m mohdata.make $(FULL) $(DATA)

# the same with the files of Spearhead's demo; the lists of names of its maps come from "mohgame" as below, with MOH_ARMS=1
SPEARHEAD := ../out/spearhead
spearhead:
	@test -d "$(DEMO)" || { echo "DEMO=folder with the unpacked demo is missing"; exit 1; }
	@mkdir -p $(SPEARHEAD)/full/demota
	find "$(realpath $(DEMO))" \( -iname '*.pk3' -o -iname '*.wav' -o -iname '*.mp3' -o -iname '*.mus' \) -exec ln -sf {} $(abspath $(SPEARHEAD)/full/demota)/ \;
	PYTHONPATH=tools python3 -m mohdata.make $(SPEARHEAD)/full $(SPEARHEAD)

# which files, figures and weapons the map uses: needed again when the game logic or the map changes
names:
	$(MAKE) -f game.mk host
	ln -sf ../../main/anims.dat $(FULL)/main/anims.dat
	$(PROGRAMS)/host/mohgame 60 +set dedicated 1 +set fs_debug 1 +set fs_basepath $(abspath $(FULL)) +map $(MAP) > $(DATA)/order.log
	PYTHONPATH=tools python3 -m mohdata.names < $(DATA)/order.log > tools/mohdata/$(MAP).txt

check:
	$(MAKE) -f game.mk host
	$(PROGRAMS)/host/mohgame 600 +set dedicated 1 +set fs_basepath $(abspath $(DATA)) +map $(MAP) > $(DATA)/check.log
	@! grep -a 'Error:' $(DATA)/check.log && grep -a '^\[mem\|^\[moh' $(DATA)/check.log | tail -3

program:
	$(MAKE) -f game.mk dc

disc: program
	tools/disc.sh $(PROGRAMS)/dc/mohgame.elf $(DATA) $(PROGRAMS)/disc $(TOUR)

# what the image creator ships
CREATOR := ../tools/gdicreator/resources/mohaa
creator: program
	@mkdir -p $(CREATOR)
	sh-elf-objcopy -O binary -R .stack $(PROGRAMS)/dc/mohgame.elf $(CREATOR)/1ST_READ.BIN
	$(KOS_BASE)/utils/makeip/makeip -f -g "MEDAL OF HONOR AA" -c "PASCAL PAPARA" $(CREATOR)/IP.BIN
	@mkdir -p $(dir $(CREATOR))spearhead
	$(KOS_BASE)/utils/makeip/makeip -f -g "MOH SPEARHEAD" -c "PASCAL PAPARA" $(dir $(CREATOR))spearhead/IP.BIN
	chmod 644 $(CREATOR)/* $(dir $(CREATOR))spearhead/*
