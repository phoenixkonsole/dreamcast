# Redline Atlas for the Dreamcast
#   source $KOS_BASE/environ.sh && make            -> ../build/redline/redline.cdi and gdi/, with our own tracks and cars
#   make GAMES="folder folder"                     -> with the tracks and cars of games or demos you have as well
#   make test                                      -> converter and simulation on this PC, needs no KallistiOS
B    := ../build/redline$(if $(TOUR),-tour$(filter-out 1,$(TOUR)))
OBJ  := $(addprefix $(B)/,game.o world.o career.o radio.o lang.o film.o render.o main.o)
CF   := -O3 -ffast-math -fno-finite-math-only -std=gnu11 -Wall -Wextra -Wno-missing-field-initializers -MMD -MP $(if $(TOUR),-DRA_TOUR=$(TOUR))

all: $(B)/redline.cdi

$(B)/%.o: src/%.c Makefile
	@mkdir -p $(B)
	kos-cc $(CF) -c $< -o $@

$(B)/redline.elf: $(OBJ)
	kos-cc -o $@ $^ -lm
	@sh-elf-size $@

$(B)/data/CATALOG.BIN: $(wildcard tools/rdata/*.py) $(if $(GAMES),FORCE)
	rm -rf $(B)/data
	python3 -I tools/rdata/make.py $(B)/data $(GAMES)
FORCE:

$(B)/redline.cdi: $(B)/redline.elf tools/make_disc.py $(B)/data/CATALOG.BIN
	sh-elf-objcopy -O binary -R .stack $< $(B)/1ST_READ.BIN
	python3 tools/make_disc.py $(B)/1ST_READ.BIN $(B)/data $(B)

test: $(B)/data/CATALOG.BIN
	cc -std=gnu11 -O2 -g -Wall -Wextra -Wno-missing-field-initializers -fsanitize=undefined,address src/game.c src/world.c src/career.c src/radio.c src/lang.c tests/sim_test.c -lm -o $(B)/sim_test
	$(B)/sim_test $(wildcard $(B)/data/CAR*.BIN) $(wildcard $(B)/data/TRACK*.BIN)

clean:
	rm -rf $(B)

.PHONY: all test clean creator FORCE
-include $(OBJ:.o=.d)

# what the image creator ships
CREATOR := ../tools/gdicreator/resources/redline
creator: all
	@mkdir -p $(CREATOR)
	cp $(B)/1ST_READ.BIN $(addprefix $(B)/data/,UI.BIN MUSIC.BIN CHASE.BIN) $(CREATOR)/
	$(KOS_BASE)/utils/makeip/makeip -f -g "REDLINE ATLAS" -c "PASCAL PAPARA" $(CREATOR)/IP.BIN
	chmod 644 $(CREATOR)/*
