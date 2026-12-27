# Atoll Nord for the Dreamcast
#   source $KOS_BASE/environ.sh && make     -> ../build/atoll/atoll.cdi and gdi/, with our own island
#   make GAME="folder"                      -> with the land of an installed PC game with levels of CryEngine 2 as well
#   make test                               -> rules, islands and importer on this PC, needs no KallistiOS
B   := ../build/atoll$(if $(TOUR),-tour$(TOUR))
OBJ := $(addprefix $(B)/,game.o render.o main.o)
CF  := -O3 -ffast-math -fno-finite-math-only -std=gnu11 -Wall -Wextra -Wno-missing-field-initializers -Wno-misleading-indentation -Wno-parentheses -MMD -MP $(if $(TOUR),-DTOUR=$(TOUR))

all: $(B)/atoll.elf
	sh-elf-objcopy -O binary -R .stack $< $(B)/1ST_READ.BIN
	python3 tools/make.py $(B) $(B)/1ST_READ.BIN $(if $(GAME),"$(GAME)") $(if $(ONLY),--only "$(ONLY)")
# GCC 15.2 for the SH-4 fails with an internal error in reload on render.c otherwise
$(B)/render.o: CF += -O2 -fno-tree-pre
$(B)/%.o: src/%.c Makefile
	@mkdir -p $(B)
	kos-cc $(CF) -c $< -o $@
$(B)/atoll.elf: $(OBJ)
	kos-cc -o $@ $^ -lm
	@sh-elf-size $@
test:
	@mkdir -p $(B)-test
	python3 -m pytest -q tests
	python3 tools/make.py $(B)-test $(if $(GAME),"$(GAME)")
	cc -std=gnu11 -O2 -g -Wall -Wextra -fsanitize=undefined,address -fno-sanitize-recover src/game.c tests/sim.c -lm -o $(B)-test/sim
	$(B)-test/sim $(B)-test/data/ISLAND*.BIN
clean:
	rm -rf $(B) $(B)-test
.PHONY: all test clean
-include $(OBJ:.o=.d)
