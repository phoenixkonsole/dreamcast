// Services each platform provides (dc_*.cpp or host_*.cpp).
#pragma once
#include <cstdint>

#ifndef PORT_WRITE_DIR
#ifdef __DREAMCAST__
#define PORT_WRITE_DIR "/save" // dc_save.cpp
#else
#define PORT_WRITE_DIR "/tmp/d3-write"
#endif
#endif

const char *port_GameDir();
void port_Init();
[[noreturn]] void port_Exit();
int64_t port_TimeUS();
void port_SleepMS(int ms);
const char *port_SaveError(); // why the last saved game could not be stored, or ""
bool port_StartNetwork(); // finds the adapter and gets an address; may take seconds
int port_FreeMemory(); // bytes of the heap still to be had, in many pieces

// The controller as the engine's joystick 1. Axes -32767..32767.
struct PortJoy {
  bool present;
  int x, y;       // stick
  int left, right; // triggers, 0..32767
  unsigned buttons;
  unsigned pov;   // JOYPOV_*
};
void port_ReadJoy(PortJoy *joy);
