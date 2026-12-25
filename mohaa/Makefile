# From the files of the demo to a disc. The parts: game.mk (program), tools/ (data).
#
#   make -C mohaa data DEMO=~/mohaa-demo          reads the .pk3 files below DEMO, writes ../out/mohaa
#   make -C mohaa check                           plays 600 steps on the PC with this data
#   source $KOS_BASE/environ.sh && make -C mohaa disc
#
# "data" and "check" need a 32-bit g++ (g++-multilib), Python 3, numpy and Pillow.
MAP  := m3l3
DATA := ../out/mohaa
FULL := $(DATA)/full
PROGRAMS := ../build/mohaa
TOUR :=
.PHONY: data check disc program

data:
	@test -d "$(DEMO)" || { echo "DEMO=folder with the unpacked demo is missing"; exit 1; }
	$(MAKE) -f game.mk host bake
	@mkdir -p $(FULL)/main $(DATA)
	find "$(realpath $(DEMO))" -iname '*.pk3' -exec ln -sf {} $(abspath $(FULL)/main)/ \;
	$(PROGRAMS)/bake/mohbake $(FULL)/main +set fs_basepath $(abspath $(FULL))
	$(PROGRAMS)/host/mohgame 60 +set dedicated 1 +set fs_debug 1 +set fs_basepath $(abspath $(FULL)) +map $(MAP) > $(DATA)/order.log
	tools/convert.py $(FULL) $(MAP) $(DATA) $(DATA)/order.log
	tools/sounds.py $(FULL) $(MAP) $(DATA)
	tools/pack.py $(FULL) $(MAP) $(FULL)/main/anims.dat $(DATA) $(DATA)/order.log

check:
	$(MAKE) -f game.mk host
	$(PROGRAMS)/host/mohgame 600 +set dedicated 1 +set fs_basepath $(abspath $(DATA)) +map $(MAP) > $(DATA)/check.log
	@! grep -a 'Error:' $(DATA)/check.log && grep -a '^\[mem\|^\[moh' $(DATA)/check.log | tail -3

program:
	$(MAKE) -f game.mk dc

disc: program
	tools/disc.sh $(PROGRAMS)/dc/mohgame.elf $(DATA) $(PROGRAMS)/disc $(TOUR)
