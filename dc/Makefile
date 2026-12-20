# Doom 3 Dreamcast port - build with KallistiOS:
#   source $KOS_BASE/environ.sh && make -C dc
#
# Milestone M1 step 1: idlib as a static library for the SH-4.

ENGINE  := ../engine/neo
BUILD   := ../build/dc

IDLIB_SRC := $(filter-out %Simd_3DNow.cpp %Simd_AltiVec.cpp %Simd_MMX.cpp %Simd_SSE.cpp %Simd_SSE2.cpp %Simd_SSE3.cpp \
             %Surface_Polytope.cpp %math/Complex.cpp, \
             $(wildcard $(ENGINE)/idlib/*.cpp $(ENGINE)/idlib/*/*.cpp))
IDLIB_OBJ := $(patsubst $(ENGINE)/%.cpp,$(BUILD)/%.o,$(IDLIB_SRC))

D3_DEFS   := -DD3_IS_BIG_ENDIAN=0 -DID_DREAMCAST_PORT=1
D3_FLAGS  := -O2 -fno-strict-aliasing -std=gnu++11 -Wno-deprecated-declarations \
             -I$(ENGINE) -Iinclude $(D3_DEFS)

all: $(BUILD)/libidlib.a

$(BUILD)/libidlib.a: $(IDLIB_OBJ)
	@mkdir -p $(dir $@)
	kos-ar rcs $@ $^
	@sh-elf-size -t $^ | tail -1

$(BUILD)/%.o: $(ENGINE)/%.cpp
	@mkdir -p $(dir $@)
	kos-c++ -c $(D3_FLAGS) $< -o $@

clean:
	rm -rf $(BUILD)

.PHONY: all clean
