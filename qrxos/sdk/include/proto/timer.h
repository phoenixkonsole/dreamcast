/* The calls of timer that QRX OS One for Dreamcast has. */
#ifndef PROTO_TIMER_H
#define PROTO_TIMER_H
#include <exec/types.h>
#include <devices/timer.h>
#ifdef __cplusplus
extern "C" {
#endif
#ifndef __NOLIBBASE__
extern struct Device *TimerBase;
#endif
void GetSysTime(struct timeval *tv);
void GetUpTime(struct timeval *tv);
void AddTime(struct timeval *a, struct timeval *b);
void SubTime(struct timeval *a, struct timeval *b);
LONG CmpTime(struct timeval *a, struct timeval *b);
ULONG ReadEClock(struct EClockVal *v);
#ifdef __cplusplus
}
#endif
#endif
