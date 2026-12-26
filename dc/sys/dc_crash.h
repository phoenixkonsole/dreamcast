// what stopped the program, on the television: dc_crash.cpp
#pragma once

struct kthread;
void DC_CrashInit(struct kthread *engine);
void DC_CrashText(const char *message);     // does not return
void DC_WaitGraphics();                     // pvr_wait_ready() that does not wait for ever
