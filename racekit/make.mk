# The part of the Makefile all racing games of racekit share. Set before: NAME (of the files), TITLE (of the disc), ID (folder in the creator), SRCS (C++ files of the game),
# INC (their folders), DATA_DEP and MAKE_DATA (what makes $(B)/data/CATALOG.BIN)
K    := ../racekit
B    := ../build/$(ID)$(if $(TOUR),-tour$(TOUR)$(CAR)$(VIEW))
D    ?= ../build/$(ID)/data
COBJ := $(addprefix $(B)/,rk_world.o rk_draw.o rk_app.o)
XOBJ := $(addprefix $(B)/,$(addsuffix .o,$(notdir $(SRCS))))
TF   := $(if $(TOUR),-DRK_TOUR=$(TOUR)) $(if $(CAR),-DRK_TOUR_CAR=$(CAR)) $(if $(VIEW),-DRK_TOUR_VIEW=$(VIEW))
CF   := -O3 -ffast-math -fno-finite-math-only -std=gnu11 -Wall -Wextra -Wno-missing-field-initializers -Wno-misleading-indentation -Wno-format-truncation -Wno-stringop-overflow -MMD -MP -I$(K) $(TF)
XF   := -O2 -ffast-math -fno-finite-math-only -fsingle-precision-constant -std=gnu++17 -w -MMD -MP -I$(K) $(INC)
vpath %.cpp $(sort $(dir $(SRCS)))

all: $(B)/$(ID).cdi

$(B)/%.o: $(K)/%.c
	@mkdir -p $(B)
	kos-cc $(CF) -c $< -o $@
$(B)/%.cpp.o: %.cpp
	@mkdir -p $(B)
	kos-c++ $(XF) -c $< -o $@
$(B)/$(ID).elf: $(COBJ) $(XOBJ)
	kos-c++ -o $@ $^ -lm
	@sh-elf-size $@

$(D)/CATALOG.BIN: $(DATA_DEP) $(wildcard $(K)/tools/rk/*.py)
	$(MAKE_DATA)

$(B)/$(ID).cdi: $(B)/$(ID).elf $(K)/tools/make_disc.py $(D)/CATALOG.BIN
	sh-elf-objcopy -O binary -R .stack $< $(B)/1ST_READ.BIN
	python3 $(K)/tools/make_disc.py $(B)/1ST_READ.BIN $(D) $(B) $(ID) "$(TITLE)" "$(NAME)"

clean:
	rm -rf $(B)

# what the image creator ships
CREATOR := ../tools/gdicreator/resources/$(ID)
creator: all
	rm -rf $(CREATOR) && mkdir -p $(CREATOR)
	cp $(B)/1ST_READ.BIN $(D)/* $(CREATOR)/
	$(KOS_BASE)/utils/makeip/makeip -f -g "$(TITLE)" -c "PASCAL PAPARA" $(CREATOR)/IP.BIN
	chmod 644 $(CREATOR)/*

.PHONY: all clean creator test
-include $(COBJ:.o=.d) $(XOBJ:.o=.d)
