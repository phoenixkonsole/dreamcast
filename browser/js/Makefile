#
# JavaScript by QuickJS, included by javascript/Makefile
# prelude.h is made by browser/build.sh: compile prelude.js prelude.h prelude
#
S_JAVASCRIPT += content.c $(addprefix quickjs/,ns_js.c canvas.c engine.c cutils.c dtoa.c libregexp.c libunicode.c)

# the nodes of libdom are read directly
CFLAGS += -idirafter ../libdom/src

# they are written for GNU C and give many warnings
QUICKJS_OBJ := $(addprefix $(OBJROOT)/content_handlers_javascript_quickjs_,engine.o cutils.o dtoa.o libregexp.o libunicode.o)
$(QUICKJS_OBJ): override CFLAGS += -std=gnu11 -D_GNU_SOURCE -w -fwrapv
