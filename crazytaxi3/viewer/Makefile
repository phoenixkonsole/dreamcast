# Test on the Dreamcast of what tools/convert.py made; the disc holds data of the demo and is only for yourself.
#   source $KOS_BASE/environ.sh && make DATA=/folder/of/convert.py       -> ../../build/crazytaxi3/ct3view.cdi and gdi/
#   TOUR=8: drives by itself from eight places, for tests
B  := ../../build/crazytaxi3$(if $(TOUR),-tour)
CF := -O3 -ffast-math -fno-finite-math-only -std=gnu11 -Wall -Wextra -Wno-missing-field-initializers -MMD -MP $(if $(TOUR),-DTOUR=$(TOUR))

all: $(B)/1ST_READ.BIN
	@test -f "$(DATA)/WORLD.CTC" || { echo "DATA=folder with BANK11.CTM, BANK44.CTM and WORLD.CTC is missing"; false; }
	@mkdir -p $(B)/data
	cp $(DATA)/BANK11.CTM $(DATA)/BANK44.CTM $(DATA)/WORLD.CTC $(B)/data/
	DC_COMPACT_GDI=1 python3 ../../racekit/tools/make_disc.py $< $(B)/data $(B) ct3view "CONVERTER TEST" "Converter test"

$(B)/main.o: main.c Makefile
	@mkdir -p $(B)
	kos-cc $(CF) -c $< -o $@

$(B)/1ST_READ.BIN: $(B)/main.o
	kos-cc -o $(B)/ct3view.elf $^ -lm
	sh-elf-objcopy -O binary -R .stack $(B)/ct3view.elf $@

clean:
	rm -rf $(B)

.PHONY: all clean
-include $(B)/main.d
