# Dullsville Drift for the Dreamcast
#   source $KOS_BASE/environ.sh && make        -> ../build/dullsville/dullsville.cdi and .gdi
#   make test                                  -> the simulation on this PC, needs no KallistiOS
B    := ../build/dullsville$(if $(TOUR),-tour)$(if $(LAPS),-laps)$(if $(ALIGN),-align)
OBJ  := $(addprefix $(B)/,game.o city.o intro.o render.o main.o $(if $(ALIGN),align.o))
CF   := -O3 -ffast-math -fno-finite-math-only -std=gnu11 -Wall -Wextra -MMD -MP -I$(B)/data $(if $(TOUR),-DDD_TOUR) $(if $(LAPS),-DDD_LAPS)
# make ALIGN=1: finds what only the real console refuses, see src/align.cpp
ifdef ALIGN
CF   += -DDD_ALIGN -fsanitize=alignment
WRAP := $(foreach f,mat_load mat_store mat_apply pvr_prim pvr_txr_load sq_cpy spu_memload_sq cdrom_stream_request cdrom_read_sectors_ex,-Wl,--wrap=$(f))
endif

all: $(B)/dullsville.cdi

$(B)/data/assets.h: tools/make_assets.py src/lang.h $(wildcard photo/toasty.png)
	python3 $< $(B)/data

$(B)/%.o: src/%.c $(B)/data/assets.h Makefile
	kos-cc $(CF) -c $< -o $@

$(B)/align.o: src/align.cpp Makefile
	@mkdir -p $(B)
	kos-c++ -O2 -DDD_ALIGN -fsanitize=alignment -c $< -o $@

$(B)/dullsville.elf: $(OBJ)
	$(if $(ALIGN),kos-c++,kos-cc) $(WRAP) -o $@ $^ -lm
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
