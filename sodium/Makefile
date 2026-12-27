# Sodium Nights for the Dreamcast
#   source $KOS_BASE/environ.sh && make            -> ../build/sodium/sodium.cdi and gdi/, with our own city and car
#   make GAMES="folder or files"                   -> with the cities, cars and sounds of a game or demo you have as well
#   make test                                      -> importer and simulation on this PC, needs no KallistiOS
B    := ../build/sodium$(if $(TOUR),-tour$(filter-out 1,$(TOUR)))
OBJ  := $(addprefix $(B)/,game.o lang.o render.o main.o)
CF   := -O3 -ffast-math -fno-finite-math-only -std=gnu11 -Wall -Wextra -Wno-missing-field-initializers -Wno-misleading-indentation -MMD -MP $(if $(TOUR),-DSN_TOUR=$(TOUR))

all: $(B)/sodium.cdi

$(B)/%.o: src/%.c Makefile
	@mkdir -p $(B)
	kos-cc $(CF) -c $< -o $@

$(B)/sodium.elf: $(OBJ)
	kos-cc -o $@ $^ -lm
	@sh-elf-size $@

$(B)/data/CATALOG.BIN: $(wildcard tools/sdata/*.py) $(if $(GAMES),FORCE)
	python3 -I tools/sdata/make.py $(B)/data $(GAMES)
FORCE:

$(B)/sodium.cdi: $(B)/sodium.elf tools/make_disc.py $(B)/data/CATALOG.BIN
	sh-elf-objcopy -O binary -R .stack $< $(B)/1ST_READ.BIN
	python3 tools/make_disc.py $(B)/1ST_READ.BIN $(B)/data $(B)

test: $(B)/data/CATALOG.BIN
	cc -std=gnu11 -O2 -g -Wall -Wextra -Wno-missing-field-initializers -Wno-misleading-indentation -fsanitize=undefined,address -fno-sanitize-recover src/game.c src/lang.c tests/sim_test.c -lm -o $(B)/sim_test
	$(B)/sim_test $(wildcard $(B)/data/CAR*.BIN) $(wildcard $(B)/data/TRACK*.BIN)

clean:
	rm -rf $(B)

.PHONY: all test clean creator FORCE
-include $(OBJ:.o=.d)

# what the image creator ships: the program and our own city, cars and song
CREATOR := ../tools/gdicreator/resources/sodium
creator: all
	@mkdir -p $(CREATOR)
	cp $(B)/1ST_READ.BIN $(wildcard $(B)/data/*.BIN) $(CREATOR)/
	$(KOS_BASE)/utils/makeip/makeip -f -g "SODIUM NIGHTS" -c "PASCAL PAPARA" $(CREATOR)/IP.BIN
	chmod 644 $(CREATOR)/*
