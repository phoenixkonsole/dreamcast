# Racer 0.5 for the Dreamcast
#   source $KOS_BASE/environ.sh && make    -> ../build/racer/racer.cdi and gdi/, with the car and the track of racer.nl
#   make DATA=folder                       -> with the cars and tracks of a Racer 0.5 folder you have
#   make test                              -> converter and physics on this PC, needs no KallistiOS (but g++ -m32)
# The source of Racer itself is not in this repository: tools/fetch.py gets it from racer.nl.
B    := ../build/racer$(if $(TEST),-test$(MODE)$(NAME))$(if $(ALIGN),-align)
O    := ../build/racer-original
DATA ?= $(O)/data
CARS := rcar rwheel rbody rsusp rengine rgearbox rdifferential rdriveline rsteer rwing rpacejka rrigid rtimeline renv rfilter
D3   := dvector dmatrix dquat daabb dobb dplane itriobbf dspline_hm dbox
QLIB := qinfo qcurve qstring qfile qobject qeval
FLAG := -DdSINGLE -DHUGE=HUGE_VALF -Icompat -I$(O)/source/include -ffunction-sections -fdata-sections -MMD -MP
# old C++, and single numbers because the FPU of the console is made for them
OLD  := -std=gnu++98 -fpermissive -w -fno-exceptions -fno-rtti
FAST := -O2 -ffast-math -fno-finite-math-only -fsingle-precision-constant
CF   := -O3 -ffast-math -fno-finite-math-only -std=gnu11 -fexec-charset=ISO-8859-1 -Wall -Wextra -Wno-missing-field-initializers \
        -ffunction-sections -fdata-sections -MMD -MP $(if $(TEST),-DRACER_TEST=$(TEST) -DRACER_TEST_MODE=$(or $(MODE),0) $(NET))
# finds what only the real console refuses, see tests/align.c
ifdef ALIGN
FLAG += -fsanitize=alignment
CF   += -fsanitize=alignment
WRAP := $(foreach f,mat_load mat_store mat_apply pvr_txr_load sq_cpy spu_memload_sq cdrom_read_sectors_ex,-Wl,--wrap=$(f))
endif
ODE   = $(notdir $(basename $(wildcard $(O)/source/src/libs/ode/*.cpp $(O)/source/src/libs/ode/*.c)))
OBJ   = $(addprefix $(1)/,$(addsuffix .o,$(CARS) $(D3) $(QLIB) $(addprefix ode/,$(ODE)) sim world driver replay net))
GOT  := $(O)/source/.got $(O)/data/.got

ifeq ($(wildcard $(GOT)),$(GOT))
all: $(B)/racer.cdi
test: $(B)/host/drive $(B)/host/race $(B)/host/replay $(B)/host/net $(B)/data/INDEX.TXT
	$(B)/host/drive $(B)/data 20
	$(B)/host/race $(B)/data 200 4
	$(B)/host/replay $(B)/data
	$(B)/host/net $(B)/data
	cd tests && python3 -m pytest -q
else
all test: $(GOT)
	$(MAKE) $@
endif
$(O)/source/.got: tools/fetch.py
	python3 tools/fetch.py $(O)/source && touch $@
$(O)/data/.got: tools/fetch.py
	python3 tools/fetch.py $(O)/data data && touch $@

S := $(O)/source/src
define rules
$(1)/%.o: $(S)/racer/lib/%.cpp Makefile ; @mkdir -p $(1)/ode ; $(2) $(OLD) $(FAST) $(FLAG) -c $$< -o $$@
$(1)/%.o: $(S)/libs/d3/%.cpp Makefile ; @mkdir -p $(1)/ode ; $(2) $(OLD) $(FAST) $(FLAG) -c $$< -o $$@
$(1)/%.o: $(S)/libs/qlib/%.cpp Makefile ; @mkdir -p $(1)/ode ; $(2) $(OLD) $(FAST) $(FLAG) -c $$< -o $$@
$(1)/ode/%.o: $(S)/libs/ode/%.cpp Makefile ; @mkdir -p $(1)/ode ; $(2) $(OLD) $(FAST) $(FLAG) -c $$< -o $$@
$(1)/ode/%.o: $(S)/libs/ode/%.c Makefile ; @mkdir -p $(1)/ode ; $(3) -w $(FAST) $(FLAG) -c $$< -o $$@
$(1)/%.o: src/%.cpp Makefile ; @mkdir -p $(1)/ode ; $(2) $(OLD) $(FAST) $(FLAG) -c $$< -o $$@
$(1)/%.o: src/%.c Makefile ; @mkdir -p $(1)/ode ; $(3) $(CF) -c $$< -o $$@
endef
$(eval $(call rules,$(B),kos-c++,kos-cc))
$(eval $(call rules,$(B)/host,g++ -m32 -g -DSIM_QUIET,gcc -m32 -g))

$(B)/racer.elf: $(call OBJ,$(B)) $(addprefix $(B)/,gfx.o sound.o line.o main.o $(if $(ALIGN),align.o))
	kos-c++ -o $@ $^ $(WRAP) -Wl,--gc-sections -lppp -lm
	@sh-elf-size $@

$(B)/align.o: tests/align.c Makefile ; kos-cc $(CF) -c $< -o $@

$(B)/host/drive: $(call OBJ,$(B)/host) tests/drive.cpp
	g++ -m32 -g -o $@ $^ -Wl,--gc-sections -lm
$(B)/host/race: $(call OBJ,$(B)/host) tests/race.c
	g++ -m32 -g -o $@ $^ -Wl,--gc-sections -lm

$(B)/host/replay: $(call OBJ,$(B)/host) tests/replay.c
	g++ -m32 -g -o $@ $^ -Wl,--gc-sections -lm

$(B)/host/net: $(call OBJ,$(B)/host) tests/net.c
	g++ -m32 -g -o $@ $^ -Wl,--gc-sections -lm -lpthread

$(B)/data/INDEX.TXT: $(wildcard tools/racerdata/*.py)
	python3 -c "import sys; sys.path.insert(0, 'tools'); from racerdata import disc; disc.build(disc.find('$(DATA)'), '$(B)/data')"

$(B)/racer.cdi: $(B)/racer.elf tools/make_disc.py $(wildcard tools/racerdata/*.py)
	sh-elf-objcopy -O binary -R .stack $< $(B)/1ST_READ.BIN
	python3 tools/make_disc.py $(B)/1ST_READ.BIN $(DATA) $(B)

clean:
	rm -rf $(B)

# what the image creator ships
CREATOR := ../tools/gdicreator/resources/racer
creator: all
	@mkdir -p $(CREATOR)
	cp $(B)/1ST_READ.BIN LICENSE $(CREATOR)/
	$(KOS_BASE)/utils/makeip/makeip -f -g "RACER" -c "PASCAL PAPARA" $(CREATOR)/IP.BIN
	chmod 644 $(CREATOR)/*

.PHONY: all test clean creator
-include $(wildcard $(B)/*.d $(B)/ode/*.d $(B)/host/*.d $(B)/host/ode/*.d)
