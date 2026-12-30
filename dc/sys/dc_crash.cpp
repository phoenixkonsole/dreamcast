// Shows on the television where the program stopped. Nobody at a real console
// sees what KallistiOS prints to the serial port, and it goes back to the
// menu of the console right away. The numbers belong to one build: "code" is
// the sum of its instructions, docs/CRASH.md says how to read them.
//
// If the picture hangs, START + DOWN + X + Y shows the same for the place
// where the engine is at that moment.
#ifndef DC_HOST_ANALYSIS

#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <kos/dbgio.h>
#include <kos.h>
#include <dc/biosfont.h>
#include <dc/matrix.h>
#include <dc/pvr.h>
#include <dc/video.h>
#include <dc/vblank.h>
#include <dc/maple.h>
#include <dc/maple/controller.h>

#include "dc_crash.h"

extern char etext;
int main(int, char **);

namespace {

#ifdef DC_CRASH_GAME              // another game with this screen
#define GAME DC_CRASH_GAME
#elif defined(DC_TDM)
#define GAME "The Dark Mod"
#else
#define GAME "DOOM 3"
#endif
const unsigned CODE = 0x8c010000;
const int COLUMNS = 50, LINES = 18;
char text[LINES][COLUMNS + 1];
int line;
kthread_t *engine;

bool isCode(unsigned address) {
#ifdef DC_CRASH_GAME              // only what is behind a call (jsr, bsr, bsrf): fewer old numbers
    if ((address & 1) || address < CODE + 4 || address >= reinterpret_cast<unsigned>(&etext)) return false;
    const unsigned call = reinterpret_cast<const uint16_t *>(address)[-2];
    return (call & 0xf0ff) == 0x400b || (call & 0xf000) == 0xb000 || (call & 0xf0ff) == 0x0003;
#else
    return address >= CODE && address < reinterpret_cast<unsigned>(&etext);
#endif
}

void print(const char *format, ...) __attribute__((format(printf, 1, 2)));
void print(const char *format, ...) {
    static char all[400];
    va_list args;
    va_start(args, format);
    vsnprintf(all, sizeof(all), format, args);
    va_end(args);
    for (const char *p = all; *p && line < LINES; ++line) {
        int n = 0;
        while (p[n] && p[n] != '\n' && n < COLUMNS) ++n;
        memcpy(text[line], p, n);
        text[line][n] = 0;
        p += n;
        if (*p == '\n') ++p;
    }
}

void drawLine(int row, const char *s) {
    for (int column = 0; *s; ++s, ++column) {
        const uint8_t *glyph = bfont_find_char(static_cast<unsigned char>(*s));
        for (int y = 0; y < BFONT_HEIGHT; ++y) {
            // two rows of twelve points share three bytes
            const uint8_t *three = glyph + y / 2 * 3;
            const unsigned bits = y & 1 ? (three[1] & 15) << 8 | three[2] : three[0] << 4 | three[1] >> 4;
            uint16_t *to = vram_s + (24 + row * 24 + y) * vid_mode->width + 20 + column * BFONT_THIN_WIDTH;
            for (int x = 0; x < BFONT_THIN_WIDTH; ++x) {
                if (bits & 0x800 >> x) to[x] = 0xffff;
            }
        }
    }
}

// never returns
void show(const char *what, const irq_context_t *context, const char *detail) {
    static bool shown;
    irq_disable();
    if (shown) {
        for (;;) {}
    }
    shown = true;
    unsigned sum = 0;
    // from main() to KallistiOS, which has variables between its functions
    for (const uint16_t *p = reinterpret_cast<const uint16_t *>(&main); p < reinterpret_cast<const uint16_t *>(&mat_load); ++p) {
        sum = (sum << 1 | sum >> 31) + *p;
    }
#ifdef DC_CRASH_GAME              // a longer name
    print(GAME " for Dreamcast stopped. Please\ntake a photo of it and send it to the developer.\n ");
#else
    print(GAME " for Dreamcast stopped. Please take a photo\nof this screen and send it to the developer.\n ");
#endif
    print("%s", what);
    if (detail) print("%s", detail);
    print("code %08x  graphics %06lx of %06lx-%06lx", sum, PVR_GET(PVR_TA_VERTBUF_POS), PVR_GET(PVR_TA_VERTBUF_START),
          PVR_GET(PVR_TA_VERTBUF_END));
#ifdef DC_CRASH_GAME
    print("%s", DC_CrashWhere());
#endif
    unsigned sp = reinterpret_cast<unsigned>(__builtin_frame_address(0));
    if (context) {
        const uint32_t *r = context->r;
        print("PC %08lx  PR %08lx  SP %08lx", context->pc, context->pr, r[15]);
        for (int i = 0; i < 12; i += 4) print("R%-2d %08lx %08lx %08lx %08lx", i, r[i], r[i + 1], r[i + 2], r[i + 3]);
        sp = r[15];
    }
    // whatever looks like the way here
    char row[COLUMNS + 1];
    int n = snprintf(row, sizeof(row), "way");
    if (sp >= CODE && sp < 0x8d000000 && !(sp & 3)) {
        unsigned end = 0x8cfffffc;
#ifdef DC_CRASH_GAME              // not beyond the stack of the thread
        const kthread_t *thread = thd_get_current();
        const unsigned stack = thread ? reinterpret_cast<unsigned>(thread->stack) : 0;
        if (stack && sp >= stack && sp < stack + thread->stack_size) end = stack + thread->stack_size;
#endif
        for (const unsigned *p = reinterpret_cast<const unsigned *>(sp); reinterpret_cast<unsigned>(p) < end && line < LINES;
             ++p) {
            if (!isCode(*p)) continue;
            n += snprintf(row + n, sizeof(row) - n, " %x", *p);
            if (n > COLUMNS - 9) {
                print("%s", row);
                n = snprintf(row, sizeof(row), "   ");
            }
        }
    }
    if (n > 3) print("%s", row);
    dbgio_enable();
    for (int i = 0; i < line; ++i) printf("[CRASH] %s\n", text[i]);

    // the graphics chip must not write over it
    PVR_SET(PVR_RESET, PVR_RESET_ALL);
    PVR_SET(PVR_RESET, PVR_RESET_NONE);
    vid_set_start(0);
    for (int i = 0; i < vid_mode->width * vid_mode->height; ++i) vram_s[i] = 0x0010;
    for (int i = 0; i < line; ++i) drawLine(i, text[i]);
    for (;;) {}
}

const char *name(irq_t code) {
    switch (code) {
    case EXC_DATA_ADDRESS_READ: return "address error (read)";
    case EXC_DATA_ADDRESS_WRITE: return "address error (write)";
    case EXC_ITLB_MISS: return "no such address (read)";
    case EXC_DTLB_MISS_WRITE: return "no such address (write)";
    case EXC_ILLEGAL_INSTR: case EXC_SLOT_ILLEGAL_INSTR: return "illegal instruction";
    case EXC_FPU: return "floating point error";
    case EXC_DOUBLE_FAULT: return "error inside an interrupt";
    default: return "unexpected exception";
    }
}

void onException(irq_t code, irq_context_t *context, void *) {
    char detail[COLUMNS + 1];
    // the address that was asked for
    snprintf(detail, sizeof(detail), "event %04x  address %08lx", static_cast<unsigned>(code),
             *reinterpret_cast<volatile uint32_t *>(0xff00000c));
    show(name(code), context, detail);
}

void onAssert(const char *file, int at, const char *expression, const char *message, const char *function) {
    static char detail[300];
    const char *slash = strrchr(file, '/');
    snprintf(detail, sizeof(detail), "%s:%d %s\n%s", slash ? slash + 1 : file, at, function ? function : "",
             message ? message : expression);
    show("assertion failed", nullptr, detail);
}

void onVblank(uint32_t, void *) {
    const unsigned keys = CONT_START | CONT_DPAD_DOWN | CONT_X | CONT_Y;
    static int held;
    const maple_device_t *pad = maple_enum_type(0, MAPLE_FUNC_CONTROLLER);
    const cont_state_t *state = pad ? reinterpret_cast<const cont_state_t *>(pad->status) : nullptr;
    held = state && (state->buttons & keys) == keys ? held + 1 : 0;
    if (held == 60) show("stopped with START + DOWN + X + Y", &engine->context, nullptr);
}

}  // namespace

void DC_CrashInit(kthread_t *thread) {
    engine = thread;
    irq_set_handler(EXC_UNHANDLED_EXC, onException, nullptr);
    irq_set_handler(EXC_DOUBLE_FAULT, onException, nullptr);
    assert_set_handler(onAssert);
    vblank_handler_add(onVblank, nullptr);
}

void DC_CrashText(const char *message) {
    show("The engine gave up:", nullptr, message);
}

void DC_WaitGraphics() {
    static int late;
    late = pvr_wait_ready() < 0 ? late + 1 : 0;     // waits 0.1 s
    if (late == 50) show("the graphics chip does not finish", nullptr, nullptr);
}

#endif
