# Looks at what tools/convert.py made; the disc holds data of the game and is only for yourself.
#   source $KOS_BASE/environ.sh && make DATA=/folder/of/convert.py    -> ../../build/sonicheroes/viewer.cdi and gdi/
#   TOUR=1: goes through everything by itself, for tests (see test.sh)
B  := ../../build/sonicheroes$(if $(TOUR),-tour)
CF := -O3 -ffast-math -fno-finite-math-only -std=gnu11 -Wall -Wextra -Wno-missing-field-initializers $(if $(TOUR),-DTOUR)

all: $(B)/1ST_READ.BIN
	@ls "$(DATA)"/*.SHM >/dev/null || { echo "DATA=folder with the files of convert.py is missing"; false; }
	DC_COMPACT_GDI=1 python3 ../../racekit/tools/make_disc.py $< "$(DATA)" $(B) viewer "MODEL VIEWER" "Model viewer"

$(B)/1ST_READ.BIN: viewer.c play.h arms.h boss.h screens.h menu.h film.h event.h values.h Makefile
	@mkdir -p $(B)
	kos-cc $(CF) -o $(B)/viewer.elf viewer.c -lm
	sh-elf-objcopy -O binary -R .stack $(B)/viewer.elf $@

# the program and what else the disc creator needs (tools/gdicreator)
CREATOR := ../../tools/gdicreator/resources/sonicheroes
creator: $(B)/1ST_READ.BIN
	@mkdir -p $(CREATOR)
	cp $< ../creator/NOTICE.TXT ../creator/HINWEIS.TXT $(CREATOR)/
	$(KOS_BASE)/utils/makeip/makeip -f -g "SONIC HEROES PC VIEWER" -c "PASCAL PAPARA" $(CREATOR)/IP.BIN
	chmod 644 $(CREATOR)/*

clean:
	rm -rf $(B)

.PHONY: all clean creator
