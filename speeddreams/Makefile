# Speed Dreams for the Dreamcast
#   source $KOS_BASE/environ.sh && make DATA=folder    -> ../build/speeddreams/speeddreams.cdi and gdi/
#   make bench DATA=folder                             -> a disc that only measures the race, without a picture
#   make ALIGN=1 TOUR=2 DATA=folder                    -> reports numbers at addresses that do not fit, which only a real console minds; Flycast then
#                                                         needs Dreamcast.RamMod32MB=yes. The first line in the log is about sam_align.cpp itself, else it does not work
#   make -f Makefile.host                              -> the race on this PC, for tests
# DATA: what tools/make_data.py wrote. Picture, sound and menus are those of the TORCS port: $(TORCS)/sys
E     := ../engine/speeddreams
TORCS ?= ../torcs
B     := ../build/speeddreams$(if $(ALIGN),-align)$(if $(TOUR),-tour$(filter-out 1,$(TOUR)))
INC   := -Icompat -Isys -Icompat/race -I$(E)/interfaces -I$(E)/libs/tgf -I$(E)/libs/txml -I$(E)/libs/math -I$(E)/libs/portability -I$(E)/libs/robottools \
  -I$(E)/modules/simu/SOLID-2.0/include -I$(E)/modules/simu/SOLID-2.0/include/3D -I$(E)/modules/simu/simuv4 -I$(E)/modules/track -I$(TORCS)/sys
OPT   ?= -O2
CF    := $(OPT) -ffp-contract=off -fno-math-errno -fno-trapping-math -funsafe-math-optimizations -fno-strict-aliasing -fsigned-char -fcommon -ffunction-sections -fdata-sections \
  -DHAVE_CONFIG_H -DDC_PORT=1 -w -MMD -MP $(INC) $(if $(TOUR),-DTC_TOUR=$(TOUR)) $(if $(ALIGN),-DSAM_ALIGN -fsanitize=alignment) $(EXTRA)
CXXF  := $(CF) -std=gnu++17 -fno-rtti
SINGLE := $(wildcard $(E)/modules/simu/simuv4/*.cpp $(E)/modules/track/*.cpp $(E)/drivers/usr/*.cpp) $(filter-out %/rttimeanalysis.cpp,$(wildcard $(E)/libs/robottools/*.cpp))
PLAIN := $(wildcard $(E)/libs/tgf/*.cpp $(E)/libs/portability/*.cpp $(E)/libs/txml/*.cpp $(E)/modules/simu/SOLID-2.0/src/*.cpp $(E)/modules/simu/SOLID-2.0/src/*/*.cpp) $(E)/modules/racing/racecars.cpp
CSRC  := $(filter-out %/xmltok_ns.c %/xmltok_impl.c,$(wildcard $(E)/libs/txml/*.c))
CORE  := $(patsubst $(E)/%.cpp,$(B)/s/%.o,$(SINGLE)) $(patsubst $(E)/%.cpp,$(B)/p/%.o,$(PLAIN)) $(patsubst $(E)/%.c,$(B)/c/%.o,$(CSRC)) \
  $(addprefix $(B)/sys/,tgfrt.o race.o player.o bridge.o)
FRAME := $(addprefix $(B)/torcs/,dc_main.o dc_render.o dc_sound.o dc_files.o tc_auto.o)

comma := ,
ifdef ALIGN
FRAME += $(B)/sam_align.o
WRAP  := $(addprefix -Wl$(comma)--wrap=,mat_load mat_store mat_apply pvr_prim pvr_txr_load sq_cpy spu_memload_sq cdrom_stream_request cdrom_read_sectors_ex)
endif

all: $(B)/speeddreams.cdi
.SECONDARY:

$(B)/s/%.o: $(E)/%.cpp Makefile
	@mkdir -p $(@D); echo "$*"
	@kos-c++ $(CXXF) -fsingle-precision-constant -include compat/single.h -c -o $@ $<
$(B)/p/%.o: $(E)/%.cpp Makefile
	@mkdir -p $(@D); echo "$*"
	@kos-c++ $(CXXF) -include compat/config.h -c -o $@ $<
$(B)/c/%.o: $(E)/%.c Makefile
	@mkdir -p $(@D); echo "$*"
	@kos-cc $(CF) -c -o $@ $<
$(B)/sys/%.o: sys/%.cpp Makefile
	@mkdir -p $(@D); echo "$*"
	@kos-c++ $(CXXF) -Wall -include compat/config.h -c -o $@ $<
$(B)/torcs/%.o: $(TORCS)/sys/%.cpp Makefile
	@mkdir -p $(@D); echo "$*"
	@kos-c++ $(CXXF) -Wall -fsingle-precision-constant -include compat/kosfirst.h -c -o $@ $<
$(B)/torcs/dc_main.o: $(B)/torcs/dc_main.cpp $(B)/torcs/dc_tour.h Makefile
	@kos-c++ $(CXXF) -Wall -fsingle-precision-constant -include compat/kosfirst.h -c -o $@ $<
$(B)/torcs/dc_main.cpp $(B)/torcs/dc_tour.h: $(B)/torcs/%: $(TORCS)/sys/% tools/names.py
	@mkdir -p $(@D)
	python3 tools/names.py $< $@
$(B)/tests/%.o: tests/%.cpp Makefile
	@mkdir -p $(@D); echo "$*"
	@kos-c++ $(CXXF) -Wall -include compat/kosfirst.h -c -o $@ $<
$(B)/p/libs/tgf/params.o: CXXF += -include compat/fopen.h

$(B)/sam_align.o: ../sam/sys/sam_align.cpp Makefile
	@mkdir -p $(@D)
	kos-c++ $(CXXF) -c -o $@ $<
$(B)/speeddreams.elf: $(CORE) $(FRAME)
	kos-c++ $(WRAP) -Wl,--gc-sections -Wl,-Map=$@.map -o $@ $^ -lm
	@sh-elf-size $@
$(B)/bench.elf: $(CORE) $(B)/tests/dc_bench.o $(B)/torcs/dc_files.o
	kos-c++ -Wl,--gc-sections -Wl,-Map=$@.map -o $@ $^ -lm
	@sh-elf-size $@
$(B)/speeddreams.cdi: $(B)/speeddreams.elf tools/make_disc.py $(wildcard $(DATA)/*.BIN)
	sh-elf-objcopy -O binary -R .stack $< $(B)/1ST_READ.BIN
	python3 tools/make_disc.py $(B)/1ST_READ.BIN $(DATA) $(B)
bench: $(B)/bench.elf
	@mkdir -p $(B)/bench
	sh-elf-objcopy -O binary -R .stack $< $(B)/bench/1ST_READ.BIN
	python3 tools/make_disc.py $(B)/bench/1ST_READ.BIN $(DATA) $(B)/bench
clean:
	rm -rf $(B)
.PHONY: all bench clean
-include $(shell find $(B) -name '*.d' 2>/dev/null)
$(B)/s/libs/robottools/rttrack.o: CXXF += -fno-unsafe-math-optimizations   # the compiler (GCC 15.2) breaks off otherwise

# what the image creator ships
CREATOR := ../tools/gdicreator/resources/speeddreams
creator: $(B)/speeddreams.elf
	@mkdir -p $(CREATOR)
	sh-elf-objcopy -O binary -R .stack $< $(CREATOR)/1ST_READ.BIN
	cp LICENCE.TXT $(CREATOR)/
	$(KOS_BASE)/utils/makeip/makeip -f -g "SPEED DREAMS" -c "PASCAL PAPARA" $(CREATOR)/IP.BIN
	chmod 644 $(CREATOR)/*
.PHONY: creator
