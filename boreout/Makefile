# Boreout DC for the Dreamcast
#   source ~/kallistios/environ.sh && make         -> ../build/boreout/boreout.cdi and gdi/, with our own road and car
#   make GAME="/path/to/your disc.rvz"             -> with the tracks and cars of your own disc as well
#   make FLOW=1 or TOUR=4                         -> for tests in an emulator: goes through everything, or drives on road 4
#   make creator                                   -> puts the program into the image creator
#   make test                                      -> whole races on this computer, needs no KallistiOS
B    := ../build/boreout$(if $(TOUR),-tour)$(if $(FLOW),-flow)
PY   ?= python3
OBJ  := $(addprefix $(B)/,game.o render.o ui.o fx.o sound.o mission.o main.o)
CF   := -O3 -ffast-math -fno-finite-math-only -std=gnu11 -Wall -Wextra -Wno-missing-field-initializers -Wno-misleading-indentation -Wno-parentheses -MMD -MP $(if $(TOUR),-DBD_TOUR=$(TOUR)) $(if $(FLOW),-DBD_FLOW=$(FLOW)) $(SHOTS)
all: $(B)/boreout.cdi
$(B)/%.o: src/%.c Makefile
	@mkdir -p $(B)
	kos-cc $(CF) -c $< -o $@
# GCC 15.2 for the SH-4 fails inside race_tick with -O3 (gen_reg_rtx in reload)
$(B)/game.o: CF += -O2 -fno-inline-functions
$(B)/boreout.elf: $(OBJ)
	kos-cc -o $@ $^ -lm
	@sh-elf-size $@
# made again when the disc is another one or none: data of a disc must never stay behind in a build without it
$(B)/data/CATALOG.BIN: $(wildcard tools/bdata/*.py) $(B)/disc.txt $(if $(GAME),FORCE)
	rm -rf $(B)/data
	$(PY) -I tools/bdata/make.py $(B)/data $(if $(GAME),"$(GAME)")
$(B)/disc.txt: FORCE
	@mkdir -p $(B)
	@echo "$(GAME)" | cmp -s - $@ || echo "$(GAME)" > $@
FORCE:
$(B)/boreout.cdi: $(B)/boreout.elf tools/make_disc.py $(B)/data/CATALOG.BIN
	sh-elf-objcopy -O binary -R .stack $< $(B)/1ST_READ.BIN
	$(PY) tools/make_disc.py $(B)/1ST_READ.BIN $(B)/data $(B)
test: $(B)/data/CATALOG.BIN
	cc -std=gnu11 -O2 -g -Wall -Wextra -Wno-missing-field-initializers -fsanitize=undefined,address -fno-sanitize-recover src/game.c tests/sim_test.c -lm -o $(B)/sim_test
	ls $(B)/data/T*.BIN | xargs -P 6 -n 1 $(B)/sim_test
	cc -std=gnu11 -O2 -g -Wall -Wextra -Wno-missing-field-initializers -Wno-misleading-indentation -fsanitize=undefined,address -fno-sanitize-recover src/game.c src/mission.c tests/mission_test.c -lm -o $(B)/mission_test
	$(B)/mission_test
clean:
	rm -rf $(B)
# what the image creator ships: the program and our own road, car, sounds and music
CREATOR := ../tools/gdicreator/resources/boreout
creator:
	$(MAKE) all GAME= TOUR= FLOW=
	@mkdir -p $(CREATOR)
	cp ../build/boreout/1ST_READ.BIN $(CREATOR)/
	$(PY) -I tools/bdata/make.py $(CREATOR)       # made here, never copied: a build folder may hold data of a disc
	$(KOS_BASE)/utils/makeip/makeip -f -g "BOREOUT DC" -c "PASCAL PAPARA" $(CREATOR)/IP.BIN
	chmod 644 $(CREATOR)/*
.PHONY: all test clean creator FORCE
-include $(OBJ:.o=.d)
