# Serious Engine for the Dreamcast (first game, "The First Encounter"):
#
#   source $KOS_BASE/environ.sh && make -C sam    build/sam/dc/sam.elf
#   make -C sam host                              build/sam/host/sam (32-bit Linux, needs g++-multilib)
#
# The entity classes (*.es) are translated by the class compiler of the engine
# (ecc), which is built for the PC first.
include sources.mk

SE    := ../engine/serious
OUT   := ../build/sam
GEN   := $(OUT)/gen
ECC   := $(OUT)/tools/ecc
HOSTCXX ?= g++

ENGINE_ES := BaseEvents MovableBrushEntity MovableEntity MovableModelEntity PlayerEntity
GEN_CPP := $(ENGINE_ES:%=Engine/Classes/%.cpp) $(ENTITIES:%=Entities/%.cpp) \
           Engine/Base/Parser.cpp Engine/Base/Scanner.cpp \
           classes.cpp
COMMON_SRC := $(addprefix Entities/Common/,Common.cpp Debris.cpp Particles.cpp Stats.cpp PathFinding.cpp HUD.cpp)
SE_SRC  := $(ENGINE_SRC) $(COMMON_SRC) $(GAME_SRC)
SYS_SRC := $(wildcard sys/*.cpp)

DEFS := -DFIRST_ENCOUNTER=1 -DPLATFORM_UNIX=1 -DPRAGMA_ONCE=1 -DSINGLE_THREADED=1 -D_MT=1 -D_REENTRANT=1 -DSTATICALLY_LINKED=1 \
        -DUSE_PORTABLE_C=1 -DNDEBUG=1 -D_NDEBUG=1 -DSAM_PORT=1
INC  := -Icompat -I$(GEN) -I$(GEN)/Entities/StdH -I$(SE) -I$(SE)/Entities -I$(SE)/Engine/zlib
WARN := -w
FLAGS  = $(DEFS) $(INC) $(WARN) -MMD -MP -fno-strict-aliasing -fsigned-char -fwrapv
CXXSTD := -std=gnu++98

.SUFFIXES:
.SECONDARY:
.PHONY: all dc host gen clean
all: dc

# ------------------------------------------------------------- generated files

$(ECC): $(SE)/Ecc/Parser.y $(SE)/Ecc/Scanner.l $(SE)/Ecc/Main.cpp
	@mkdir -p $(OUT)/tools/Ecc
	cp $(SE)/Ecc/* $(OUT)/tools/Ecc/
	rm -f $(OUT)/tools/Ecc/unistd.h  # for Windows
	cd $(OUT)/tools/Ecc && bison -oParser.cpp Parser.y -d && cp Parser.hpp Parser.h && flex -oScanner.cpp Scanner.l
	$(HOSTCXX) -w -O1 -I$(OUT)/tools -I$(OUT)/tools/Ecc -DPLATFORM_UNIX=1 -DPRAGMA_ONCE=1 -o $@ \
	  $(OUT)/tools/Ecc/Main.cpp $(OUT)/tools/Ecc/Parser.cpp $(OUT)/tools/Ecc/Scanner.cpp

# ecc writes next to its input
$(GEN)/%.cpp $(GEN)/%.h $(GEN)/%_tables.h: $(SE)/%.es $(ECC)
	@mkdir -p $(dir $@)
	@cp $< $(GEN)/$*.es
	@cd $(GEN) && $(abspath $(ECC)) $*.es >/dev/null
	@touch $(GEN)/$*.cpp $(GEN)/$*.h $(GEN)/$*_tables.h

$(GEN)/Engine/Base/Parser.cpp: $(SE)/Engine/Base/Parser.y
	@mkdir -p $(dir $@)
	cd $(dir $@) && bison -oParser.cpp $(abspath $<) -d && cp Parser.hpp Parser.h
$(GEN)/Engine/Base/Scanner.cpp: $(SE)/Engine/Base/Scanner.l $(GEN)/Engine/Base/Parser.cpp
	cd $(dir $@) && flex -oScanner.cpp $(abspath $<)

ES_H := $(ENGINE_ES:%=$(GEN)/Engine/Classes/%.h) $(ENTITIES:%=$(GEN)/Entities/%.h)
$(GEN)/classes.cpp: tools/gen_classes.py $(ES_H)
	python3 tools/gen_classes.py $@ $(ES_H)

# Entities/StdH/StdH.h includes ../Global.h, which is generated
$(GEN)/Entities/StdH:
	mkdir -p $@

gen: $(GEN_CPP:%=$(GEN)/%) | $(GEN)/Entities/StdH

# ----------------------------------------------------------------- PC and SH-4

ZLIB := $(addprefix Engine/zlib/,inflate.c adler32.c infblock.c inffast.c inftrees.c trees.c compress.c zutil.c deflate.c infcodes.c infutil.c uncompr.c)

PARSERS := Engine/Base/Parser Engine/Base/Scanner

define platform
$(PARSERS:%=$(OUT)/$(1)/gen/%.o): INC += -I$(SE)/Engine/Base
$(1)_OBJ := $$(SE_SRC:%.cpp=$(OUT)/$(1)/se/%.o) $$(ZLIB:%.c=$(OUT)/$(1)/se/%.o) \
            $$(GEN_CPP:%.cpp=$(OUT)/$(1)/gen/%.o) $$(SYS_SRC:%.cpp=$(OUT)/$(1)/%.o)
$(OUT)/$(1)/se/%.o: $(SE)/%.cpp | gen
	@mkdir -p $$(dir $$@)
	@echo "$(1) $$*"; $$($(1)_CXX) -c $$($(1)_OPT) $$(FLAGS) $$(CXXSTD) $$< -o $$@
$(OUT)/$(1)/se/%.o: $(SE)/%.c
	@mkdir -p $$(dir $$@)
	@$$($(1)_CC) -c $$($(1)_OPT) $$(FLAGS) $$< -o $$@
$(OUT)/$(1)/gen/%.o: $(GEN)/%.cpp | gen
	@mkdir -p $$(dir $$@)
	@echo "$(1) $$*"; $$($(1)_CXX) -c $$($(1)_OPT) $$(FLAGS) $$(CXXSTD) $$< -o $$@
$(OUT)/$(1)/sys/%.o: CXXSTD := -std=gnu++11
$(OUT)/$(1)/sys/%.o: sys/%.cpp | gen
	@mkdir -p $$(dir $$@)
	@echo "$(1) $$*"; $$($(1)_CXX) -c $$($(1)_OPT) $$(FLAGS) $$(CXXSTD) $$< -o $$@
-include $$($(1)_OBJ:.o=.d)
endef

host_CXX := $(HOSTCXX) -m32
host_CC  := gcc -m32
host_OPT ?= -O1 -g -msse2 -mfpmath=sse
dc_CXX   := kos-c++
dc_CC    := kos-cc
# int32_t is a long in newlib, the templates of the engine want an int
dc_OPT   ?= -Os -g1 -U__INT32_TYPE__ -D__INT32_TYPE__=int -U__UINT32_TYPE__ '-D__UINT32_TYPE__=unsigned int' \
            -ffunction-sections -fdata-sections -fno-math-errno -fno-trapping-math
# no unwind tables where no exception can pass: the tables were half a megabyte
NOTHROW := $(shell cd $(SE) && grep -LP '\bthrow\b|\btry\b|Stock|_t *\x28' $(filter %.cpp,$(SE_SRC)))
$(NOTHROW:%.cpp=$(OUT)/dc/se/%.o): dc_OPT += -fno-exceptions -fno-asynchronous-unwind-tables -fno-unwind-tables

# where the time goes: faster code, everything else small
HOT := Rendering/Render Models/RenderModel_View Models/RenderModel Models/VertexGetting Models/RenderModel_Mask \
       Graphics/DrawPort_RenderScene Graphics/DrawPort_Particles Graphics/Graphics Graphics/TextureEffects \
       Graphics/Gfx_wrapper Graphics/Color World/WorldCollision World/WorldCollisionGrid World/WorldRayCasting \
       Math/TextureMapping Math/Projection_Perspective Math/Projection_Simple Math/Geometry Brushes/BrushMip \
       $(patsubst Engine/%.cpp,%,$(filter Engine/Rendering/% Engine/Entities/% Engine/World/% Engine/Network/SessionState% Engine/Base/Lists% Engine/Models/Model.cpp,$(SE_SRC)))
$(HOT:%=$(OUT)/dc/se/Engine/%.o) $(OUT)/dc/sys/sam_render.o $(OUT)/dc/sys/pvr_backend.o: dc_OPT += -O2
$(OUT)/dc/sys/sam_render.o: dc_OPT += -ffast-math

# make ALIGN=1 OUT=../build/samalign: finds what only the real console refuses, see sys/sam_align.cpp
ifdef ALIGN
dc_OPT   += -DSAM_ALIGN -fsanitize=alignment
ALIGN_WRAP := $(foreach f,mat_load mat_store mat_apply pvr_prim pvr_txr_load sq_cpy spu_memload_sq cdrom_stream_request,-Wl,--wrap=$(f))
# the compiler fails here
$(OUT)/dc/gen/Engine/Classes/MovableEntity.o: dc_OPT += -O1
endif

$(eval $(call platform,host))
$(eval $(call platform,dc))

# Skeletal models and terrain came after the first game. What the rest of the engine
# calls of them (only if a level has some) is one function that says so.
NOTTHERE := $(shell cat notthere.txt)

host: $(OUT)/host/sam
$(OUT)/host/sam: $(host_OBJ)
	@$(host_CXX) $(NOTTHERE:%=-Wl,--defsym=%=SamNotThere) -o $@ $^ -lm

dc: $(OUT)/dc/sam.elf
# the unwind tables get an address without memory, see tools/unwind.py
$(OUT)/dc/sam.ld: $(KOS_BASE)/utils/ldscripts/shlelf.xc Makefile
	python3 -c "import re,sys; s=sys.stdin.read(); s=re.sub(r'(?m)^  \.eh_frame +:[^}]*}\n', '', s); print(s.replace('  .stab  ', '  .eh_frame 0x90000000 : { KEEP (*crtbegin.o(.eh_frame)) KEEP (*(EXCLUDE_FILE (*crtend.o) .eh_frame)) KEEP (*crtend.o(.eh_frame)) }\n  .stab  ', 1))" < $< > $@
$(OUT)/dc/sam.elf: $(dc_OBJ) $(OUT)/dc/sam.ld tools/unwind.py
	@KOS_LDFLAGS='$(subst $(KOS_BASE)/utils/ldscripts/shlelf.xc,$(OUT)/dc/sam.ld,$(KOS_LDFLAGS))' kos-c++ -Wl,--gc-sections -Wl,--wrap=cdrom_read_sectors_ex,--wrap=cdrom_stream_start $(ALIGN_WRAP) $(NOTTHERE:%=-Wl,--defsym=_%=_SamNotThere) -o $@ $(dc_OBJ) -lm
	@python3 tools/unwind.py $@ $(OUT)/dc/SAM.EH
	@sh-elf-size $@

# what the image creator ships
CREATOR := ../tools/gdicreator/resources/sam
creator: dc
	@mkdir -p $(CREATOR)
	sh-elf-objcopy -O binary -R .stack -R .eh_frame $(OUT)/dc/sam.elf $(CREATOR)/1ST_READ.BIN
	cp $(OUT)/dc/SAM.EH $(CREATOR)/
	$(KOS_BASE)/utils/makeip/makeip -f -g "SERIOUS SAM" -c "PASCAL PAPARA" $(CREATOR)/IP.BIN
	chmod 644 $(CREATOR)/*

clean:
	rm -rf $(OUT)
