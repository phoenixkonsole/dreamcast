# Atoll Nord for the Dreamcast
#   source $KOS_BASE/environ.sh && make     -> ../build/atoll/atoll.cdi and gdi/, with our own island
#   make GAME="folder"                      -> with the land of an installed PC game with levels of CryEngine 2 as well
#   make GAME="folder" MODELS="crate,rock_*" TOOLS=name SCRIPTS=name LOGIC=file.xml   -> and what you choose from it
#   make GAME="folder" DEMO=1               -> and the mission of its level, with its people, films and voices, for the demo mode
#   make test                               -> rules, islands and importer on this PC, needs no KallistiOS
B   := ../build/atoll$(if $(TOUR),-tour$(TOUR))
OBJ := $(addprefix $(B)/,game.o render.o main.o flow.o script.o story.o demo.o stage.o mission.o ears.o keep.o card.o)
CF  := -O3 -ffast-math -fno-finite-math-only -std=gnu11 -Wall -Wextra -Wno-missing-field-initializers -Wno-misleading-indentation -Wno-parentheses -MMD -MP $(if $(TOUR),-DTOUR=$(TOUR))

# Lua 5.1.5, MIT licence
LUA     := ../build/lua-5.1.5
LUASUM  := 2640fc56a795f29d28ef15e13c34a47e223960b0240e8cb0a82d9b0738695333
LUAOBJ  := $(addprefix $(B)/lua/,$(addsuffix .o,lapi lcode ldebug ldo ldump lfunc lgc llex lmem lobject lopcodes lparser lstate lstring ltable ltm lundump lvm lzio lauxlib lbaselib ltablib lstrlib lmathlib))
MAKEDISC = python3 tools/make.py $(1) $(if $(GAME),"$(GAME)") $(if $(ONLY),--only "$(ONLY)") $(if $(MODELS),--models "$(MODELS)") $(if $(TOOLS),--tools "$(TOOLS)") $(if $(SCRIPTS),--scripts "$(SCRIPTS)") $(if $(LOGIC),--logic "$(LOGIC)") $(if $(DEMO),--demo)

all: $(B)/atoll.elf
	sh-elf-objcopy -O binary -R .stack $< $(B)/1ST_READ.BIN
	$(call MAKEDISC,$(B) --boot $(B)/1ST_READ.BIN)
# GCC 15.2 for the SH-4 fails with an internal error in reload on render.c otherwise
$(B)/render.o $(B)/stage.o: CF += -O2 -fno-tree-pre
$(B)/%.o: src/%.c Makefile
	@mkdir -p $(B)
	kos-cc $(CF) -c $< -o $@
# names of the nodes and ports of a mission, the same for both sides
src/story_names.h: tools/atoll/story.py
	python3 -c "import sys; sys.path.insert(0, 'tools'); from atoll import story; open('$@', 'w').write(story.header())"
src/sound_names.h: tools/atoll/bank.py tools/atoll/hands.py
	python3 -c "import sys; sys.path.insert(0, 'tools'); from atoll import bank; open('$@', 'w').write(bank.header())"
$(B)/story.o $(B)/demo.o $(B)/keep.o: src/story_names.h
$(B)/demo.o $(B)/mission.o $(B)/stage.o $(B)/ears.o $(B)/keep.o $(B)/main.o: src/story_names.h src/sound_names.h
$(LUA)/src/lua.h:
	@mkdir -p ../build
	curl -fsSL https://www.lua.org/ftp/lua-5.1.5.tar.gz -o ../build/lua.tgz
	echo "$(LUASUM)  ../build/lua.tgz" | sha256sum -c -
	tar xzf ../build/lua.tgz -C ../build && touch $@
$(B)/script.o: CF += -I$(LUA)/src
$(B)/script.o $(LUAOBJ): $(LUA)/src/lua.h
$(B)/lua/%.o:
	@mkdir -p $(B)/lua
	kos-cc -O2 -w -c $(LUA)/src/$*.c -o $@
$(B)/atoll.elf: $(OBJ) $(LUAOBJ)
	kos-cc -o $@ $^ -lm
	@sh-elf-size $@
test: $(LUA)/src/lua.h
	@mkdir -p $(B)-test
	python3 -m pytest -q tests
	$(call MAKEDISC,$(B)-test)
	cc -std=gnu11 -O2 -g -Wall -Wextra -fsanitize=undefined,address -fno-sanitize-recover src/game.c tests/sim.c -lm -o $(B)-test/sim
	$(B)-test/sim $(B)-test/data/ISLAND*.BIN
	cc -std=gnu11 -O2 -g -w -fsanitize=undefined,address -fno-sanitize-recover -I$(LUA)/src src/game.c src/flow.c src/script.c tests/logic.c $(addprefix $(LUA)/src/,$(notdir $(LUAOBJ:.o=.c))) -lm -o $(B)-test/logic
	$(B)-test/logic $(B)-test/data
	python3 tests/demo.py $(B)-test/demo-data
	cc -std=gnu11 -O2 -g -Wall -Wextra -Wno-misleading-indentation -Wno-missing-field-initializers -fsanitize=undefined,address -fno-sanitize-recover src/game.c src/demo.c src/story.c src/keep.c tests/demo.c -lm -o $(B)-test/demo
	$(B)-test/demo $(B)-test/demo-data
clean:
	rm -rf $(B) $(B)-test
.PHONY: all test clean
-include $(OBJ:.o=.d)
