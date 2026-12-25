#pragma once
#include <cstdint>
struct play_information;
bool shw_Init();
void shw_Close();
bool shw_Load(int file);  // makes SoundFiles[file] playable
bool shw_Play(int voice, int file, bool loop, int loop_start, int loop_end, float left, float right);
bool shw_PlayStream(int voice, play_information *info);
void shw_Volume(int voice, float left, float right);
void shw_Pause(int voice, bool paused);
void shw_EndLoop(int voice);
void shw_Stop(int voice);
bool shw_Playing(int voice);
void shw_Frame(); // refills streams
