// One offline-converted portal area. Coordinates are relative to the camera spawn.
#include "dc_area.h"
#include <dc/pvr.h>
#include <dc/maple/controller.h>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <new>

namespace {
struct Point { float x,y,z; };
struct Triangle { Point p[3]; uint32_t color; };
static_assert(sizeof(Triangle)==40, "Unexpected SH-4 layout");
Triangle *mesh;
uint32_t count;
Point eye;
float yaw, pitch;
bool report;

float distance(Point v, int plane) {
    switch (plane) {
        case 0: return v.z - 2;
        case 1: return v.z + v.x;
        case 2: return v.z - v.x;
        case 3: return 0.75f*v.z + v.y;
        default: return 0.75f*v.z - v.y;
    }
}

// Clip in camera space before reciprocal depth. Each plane adds at most one vertex.
int clip(const Point *src, int n, Point *out, int plane) {
    int used = 0;
    Point prev = src[n-1];
    float a = distance(prev,plane);
    for (int i=0; i<n; ++i) {
        Point v = src[i];
        float b = distance(v,plane);
        if ((a < 0) != (b < 0)) {
            float t = a/(a-b);
            out[used++] = {prev.x+t*(v.x-prev.x),prev.y+t*(v.y-prev.y),prev.z+t*(v.z-prev.z)};
        }
        if (b >= 0) out[used++] = v;
        prev = v;
        a = b;
    }
    return used;
}

void emit(Point v, unsigned color, bool end) {
    pvr_vertex_t vert = {};
    vert.flags = end ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
    vert.z = 1.0f/v.z;
    vert.x = 320+320*v.x*vert.z;
    vert.y = 240-320*v.y*vert.z;
    vert.argb = color;
    pvr_prim(&vert,sizeof(vert));
}
}

void DC_CloseArea() {
    delete[] mesh;
    mesh = nullptr;
    count = 0;
}

bool DC_OpenArea() {
    DC_CloseArea();
    FILE *f = fopen("/cd/area.bin","rb");
    if (!f) return false;
    char tag[4];
    bool ok = fread(tag,1,4,f)==4 && !memcmp(tag,"DCA1",4)
        && fread(&count,4,1,f)==1 && count>0 && count<=2400;
    if (ok) {
        mesh = new(std::nothrow) Triangle[count];
        ok = mesh && fread(mesh,sizeof(Triangle),count,f)==count && fgetc(f)==EOF;
    }
    fclose(f);
    for (unsigned i=0; ok && i<count; ++i) {
        for (auto v: mesh[i].p) {
            if (!(fabsf(v.x)<=65536 && fabsf(v.y)<=65536 && fabsf(v.z)<=65536)) ok = false;
        }
    }
    if (!ok) { DC_CloseArea(); return false; }
    eye = {};
    yaw = pitch = 0;
    report = true;
    printf("[DC] area loaded: %lu triangles, %lu bytes\n",(unsigned long)count,(unsigned long)(count*sizeof(Triangle)));
    return true;
}

void DC_DrawArea(unsigned buttons, int stickX, int stickY, int left, int right) {
    if (abs(stickX)>18) yaw -= stickX*0.00032f;
    if (abs(stickY)>18) pitch = fmaxf(-1.45f,fminf(1.45f,pitch-stickY*0.00025f));
    if (buttons & CONT_START) { eye = {}; yaw = pitch = 0; }
    const float c = cosf(yaw), s = sinf(yaw), cp = cosf(pitch), sp = sinf(pitch);
    float forward = 2.0f*(!!(buttons&CONT_DPAD_UP)-!!(buttons&CONT_DPAD_DOWN));
    float side = 2.0f*(!!(buttons&CONT_DPAD_RIGHT)-!!(buttons&CONT_DPAD_LEFT));
    eye.x += forward*c + side*s;
    eye.y += forward*s - side*c;
    eye.z += (right-left)*0.008f;
    unsigned submitted = 0;
    for (unsigned i=0;i<count;++i) {
        Point buf[2][8];
        for (int j=0;j<3;++j) {
            Point v = mesh[i].p[j];
            float x=v.x-eye.x, y=v.y-eye.y, z=v.z-eye.z, depth=x*c+y*s;
            buf[0][j] = {x*s-y*c,z*cp-depth*sp,depth*cp+z*sp};
        }
        int n=3;
        for (int k=0;k<5 && n>=3;++k) n=clip(buf[k%2],n,buf[1-k%2],k);
        // Keep the emitted vertex stream below the 512 KiB PVR buffer.
        for (int j=2;j<n && submitted<3600;++j) {
            emit(buf[1][0],mesh[i].color,false);
            emit(buf[1][j-1],mesh[i].color,false);
            emit(buf[1][j],mesh[i].color,true);
            ++submitted;
        }
    }
    if (report) {
        printf("[DC] area submitted: %u triangles\n",submitted);
        report = false;
    }
}
