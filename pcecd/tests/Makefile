# The emulator on a PC, see host.c:  make -C pcecd/tests
O := ../../build/pcecd/host
F := -std=gnu11 -O2 -g -Wall -Wextra -Wno-unused-parameter -Wno-misleading-indentation -I../sys $(DEF)
OBJ := $(addprefix $(O)/,$(addsuffix .o,cpu pce video psg cdu bios psgbios font host))
vpath %.c ../sys .
vpath %.S ../sys
$(O)/host: $(OBJ)
	$(CC) $(F) -o $@ $(OBJ) -lm
$(O)/%.o: %.c Makefile $(wildcard ../sys/*.h)
	@mkdir -p $(O)
	$(CC) $(F) -c $< -o $@
$(O)/%.o: %.S $(wildcard ../sys/*.jis)
	@mkdir -p $(O)
	$(CC) -I../sys -c $< -o $@
