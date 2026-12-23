#pragma once
#include <stdint.h>

extern bool dcReferenceGeometry;
extern bool dcCheckVertices;
extern uint32_t dcVertexHash;
void DC_BenchBegin();
void DC_BenchDraw();
void DC_BenchEnd();
bool DC_BenchScene(int scene);
