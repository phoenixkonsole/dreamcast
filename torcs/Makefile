# TORCS for the Dreamcast
#   source $KOS_BASE/environ.sh && make TORCS=/path/to/torcs-1.3.7      -> ../build/torcs/torcs.cdi and gdi/
#   make PROFILE=1 ...                                                 -> says where the time goes (tools/profile.py)
#   make test TORCS=/path/to/torcs-1.3.7                                -> converter and races on this PC, needs no KallistiOS
B     := ../build/torcs
TORCS ?= $(B)/torcs-1.3.7
ENG   := $(wildcard engine/tgf/*.cpp engine/robottools/*.cpp engine/track/*.cpp engine/simuv2/*.cpp engine/bt/*.cpp) \
         engine/txml/hashtable.c engine/txml/xmlparse.c engine/txml/xmlrole.c engine/txml/xmltok.c
CORE  := $(ENG) sys/files.cpp sys/race.cpp sys/human.cpp
INC   := -Isys/compat -Isys -Iengine/interfaces -Iengine/tgf -Iengine/txml -Iengine -Iengine/robottools
WARN  := -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Wno-stringop-truncation -Wno-format-truncation
FLAT  := -fsingle-precision-constant -fno-math-errno -fno-trapping-math -ffinite-math-only -fno-signed-zeros

all: $(B)/torcs.cdi

# ------------------------------------------------------------------ on this PC
HO := $(addprefix $(B)/host/,$(addsuffix .o,$(CORE) tests/race_test.cpp))
# the converter of the tracks (engine/track) keeps the exact ones
FAST  = $(if $(filter engine/simuv2/% engine/bt/% engine/robottools/% sys/%,$<),-include sys/fastmath.h)
HF := -O2 -g $(INC) $(FLAT) $(WARN) -MMD -MP
$(B)/host/%.cpp.o: %.cpp Makefile
	@mkdir -p $(@D)
	$(CXX) $(HF) $(FAST) -fno-exceptions -c $< -o $@
$(B)/host/%.c.o: %.c Makefile
	@mkdir -p $(@D)
	$(CC) $(HF) -w -c $< -o $@
$(B)/race_test: $(HO)
	$(CXX) -o $@ $^ -lm
-include $(HO:.o=.d)

# ------------------------------------------------------------ for the console
DO := $(addprefix $(B)/dc$(PROFILE)/,$(addsuffix .o,$(CORE) sys/draw.cpp sys/sound.cpp sys/main.cpp))
DF := -O2 $(if $(PROFILE),-DTC_PROFILE) $(INC) $(FLAT) $(WARN) -MMD -MP
$(B)/dc$(PROFILE)/%.cpp.o: %.cpp Makefile
	@mkdir -p $(@D)
	kos-c++ $(DF) $(FAST) -fno-exceptions -fno-rtti -c $< -o $@
$(B)/dc$(PROFILE)/%.c.o: %.c Makefile
	@mkdir -p $(@D)
	kos-cc $(DF) -w -c $< -o $@
$(B)/torcs$(PROFILE).elf: $(DO)
	kos-c++ -o $@ $^ -lm
	@sh-elf-size $@
$(B)/1ST_READ$(PROFILE).BIN: $(B)/torcs$(PROFILE).elf
	sh-elf-objcopy -O binary -R .stack $< $@
-include $(DO:.o=.d)
