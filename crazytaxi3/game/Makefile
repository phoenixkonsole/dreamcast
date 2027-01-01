# Test on the Dreamcast of what tools/convert.py made; the disc holds data of the demo and is only for yourself.
#   source $KOS_BASE/environ.sh && make DATA=/folder/of/convert.py       -> ../../build/crazytaxi3/ct3demo.cdi and gdi/
#   TOUR=1: goes through everything by itself, for tests
B  := ../../build/crazytaxi3$(if $(TOUR),-tour)
CF := -O3 -ffast-math -fno-finite-math-only -fsingle-precision-constant -std=gnu11 -Wall -Wextra -Wno-missing-field-initializers -MMD -MP $(if $(TOUR),-DTOUR=$(TOUR))
O  := $(addprefix $(B)/,main.o draw.o world.o car.o people.o traffic.o things.o sound.o)
D  := BANK11.CTM BANK21.CTM BANK80.CTM BANK00.CTM BANK60.CTM BANK51.CTM BANK07.CTM BANK72.CTM WORLD.CTC START.CTG LOGO.CTS TITLE.CTS MENU.CTS DRIVER.CTS LOAD.CTS HUD.CTS RESULT.CTS MOVES.CTV LANES.CTL FARES.CTF THINGS.CTO SOUNDS.CTA \
      $(notdir $(wildcard $(DATA)/MUSIC*.CTA))

all: $(B)/1ST_READ.BIN
	@test -f "$(DATA)/START.CTG" || { echo "DATA=folder with the files of convert.py is missing"; false; }
	@rm -rf $(B)/data && mkdir -p $(B)/data
	cp $(addprefix $(DATA)/,$(D)) $(B)/data/
	DC_COMPACT_GDI=1 python3 ../../racekit/tools/make_disc.py $< $(B)/data $(B) ct3demo "CONVERTER TEST" "Converter test"

$(B)/%.o: %.c Makefile
	@mkdir -p $(B)
	kos-cc $(CF) -c $< -o $@

$(B)/1ST_READ.BIN: $(O)
	kos-cc -o $(B)/ct3.elf $^ -lm
	sh-elf-objcopy -O binary -R .stack $(B)/ct3.elf $@

# the program and what else the disc creator needs (tools/gdicreator)
CREATOR := ../../tools/gdicreator/resources/crazytaxi3
creator: $(B)/1ST_READ.BIN
	@mkdir -p $(CREATOR)
	cp $< ../creator/NOTICE.TXT ../creator/HINWEIS.TXT $(CREATOR)/
	$(KOS_BASE)/utils/makeip/makeip -f -g "CRAZY TAXI 3 PC DEMO" -c "PASCAL PAPARA" $(CREATOR)/IP.BIN
	chmod 644 $(CREATOR)/*

clean:
	rm -rf $(B)

.PHONY: all clean creator
-include $(O:.o=.d)
$(B)/traffic.o $(B)/sound.o $(B)/things.o: CF += -mno-fsca                          # with it the compiler breaks down here
