// Between the engine, the picture and the hardware.
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
extern int MOH_testClock;
extern unsigned MOH_slept;
void MOH_Memory(const char *when);
extern const char *MOH_stage;           // the last "when"
extern bool MOH_smallOn;                 // small pieces of memory from moh_small.cpp: while the game plays
#ifdef __cplusplus
}
#endif
#ifdef MOH_SAMPLE
void MOH_SampleStart();
void MOH_SampleReset();
void MOH_SamplePrint(const char *what);
#else
inline void MOH_SampleStart() {}
inline void MOH_SampleReset() {}
inline void MOH_SamplePrint(const char *) {}
#endif
