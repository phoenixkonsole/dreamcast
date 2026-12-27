# TORCS for the Dreamcast
#   source $KOS_BASE/environ.sh && make TORCS=/path/to/torcs-1.3.7      -> ../build/torcs/torcs.cdi and gdi/
#   make test TORCS=/path/to/torcs-1.3.7                                -> converter and races on this PC, needs no KallistiOS
B     := ../build/torcs
TORCS ?= $(B)/torcs-1.3.7
ENG   := $(wildcard engine/tgf/*.cpp engine/robottools/*.cpp engine/track/*.cpp engine/simuv2/*.cpp engine/bt/*.cpp) \
         engine/txml/hashtable.c engine/txml/xmlparse.c engine/txml/xmlrole.c engine/txml/xmltok.c
CORE  := $(ENG) sys/files.cpp sys/race.cpp sys/human.cpp
INC   := -Isys/compat -Isys -Iengine/interfaces -Iengine/tgf -Iengine/txml -Iengine -Iengine/robottools
WARN  := -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Wno-stringop-truncation -Wno-format-truncation
FLAT  := -fsingle-precision-constant

all: $(B)/torcs.cdi

# ------------------------------------------------------------------ on this PC
HO := $(addprefix $(B)/host/,$(addsuffix .o,$(CORE) tests/race_test.cpp))
HF := -O2 -g $(INC) $(FLAT) $(WARN) -MMD -MP
$(B)/host/%.cpp.o: %.cpp Makefile
	@mkdir -p $(@D)
	$(CXX) $(HF) -fno-exceptions -c $< -o $@
$(B)/host/%.c.o: %.c Makefile
	@mkdir -p $(@D)
	$(CC) $(HF) -w -c $< -o $@
$(B)/race_test: $(HO)
	$(CXX) -o $@ $^ -lm
-include $(HO:.o=.d)
