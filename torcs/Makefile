# TORCS for the Dreamcast
#   source $KOS_BASE/environ.sh && make -C torcs      ../build/torcs/dc/torcs.elf
#   make -C torcs host                                the simulation on this PC, for tests
comma := ,
RT  := ../engine/torcs
OUT := ../build/torcs
TGF     := $(addprefix libs/tgf/,directory hash module os params profiler tgf trace)
XML     := $(addprefix libs/txml/,xmlparse xmlrole xmltok)
TOOLS   := libs/robottools/rttelem libs/robottools/rttrack
ENGINE  := libs/raceengineclient/raceengine libs/raceengineclient/raceinit
TRACK   := $(addprefix modules/track/,track track3 track4 trackitf trackutil)
SIMU    := $(patsubst $(RT)/%.cpp,%,$(wildcard $(RT)/modules/simu/simuv2/*.cpp $(RT)/modules/simu/simuv2/SOLID-2.0/src/*.cpp))
LEARN   := $(patsubst $(RT)/%.cpp,%,$(wildcard $(RT)/libs/learning/*.cpp))
ROBOTS  := bt berniw inferno olethros
SYS     := tc_race tc_human tc_os tc_auto

INC   := -Icompat -Isys -I$(RT)/interfaces -I$(RT)/libs/tgf -I$(RT)/libs/txml -I$(RT)/libs/robottools -I$(RT)/libs/portability \
         -I$(RT)/libs/raceengineclient -I$(RT)/libs -I$(RT)/modules/simu/simuv2/SOLID-2.0/include -I$(RT)/modules/simu/simuv2/SOLID-2.0/src
PASSES ?= -DTC_PASSES=40 -DTC_OPTIMISE=180
DEFS  := $(PASSES) -DDC_PORT=1 -DHAVE_STRNDUP=1 -DDLLEXT='"so"' -DUSE_POLYTOPES=1 $(EXTRA)
FLAGS  = $(DEFS) $(INC) -w -MMD -MP -fno-strict-aliasing -fsigned-char -fcommon
CXXF  := -std=gnu++14 -fno-exceptions -fno-rtti

.PHONY: all dc host clean data disc creator
.SECONDARY:
all: dc

# $(1): platform. The robots have the same names inside, so only their entries stay visible.
define platform
$(1)_OBJ := $$(addprefix $(OUT)/$(1)/,$$(addsuffix .o,$$(TGF) $$(XML) $$(TOOLS) $$(ENGINE) $$(TRACK) $$(SIMU) $$(LEARN) $$(SYS:%=sys/%) $$($(1)_SYS:%=sys/%) $$(ROBOTS:%=robot/%)))
$(OUT)/$(1)/%.o: $(RT)/%.cpp
	@mkdir -p $$(dir $$@)
	@echo "$(1) $$*"; $$($(1)_CXX) -c $$($(1)_OPT) $$(FLAGS) $$(CXXF) $$< -o $$@
$(OUT)/$(1)/%.o: $(RT)/%.c
	@mkdir -p $$(dir $$@)
	@echo "$(1) $$*"; $$($(1)_CC) -c $$($(1)_OPT) $$(FLAGS) -std=gnu11 $$< -o $$@
$(OUT)/$(1)/sys/%.o: sys/%.cpp
	@mkdir -p $$(dir $$@)
	@echo "$(1) $$*"; $$($(1)_CXX) -c $$($(1)_OPT) $$(FLAGS) -Wall $$(CXXF) $$< -o $$@
$(OUT)/$(1)/sys/%.o: sys/%.c
	@mkdir -p $$(dir $$@)
	@echo "$(1) $$*"; $$($(1)_CC) -c $$($(1)_OPT) $$(FLAGS) -Wall -std=gnu11 $$< -o $$@
$$(foreach r,$$(ROBOTS),$$(eval $$(call robot,$(1),$$(r))))
-include $$(shell find $(OUT)/$(1) -name '*.d' 2>/dev/null)
endef
define robot
$(OUT)/$(1)/robot/$(2).o: $(patsubst $(RT)/%.cpp,$(OUT)/$(1)/%.o,$(wildcard $(RT)/drivers/$(2)/*.cpp))
	@mkdir -p $$(dir $$@)
	$$($(1)_LD) -r --force-group-allocation -o $$@ $$^
	$$($(1)_OBJCOPY) --keep-global-symbol=$$($(1)_US)$(2) $$@
endef

host_CC  := gcc
host_CXX := g++
host_LD  := ld
host_OBJCOPY := objcopy
host_US  :=
host_OPT ?= -O2 -g
host_SYS := pc_main
dc_CC    := kos-cc
dc_CXX   := kos-c++
dc_LD    := sh-elf-ld -EL -m shlelf
dc_OBJCOPY := sh-elf-objcopy
dc_US    := _
dc_OPT   ?= -O2 -fno-math-errno -fno-trapping-math -funsafe-math-optimizations -fsingle-precision-constant -ffunction-sections -fdata-sections
# GCC 15 stops with an internal error at some sines when it may use fsca; inferno multiplies vectors of double by constants
$(addprefix $(OUT)/dc/,$(addsuffix .o,libs/robottools/rttrack modules/simu/simuv2/simu modules/simu/simuv2/wheel)): dc_OPT += -fno-unsafe-math-optimizations
# a*a - b*b as one fmac can end just below zero, and its root is not a number: the drivers would stop
$(OUT)/dc/drivers/% $(OUT)/dc/libs/% $(OUT)/dc/modules/%: dc_OPT += -ffp-contract=off
dc_SYS   := dc_main dc_render dc_sound dc_files
# ALIGN=1 OUT=../build/torcsalign: reports addresses that do not fit their type, which stop a real console but not the emulator
ifdef ALIGN
dc_SYS   += tc_align
DEFS     += -DTC_ALIGN -fsanitize=alignment
ALIGN_WRAP := $(addprefix -Wl$(comma)--wrap=,mat_load mat_store mat_apply pvr_prim pvr_txr_load sq_cpy spu_memload_sq cdrom_stream_request cdrom_read_sectors_ex)
endif
$(eval $(call platform,host))
$(eval $(call platform,dc))

# their numbers are double in the original
$(foreach p,host dc,$(foreach r,berniw inferno,$(eval $(OUT)/$(p)/drivers/$(r)/%.o: DEFS += -include sys/tc_real.h)))

host: $(OUT)/host/torcs
$(OUT)/host/torcs: $(host_OBJ)
	g++ -o $@ $^ -lm

dc: $(OUT)/dc/torcs.elf
$(OUT)/dc/torcs.elf: $(dc_OBJ)
	kos-c++ -Wl,--gc-sections $(ALIGN_WRAP) -Wl,-Map=$@.map -o $@ $^ -lm
	@sh-elf-size $@

# goes through everything by itself, see sys/dc_tour.h: make tour1 .. tour4
tour%: $(OUT)/dc/torcs-tour%.elf ;
$(OUT)/dc/torcs-tour%.elf: $(dc_OBJ) sys/dc_tour.h
	kos-c++ -c $(dc_OPT) $(FLAGS) $(CXXF) -DTC_TOUR=$* $(PROF:1=-DTC_PROF) sys/dc_main.cpp -o $(OUT)/dc/tour$*.o
	kos-c++ -Wl,--gc-sections $(ALIGN_WRAP) -o $@ $(OUT)/dc/tour$*.o $(filter-out %/dc_main.o,$(dc_OBJ)) -lm

# TORCS := folder of torcs-1.3.7 with its data; takes ten minutes. BASE=--base only the tables, texts, letters and sounds
DATA := $(OUT)/data
data: host
	python3 tools/make_data.py $(TORCS) $(DATA) $(BASE)
disc: dc
	sh-elf-objcopy -O binary -R .stack $(OUT)/dc/torcs.elf $(OUT)/1ST_READ.BIN
	python3 tools/make_disc.py $(OUT)/1ST_READ.BIN $(CREATOR) $(OUT)/disc

# what the image creator ships. The data stay as they are when DATA is empty.
CREATOR := ../tools/gdicreator/resources/torcs
creator: dc
	@mkdir -p $(CREATOR)
	sh-elf-objcopy -O binary -R .stack $(OUT)/dc/torcs.elf $(CREATOR)/1ST_READ.BIN
	if ls $(DATA)/*.BIN >/dev/null 2>&1; then cp $(DATA)/*.BIN $(CREATOR)/; fi
	cp CREDITS.md $(CREATOR)/CREDITS.TXT
	$(KOS_BASE)/utils/makeip/makeip -f -g "TORCS" -c "PASCAL PAPARA" $(CREATOR)/IP.BIN
	chmod 644 $(CREATOR)/*

clean:
	rm -rf $(OUT)
