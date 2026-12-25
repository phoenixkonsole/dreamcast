# The level and robot scripts are DLLs in the original. All of them export the
# same nine names, so every script is linked on its own first; then its exports
# get a prefix and everything else becomes local.
SCRIPTS := aigame aigame2 aigame3 aigame4 clutter generic level1
aigame_SRC := AIGame
aigame2_SRC := aigame2
aigame3_SRC := AIGame3
aigame4_SRC := aigame4
clutter_SRC := clutter
generic_SRC := generic
level1_SRC := level1
EXPORTS := InitializeDLL ShutdownDLL GetGOScriptID GetTriggerScriptID GetCOScriptList \
           CreateInstance DestroyInstance CallInstanceEvent SaveRestoreState
SOUT := $(OUT)/engine/descent3/scripts
SCRIPT_LIB := $(addprefix $(SOUT)/,DallasFuncs.o osiris_import.o osiris_vector.o)
SCRIPT_OBJ := $(foreach s,$(SCRIPTS),$(SOUT)/$(s).mod.o)

$(SOUT)/libdallas.a: $(SCRIPT_LIB)
	@rm -f $@; $(AR) rcs $@ $^ 

define script_rule
$(SOUT)/$(1).mod.o: $(SOUT)/$($(1)_SRC).o $(SOUT)/libdallas.a
	@echo "  MOD  $(1)"
	@$(LD) -r --force-group-allocation -o $$@.tmp $$^
	@$(OBJCOPY) $(foreach e,$(EXPORTS),--redefine-sym $(SYMPFX)$(e)=$(SYMPFX)$(1)_$(e) --keep-global-symbol=$(SYMPFX)$(1)_$(e)) $$@.tmp $$@
	@rm -f $$@.tmp
endef
$(foreach s,$(SCRIPTS),$(eval $(call script_rule,$(s))))

# The rules of a network game and its connection screen, built the same way.
NOUT := $(OUT)/engine/descent3
anarchy_OBJ := $(NOUT)/netgames/anarchy/anarchy.o $(patsubst $(ENG)/%.cpp,$(NOUT)/%.o,$(wildcard $(ENG)/netgames/dmfc/*.cpp))
anarchy_EXPORTS := DLLGetGameInfo DLLGameInit DLLGameCall DLLGameClose
lanclient_OBJ := $(NOUT)/netcon/lanclient/lanclient.o
lanclient_EXPORTS := DLLMultiInit DLLMultiCall DLLMultiClose
NETMODS := anarchy lanclient
SCRIPT_OBJ += $(NETMODS:%=$(NOUT)/%.mod.o)
$(anarchy_OBJ): CXXFLAGS += -I$(ENG)/netgames/includes -I$(ENG)/netgames/dmfc -DOUTRAGE_VERSION -fno-gnu-unique
$(lanclient_OBJ): CXXFLAGS += -I$(ENG)/netcon/includes -fno-gnu-unique

define net_rule
$(NOUT)/$(1).mod.o: $($(1)_OBJ)
	@echo "  MOD  $(1)"
	@$(LD) -r --force-group-allocation -o $$@.tmp $$^
	@$(OBJCOPY) $(foreach e,$($(1)_EXPORTS),--redefine-sym $(SYMPFX)$(e)=$(SYMPFX)$(1)_$(e) --keep-global-symbol=$(SYMPFX)$(1)_$(e)) $$@.tmp $$@
	@rm -f $$@.tmp
endef
$(foreach m,$(NETMODS),$(eval $(call net_rule,$(m))))
-include $(anarchy_OBJ:.o=.d) $(lanclient_OBJ:.o=.d)
-include $(SCRIPT_LIB:.o=.d) $(foreach s,$(SCRIPTS),$(SOUT)/$($(s)_SRC).d)
