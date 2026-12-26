# Dullsville Drift for the Dreamcast
#   source $KOS_BASE/environ.sh && make        -> ../build/dullsville/dullsville.cdi and .gdi
#   make test                                  -> the simulation on this PC, needs no KallistiOS
B    := ../build/dullsville$(if $(TOUR),-tour)$(if $(LAPS),-laps)
OBJ  := $(addprefix $(B)/,game.o city.o intro.o render.o main.o)
CF   := -O3 -ffast-math -fno-finite-math-only -std=gnu11 -Wall -Wextra -MMD -MP -I$(B)/data $(if $(TOUR),-DDD_TOUR) $(if $(LAPS),-DDD_LAPS)

all: $(B)/dullsville.cdi

$(B)/data/assets.h: tools/make_assets.py src/lang.h $(wildcard photo/toasty.png)
	python3 $< $(B)/data

$(B)/%.o: src/%.c $(B)/data/assets.h Makefile
	kos-cc $(CF) -c $< -o $@

$(B)/dullsville.elf: $(OBJ)
	kos-cc -o $@ $^ -lm
	@sh-elf-size $@

MUSIC ?= music
# always looks, but only writes what has changed
$(B)/data/music.stamp: FORCE
	@python3 tools/make_music.py "$(MUSIC)" $(B)/data
FORCE:

$(B)/dullsville.cdi: $(B)/dullsville.elf tools/make_disc.py $(B)/data/music.stamp
	sh-elf-objcopy -O binary -R .stack $< $(B)/1ST_READ.BIN
	python3 tools/make_disc.py $(B)/1ST_READ.BIN $(B)/data $(B)

test:
	@mkdir -p $(B)
	cc -std=gnu11 -O2 -g -Wall -Wextra -fsanitize=undefined,address src/game.c src/city.c src/intro.c tests/sim_test.c -lm -o $(B)/sim_test
	$(B)/sim_test

clean:
	rm -rf $(B)

.PHONY: all test clean FORCE
-include $(OBJ:.o=.d)

# what the image creator ships
CREATOR := ../tools/gdicreator/resources/dullsville
.PHONY: creator
creator: all
	@mkdir -p $(CREATOR)
	cp $(B)/1ST_READ.BIN $(B)/data/TEX.BIN $(B)/data/SFX.BIN $(B)/data/MUS[0-9][0-9].BIN $(CREATOR)/
	$(KOS_BASE)/utils/makeip/makeip -f -g "DULLSVILLE DRIFT" -c "PASCAL PAPARA" $(CREATOR)/IP.BIN
	chmod 644 $(CREATOR)/*
