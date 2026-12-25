# Medal of Honor: Allied Assault for the Dreamcast
#
#   source $KOS_BASE/environ.sh && make -C mohaa     build/mohaa/mohaa.elf
#   make -C mohaa check MAP=../out/mohaa/map.dat      test on the PC with a converted map
#   make -C mohaa disc DATA=out/mohaa                 local disc image (contains game data!)
OUT  := ../build/mohaa
SRC  := moh_main moh_draw moh_map
CXXFLAGS_DC := -O2 -std=gnu++17 -fno-exceptions -fno-rtti -ffast-math -ffunction-sections -Wall -Wextra -MMD -MP

.PHONY: all check disc clean
all: $(OUT)/mohaa.elf

$(OUT)/%.o: sys/%.cpp
	@mkdir -p $(OUT)
	kos-c++ $(CXXFLAGS_DC) -c $< -o $@

$(OUT)/mohaa.elf: $(SRC:%=$(OUT)/%.o)
	kos-c++ -Wl,--gc-sections -o $@ $^ -lm
	@sh-elf-size $@

$(OUT)/test-map: sys/test_map.cpp sys/moh_map.cpp sys/moh_map.h
	@mkdir -p $(OUT)
	g++ -O1 -g -Wall -Wextra -fsanitize=address,undefined -o $@ sys/test_map.cpp sys/moh_map.cpp

check: $(OUT)/test-map
	$< $(MAP)

disc: $(OUT)/mohaa.elf
	tools/disc.sh $(OUT)/mohaa.elf $(abspath ../$(DATA)) $(OUT)/disc

clean:
	rm -rf $(OUT)

-include $(SRC:%=$(OUT)/%.d)
