/* No network here. (c) 2026 Pascal Papara, GPL v3 */
#pragma once
#define FINISHDELAY 10.0
struct NetServer { void SetFinishTime(double) {} };
inline NetServer *NetGetServer() { return nullptr; }
