/* AROS's debug output: goes to the serial line */
#ifndef PROTO_AROSSUPPORT_H
#define PROTO_AROSSUPPORT_H
#define CLIB_AROSSUPPORT_PROTOS_H
int kprintf(const char *fmt, ...);
int bug(const char *fmt, ...);
#endif
