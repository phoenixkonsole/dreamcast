#include "chrono_timer.h"
#include "port.h"

namespace D3 {
static int64_t Start;
void ChronoTimer::Initialize() { Start = port_TimeUS(); }
int64_t ChronoTimer::GetTimeUS() { return port_TimeUS() - Start; }
int64_t ChronoTimer::GetTimeMS() { return GetTimeUS() / 1000; }
float ChronoTimer::GetTime() { return (float)((double)GetTimeUS() * 1e-6); }
void ChronoTimer::SleepMS(int ms) { port_SleepMS(ms); }
void ChronoTimer::Pump() {}
} // namespace D3
