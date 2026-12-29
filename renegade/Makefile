# The Renegade program for the Dreamcast, and its rules for the PC.
#
#   source $KOS_BASE/environ.sh && make -C renegade      build/renegade/renegade.elf
#   make -C renegade test DATA=../out/renegade           plays a match of bots on the PC
OUT := ../build/renegade
DATA ?= ../out/renegade
NAMES := ren_data ren_world ren_game ren_ride ren_bots ren_view ren_draw ren_sound ren_dc
OBJECTS := $(NAMES:%=$(OUT)/%.o)
FAST := -ffast-math
FLAGS = -std=gnu++17 -O2 $(FAST) -fno-exceptions -fno-rtti -Wall -Wextra -ffunction-sections -fdata-sections -MMD

# make ALIGN=1 OUT=../build/renegadealign: finds what only the real console refuses, see sys/ren_align.cpp
ifdef ALIGN
OBJECTS += $(OUT)/ren_align.o
FLAGS += -DREN_ALIGN -fsanitize=alignment
WRAP := $(foreach f,mat_load mat_store mat_apply pvr_prim pvr_txr_load sq_cpy spu_memload_sq cdrom_stream_request cdrom_read_sectors_ex,-Wl,--wrap=$(f))
endif

all: $(OUT)/renegade.elf
# GCC 15.2 for the SH4 stops with an internal error at pose() with -ffast-math.
$(OUT)/ren_data.o: FAST := -fno-math-errno
.PHONY: all test creator
# what the image creator ships
CREATOR := ../tools/gdicreator/resources/renegade
creator: all
	@mkdir -p $(CREATOR)
	sh-elf-objcopy -O binary -R .stack $(OUT)/renegade.elf $(CREATOR)/1ST_READ.BIN
	$(KOS_BASE)/utils/makeip/makeip -f -g "C&C RENEGADE" -c "PASCAL PAPARA" $(CREATOR)/IP.BIN
	chmod 644 $(CREATOR)/*
$(OUT)/%.o: sys/%.cpp
	@mkdir -p $(OUT)
	kos-c++ $(FLAGS) -c $< -o $@
$(OUT)/renegade.elf: $(OBJECTS)
	kos-c++ -Wl,--gc-sections $(WRAP) -o $@ $^ -lm
	@sh-elf-size $@
$(OUT)/renhost: tests/host.cpp $(wildcard sys/*.h) $(patsubst %,sys/%.cpp,ren_data ren_world ren_game ren_ride ren_bots)
	@mkdir -p $(OUT)
	g++ -std=gnu++17 -O2 -g -Wall -Wextra -o $@ $(filter %.cpp,$^)
test: $(OUT)/renhost
	$< $(DATA)
-include $(OBJECTS:.o=.d)
