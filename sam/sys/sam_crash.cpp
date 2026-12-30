// Tells on the television why the program stopped: nobody at a real console sees what goes
// to the serial port. The numbers belong to one build, sam/tools/trace.sh names the places.
// Also the first picture, while there is no engine yet that could draw one. GNU GPL v2.
#ifdef __DREAMCAST__
#include <kos.h>
#include <dc/biosfont.h>
#include <dc/pvr.h>
#include <dc/video.h>
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

extern "C" char _etext;

namespace {

enum { COLUMNS = 50, LINES = 18, CODE = 0x8c010000 };
char text[LINES][COLUMNS + 1];
int lines;

void Put(const char *format, ...) __attribute__((format(printf, 1, 2)));
void Put(const char *format, ...) {
    static char all[600];
    va_list args;
    va_start(args, format);
    vsnprintf(all, sizeof(all), format, args);
    va_end(args);
    for (const char *p = all; *p && lines < LINES; ++lines) {
        int n = strcspn(p, "\n");
        if (n > COLUMNS) n = COLUMNS;
        memcpy(text[lines], p, n);
        text[lines][n] = 0;
        printf("[SAM] %s\n", text[lines]);
        p += n;
        if (*p == '\n') ++p;
    }
}

void Draw(int x, int y, const char *s) {
    for (; *s; ++s, x += BFONT_THIN_WIDTH) {
        const uint8_t *glyph = bfont_find_char((unsigned char)*s);
        for (int row = 0; row < BFONT_HEIGHT; ++row) {
            const uint8_t *three = glyph + row / 2 * 3;     // two rows of twelve points
            const unsigned bits = row & 1 ? (three[1] & 15) << 8 | three[2] : three[0] << 4 | three[1] >> 4;
            uint16_t *to = vram_s + (y + row) * vid_mode->width + x;
            for (int i = 0; i < BFONT_THIN_WIDTH; ++i) if (bits & 0x800 >> i) to[i] = 0xffff;
        }
    }
}

// an address behind a call: jsr, bsr or bsrf and the instruction after it
bool IsReturn(unsigned a) {
    if (a < CODE + 4 || a >= reinterpret_cast<unsigned>(&_etext) || (a & 1)) return false;
    const unsigned short call = reinterpret_cast<const unsigned short *>(a)[-2];
    return (call & 0xf0ff) == 0x400b || (call & 0xf000) == 0xb000 || (call & 0xf0ff) == 0x0003;
}

void Show(const char *what, const irq_context_t *context) __attribute__((noreturn));
void Show(const char *what, const irq_context_t *context) {
    static bool shown;
    irq_disable();
    if (shown) for (;;) {}
    shown = true;
    Put("Serious Sam for Dreamcast stopped. Please take a\nphoto of this screen and send it to the developer.\n ");
    Put("%s", what);
    Put("built " __DATE__ " " __TIME__);
    unsigned sp = reinterpret_cast<unsigned>(__builtin_frame_address(0));
    if (context) {
        const uint32_t *r = context->r;
        Put("PC %08lx  PR %08lx  SP %08lx", (unsigned long)context->pc, (unsigned long)context->pr, (unsigned long)r[15]);
        for (int i = 0; i < 12; i += 4)
            Put("R%-2d %08lx %08lx %08lx %08lx", i, (unsigned long)r[i], (unsigned long)r[i + 1], (unsigned long)r[i + 2], (unsigned long)r[i + 3]);
        sp = r[15];
    }
    char row[COLUMNS + 1];
    int n = snprintf(row, sizeof(row), "way");
    if (sp >= CODE && sp < 0x8d000000 && !(sp & 3)) {
        const unsigned *p = reinterpret_cast<const unsigned *>(sp);
        for (int i = 0; i < 4000 && reinterpret_cast<unsigned>(p) < 0x8cfffffc && lines < LINES; ++i, ++p) {
            if (!IsReturn(*p)) continue;
            n += snprintf(row + n, sizeof(row) - n, " %x", *p);
            if (n > COLUMNS - 9) {
                Put("%s", row);
                n = snprintf(row, sizeof(row), "   ");
            }
        }
    }
    if (n > 3) Put("%s", row);
    printf("[SAM] end\n");

    PVR_SET(PVR_RESET, PVR_RESET_ALL);       // the chip must not draw over it
    PVR_SET(PVR_RESET, PVR_RESET_NONE);
    vid_set_mode(DM_640x480, PM_RGB565);
    vid_set_start(0);
    for (int i = 0; i < vid_mode->width * vid_mode->height; ++i) vram_s[i] = 0x0010;
    for (int i = 0; i < lines; ++i) Draw(20, 24 + i * 24, text[i]);
    for (;;) {}
}

void Crash(irq_t code, irq_context_t *context, void *) {
    const char *what = "unexpected exception";
    switch (code) {
    case EXC_DATA_ADDRESS_READ: what = "address error (read)"; break;
    case EXC_DATA_ADDRESS_WRITE: what = "address error (write)"; break;
    case EXC_DTLB_MISS_READ: what = "no such address (read)"; break;
    case EXC_DTLB_MISS_WRITE: what = "no such address (write)"; break;
    case EXC_ILLEGAL_INSTR: case EXC_SLOT_ILLEGAL_INSTR: what = "illegal instruction"; break;
    case EXC_FPU: what = "floating point error"; break;
    case EXC_DOUBLE_FAULT: what = "error inside an interrupt"; break;
    default: break;
    }
    static char all[100];
    snprintf(all, sizeof(all), "%s\nevent %04x  address %08lx", what, (unsigned)code,
             (unsigned long)*reinterpret_cast<volatile uint32_t *>(0xff00000c));
    Show(all, context);
}

void Assertion(const char *file, int line, const char *expression, const char *message, const char *) {
    static char all[300];
    const char *slash = strrchr(file, '/');
    snprintf(all, sizeof(all), "assertion failed\n%s:%d\n%s", slash ? slash + 1 : file, line, message ? message : expression);
    Show(all, NULL);
}

}  // namespace

void Sam_CatchCrashes(void) {
    irq_set_handler(EXC_UNHANDLED_EXC, Crash, NULL);
    irq_set_handler(EXC_DOUBLE_FAULT, Crash, NULL);
    assert_set_handler(Assertion);
}

void Sam_Stopped(const char *message) {
    static char all[500];
    snprintf(all, sizeof(all), "The game gave up:\n%s", message);
    Show(all, NULL);
}

void Sam_FirstPicture(void) {
    static const char loading[] = "Loading ...";
    Draw((vid_mode->width - (int)(sizeof(loading) - 1) * BFONT_THIN_WIDTH) / 2, 392, loading);
}

void Sam_WaitPicture(void) {
    static const char waiting[] = "Waiting for the disc ...";
    Draw((vid_mode->width - (int)(sizeof(waiting) - 1) * BFONT_THIN_WIDTH) / 2, 424, waiting);
}
#endif
