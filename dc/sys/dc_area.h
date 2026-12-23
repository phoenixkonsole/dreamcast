#pragma once
bool DC_OpenArea();
void DC_CloseArea();
void DC_DrawArea(unsigned buttons, int stickX, int stickY, int left, int right);
bool DC_SwitchArea();
bool DC_SecondArea();
bool DC_IsRoute();
const char *DC_RoutePrompt();
unsigned DC_StreamReads();
float DC_EyeHeight();
int DC_InitPVR();
void DC_DrawModifiers();
