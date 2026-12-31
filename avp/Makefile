# Aliens versus Predator (1999) for the Dreamcast, with the free demos:
#
#   source $KOS_BASE/environ.sh && make -C avp      build/avp/dc/marine.elf, alien.elf and predator.elf
#   make -C avp host                                build/avp/host/ (32-bit Linux without a window, needs gcc-multilib)
#   make -C avp creator                             what the Disc Creator needs
E_  := ../engine/avp
OUT ?= ../build/avp
SKIP := engine/render/render_workers.c engine/core/files.c frontend/main.c media/audio/cdplayer.c
SRC := $(filter-out $(SKIP),$(patsubst $(E_)/src/%,%,$(shell find $(E_)/src -name '*.c' -o -name '*.cpp')))
SYS := a_main a_files a_sound a_movie a_tex a_texts a_steps a_film
INC := -I sys -I compat $(addprefix -I$(E_)/src/,$(sort $(patsubst $(E_)/src/%/,%,$(dir $(shell find $(E_)/src -name '*.h' -o -name '*.hpp'))))) -I$(E_)/src/game -I$(E_)/include/nakedavp
DEFS := -DNDEBUG -D_GNU_SOURCE $(EXTRA)
FLAGS = $(DEFS) $(INC) -MMD -MP -w -fno-strict-aliasing -fsigned-char -fwrapv -fcommon -ffunction-sections -fdata-sections
C_ := -std=gnu11
CXX_ := -std=gnu++14 -fno-exceptions -fno-rtti -fpermissive
PROGRAMS ?= marine alien predator
marine_DEFS := -DMARINE_DEMO=1 -DA_BASE='"/cd/marine"'
alien_DEFS := -DALIEN_DEMO=1 -DA_BASE='"/cd/alien"'
predator_DEFS := -DPREDATOR_DEMO=1 -DA_BASE='"/cd/predator"'

.PHONY: all dc host creator
all: dc
host_CC := gcc -m32 -fno-pie
host_CXX := g++ -m32 -fno-pie
host_OPT ?= -O1 -g -msse2 -mfpmath=sse
host_SYS := a_host a_soft
dc_CC := kos-cc
dc_CXX := kos-c++
dc_OPT ?= -O2 -fno-math-errno -ffinite-math-only -fno-trapping-math
dc_SYS := a_dc a_pvr a_save

define program
$(1)_$(2)_OBJ := $$(SRC:%=$(OUT)/$(1)/$(2)/%.o) $$(SYS:%=$(OUT)/$(1)/$(2)/sys/%.c.o) $$($(1)_SYS:%=$(OUT)/$(1)/$(2)/sys/%.c.o)
$(OUT)/$(1)/$(2)/sys/%.c.o: sys/%.c
	@mkdir -p $$(dir $$@)
	@echo "$(1) $(2) $$*"; $$($(1)_CC) -c $$($(1)_OPT) $(C_) $$(FLAGS) $$($(2)_DEFS) $$< -o $$@
$(OUT)/$(1)/$(2)/%.c.o: $(E_)/src/%.c
	@mkdir -p $$(dir $$@)
	@echo "$(1) $(2) $$*"; $$($(1)_CC) -c $$($(1)_OPT) $(C_) $$(FLAGS) $$($(2)_DEFS) $$< -o $$@
$(OUT)/$(1)/$(2)/%.cpp.o: $(E_)/src/%.cpp
	@mkdir -p $$(dir $$@)
	@echo "$(1) $(2) $$*"; $$($(1)_CXX) -c $$($(1)_OPT) $(CXX_) $$(FLAGS) $$($(2)_DEFS) $$< -o $$@
-include $$(shell find $(OUT)/$(1)/$(2) -name '*.d' 2>/dev/null)
endef
$(foreach p,host dc,$(foreach g,$(PROGRAMS),$(eval $(call program,$(p),$(g)))))

host: $(PROGRAMS:%=$(OUT)/host/%.bin)
$(OUT)/host/marine.bin: $(host_marine_OBJ)
$(OUT)/host/alien.bin: $(host_alien_OBJ)
$(OUT)/host/predator.bin: $(host_predator_OBJ)
$(OUT)/host/%.bin:
	$(host_CXX) -no-pie -rdynamic $(EXTRA) -Wl,--gc-sections -o $@ $^ -lm

dc: $(PROGRAMS:%=$(OUT)/dc/%.elf)
$(OUT)/dc/marine.elf: $(dc_marine_OBJ)
$(OUT)/dc/alien.elf: $(dc_alien_OBJ)
$(OUT)/dc/predator.elf: $(dc_predator_OBJ)
$(OUT)/dc/%.elf:
	kos-c++ -Wl,--gc-sections -Wl,-Map=$@.map -o $@ $^ -lm
	@sh-elf-size $@

# the programs and what else the disc creator needs (tools/gdicreator)
CREATOR := ../tools/gdicreator/resources/avp
creator: dc
	@mkdir -p $(CREATOR)
	sh-elf-objcopy -O binary -R .stack $(OUT)/dc/marine.elf $(CREATOR)/MARINE.BIN
	sh-elf-objcopy -O binary -R .stack $(OUT)/dc/alien.elf $(CREATOR)/ALIEN.BIN
	sh-elf-objcopy -O binary -R .stack $(OUT)/dc/predator.elf $(CREATOR)/PREDATOR.BIN
	$(KOS_BASE)/utils/makeip/makeip -f -g "ALIENS VS PREDATOR" -c "PASCAL PAPARA" $(CREATOR)/IP.BIN
	cp LICENSE $(CREATOR)/LICENCE.TXT
	chmod 644 $(CREATOR)/*
.PHONY: creator
