# Kupferkueste for the Dreamcast
#   source $KOS_BASE/environ.sh && make        -> ../build/kk/kupferkueste.cdi and .gdi
#   make test                                  -> the simulation on this PC, needs no KallistiOS
B    := ../build/kk
OBJ  := $(addprefix $(B)/,game.o city.o render.o main.o)
CF   := -O3 -ffast-math -fno-finite-math-only -std=gnu11 -Wall -Wextra -MMD -MP -I$(B)/data

all: $(B)/kupferkueste.cdi

$(B)/data/assets.h: tools/make_assets.py src/lang.h
	python3 $< $(B)/data

$(B)/%.o: src/%.c $(B)/data/assets.h Makefile
	kos-cc $(CF) -c $< -o $@

$(B)/kupferkueste.elf: $(OBJ)
	kos-cc -o $@ $^ -lm
	@sh-elf-size $@

$(B)/kupferkueste.cdi: $(B)/kupferkueste.elf tools/make_disc.py
	sh-elf-objcopy -O binary -R .stack $< $(B)/1ST_READ.BIN
	python3 tools/make_disc.py $(B)/1ST_READ.BIN $(B)/data $(B)

test:
	@mkdir -p $(B)
	cc -std=gnu11 -O2 -g -Wall -Wextra -fsanitize=undefined,address src/game.c src/city.c tests/sim_test.c -lm -o $(B)/sim_test
	$(B)/sim_test

clean:
	rm -rf $(B)

.PHONY: all test clean
-include $(OBJ:.o=.d)
