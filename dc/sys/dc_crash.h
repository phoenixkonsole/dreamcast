// what stopped the program, on the television: dc_crash.cpp
#pragma once

struct kthread;
void DC_CrashInit(struct kthread *engine);
void DC_CrashText(const char *message);     // does not return
const char *DC_CrashWhere();                // with DC_CRASH_GAME: what the game was doing, its own function
void DC_WaitGraphics();                     // pvr_wait_ready() that does not wait for ever
