# The emulator on a PC, see host.c:  make -C saturn/tests
Y := ../../engine/yabause
O := ../../build/saturn/host
CC := gcc
F := -std=gnu11 -O2 -g -w -DVERSION='"DC"' -DHAVE_C68K -DOPTIMIZED_DMA -DHAVE_STRCASECMP -I$(Y) -I../sys -I$(O)
CORE := bios cs0 cs1 cs2 scu smpc peripheral vdp1 vdp2 vidshared vidsoft memory sh2core sh2int sh2d error debug m68kcore m68kc68k titan/titan c68k/c68k c68k/c68kexec
OBJ := $(addprefix $(O)/,$(addsuffix .o,$(notdir $(CORE)) saturn scsp disc pack host))
vpath %.c $(Y) $(Y)/titan $(Y)/c68k ../sys .
$(O)/host: $(OBJ)
	$(CC) -o $@ $(OBJ) -lm -lpthread
$(O)/c68k_ini.inc: $(Y)/c68k/gen68k.c $(Y)/c68k/gen68k.inc
	mkdir -p $(O)
	$(CC) -w -DC68K_GEN -DC68K_FIXED -I$(Y) -o $(O)/gen68k $(Y)/c68k/gen68k.c $(Y)/c68k/c68k.c $(Y)/c68k/c68kexec.c
	cd $(O) && ./gen68k >/dev/null
$(O)/%.o: %.c Makefile $(O)/c68k_ini.inc $(wildcard ../sys/*.h $(Y)/*.h $(Y)/c68k/*.inc)
	$(CC) $(F) -c $< -o $@
