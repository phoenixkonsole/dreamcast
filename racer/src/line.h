// The way out of the console: broadband adapter, LAN adapter or modem.
// (c) 2026 Pascal Papara. MIT licence, see ../LICENSE.
#ifndef LINE_H
#define LINE_H
#include <stdint.h>
enum { LINE_OFF,LINE_BUSY,LINE_UP,LINE_NOTHING,LINE_FAILED };   // NOTHING: neither adapter nor modem
int line_open(void);                    // starts it in the background
int line_state(void);
int line_modem(void);                   // 1 = the modem is used
void line_ip(uint8_t *ip);
void line_close(void);                  // hangs up the modem; an adapter stays on
#endif
