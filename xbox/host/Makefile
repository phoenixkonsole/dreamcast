O := ../../build/xbox
F := -std=gnu11 -O2 -g -Wall -Wno-misleading-indentation -DHOST -MMD
CORE := krnl fs hw usb apu nv2a gpu vsh x86
$(O)/host: $(addprefix $(O)/pc/,$(addsuffix .o,$(CORE) host))
	$(CC) -o $@ $^ -lm
$(O)/pc/%.o: ../sys/%.c Makefile
	@mkdir -p $(dir $@)
	$(CC) $(F) -DFLAT -c $< -o $@
$(O)/pc/%.o: %.c Makefile
	@mkdir -p $(dir $@)
	$(CC) $(F) -DFLAT -c $< -o $@
-include $(wildcard $(O)/pc/*.d)
