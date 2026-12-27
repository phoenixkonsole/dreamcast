# Stunt Rally for the Dreamcast
#   source $KOS_BASE/environ.sh && make    -> ../build/stuntrally/stuntrally.cdi and gdi/
#   make test                              -> driving on this PC, needs no KallistiOS
#   make TOUR=100 CAR=0                    -> drives track 0 by itself, for tests
# The sources of Stunt Rally 2.7 are fetched once (1.2 GB, only for making the data)
ID    := stuntrally
NAME  := Stunt Rally
TITLE := STUNT RALLY
SRC   ?= ../build/stuntrally-src
SRCS  := src/game.cpp src/sim.cpp $(wildcard ../engine/stuntrally/vdrift/*.cpp)
INC   := -Icompat -Icompat/vdrift -I../engine/stuntrally/vdrift -Isrc
DATA_DEP  := $(wildcard tools/srdata/*.py) | $(SRC)/stuntrally $(SRC)/tracks
MAKE_DATA = python3 -I tools/srdata/make.py $(D) $(SRC)/stuntrally $(SRC)/tracks
include ../racekit/make.mk

$(SRC)/stuntrally:
	git clone -q --depth 1 -b 2.7 https://github.com/stuntrally/stuntrally $@
$(SRC)/tracks:
	git clone -q --depth 1 -b 2.7 https://github.com/stuntrally/tracks $@
