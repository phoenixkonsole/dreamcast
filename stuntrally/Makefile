# Stunt Rally for the Dreamcast
#   source $KOS_BASE/environ.sh && make    -> ../build/stuntrally/stuntrally.cdi and gdi/
#   make test                              -> driving on this PC, needs no KallistiOS
#   make TOUR=100 EXTRA=TOUR.TXT            -> drives by itself, for tests: racekit/rk_tour.h
# The sources of Stunt Rally 2.7 are fetched once (1.2 GB, only for making the data; needs pip install numpy pillow meshoptimizer)
ID    := stuntrally
NAME  := Stunt Rally
TITLE := STUNT RALLY
SRC   ?= ../build/stuntrally-src
SRCS  := src/game.cpp src/sim.cpp $(wildcard ../engine/stuntrally/vdrift/*.cpp)
INC   := -Icompat -Icompat/vdrift -I../engine/stuntrally/vdrift -Isrc
DATA_DEP  := $(wildcard tools/srdata/*.py) | $(SRC)/stuntrally $(SRC)/tracks
MAKE_DATA = python3 -I tools/srdata/make.py $(D) $(SRC)/stuntrally $(SRC)/tracks
include ../racekit/make.mk

FETCH  = mkdir -p $@ && git -C $@ init -q && git -C $@ fetch -q --depth 1 https://github.com/stuntrally/$(@F) $(1) && git -C $@ checkout -q FETCH_HEAD
$(SRC)/stuntrally:
	$(call FETCH,9a7efa5aea7f792f88220d75a6e0d9e22c8ea6e6)
$(SRC)/tracks:
	$(call FETCH,8541cd0aa67f03b03f2c163ff27ec8bc977a9976)

# where the ghosts of the original drove there is ground and nothing in the way; then a simple driver goes round the easier tracks
H     := $(B)/host
HOBJ  := $(addprefix $(H)/,$(addsuffix .o,$(notdir $(SRCS))) rk_world.c.o game_test.cpp.o)
HF    := -O2 -g -ffast-math -fno-finite-math-only -fsingle-precision-constant -w -I../racekit $(INC)
vpath %.cpp tests
$(H)/%.cpp.o: %.cpp
	@mkdir -p $(H)
	c++ -std=gnu++17 $(HF) -c $< -o $@
$(H)/rk_world.c.o: ../racekit/rk_world.c
	@mkdir -p $(H)
	cc -std=gnu11 $(HF) -c $< -o $@
$(H)/game_test: $(HOBJ)
	c++ -o $@ $^
$(H)/relay_test: tests/relay_test.cpp tests/game_test.cpp $(filter-out $(H)/game_test.cpp.o,$(HOBJ))
	c++ -std=gnu++17 $(HF) -Itests -o $@ $(filter-out tests/game_test.cpp,$^)
$(H)/way_test: tests/way_test.cpp $(H)/rk_world.c.o
	c++ $(HF) -o $@ $^
test: $(H)/game_test $(H)/way_test $(H)/relay_test $(D)/CATALOG.BIN
	$(H)/way_test $(D)
	python3 tests/drive_all.py $(H) $(D)
