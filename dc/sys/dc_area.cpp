// One offline-converted portal area. Coordinates are relative to the camera spawn.
#include "dc_area.h"
#include "dc_world.h"
#include "dc_camera.h"
#include "dc_vertex_cache.h"
#include "dc_target.h"
#include "dc_vq.h"
#include "dc_visibility.h"
#include "dc_portal.h"
#include "dc_collision.h"
#include "dc_bench.h"
#include "dc_route.h"
#include <kos/timer.h>
#include <kos/thread.h>
#include <kos/sem.h>
#include <malloc.h>
#include <dc/pvr.h>
#include <dc/maple/controller.h>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <new>

namespace {
using visibility::Point;
constexpr unsigned maxFaces=2400, groupSize=8;
visibility::Bounds bounds[(maxFaces+groupSize-1)/groupSize];
struct Triangle { Point p[3]; uint32_t color; };
static_assert(sizeof(Triangle)==40, "Unexpected SH-4 layout");
// The opaque renderer uses only RGB. Store per-face metadata in the high byte.
enum : uint32_t { UseYForU=1u<<24, UseYForV=1u<<25, Glow=1u<<26, Reuse=1u<<27, SameRGB=1u<<28 };
unsigned projection(const Point *p, unsigned color) {
    Point a={p[1].x-p[0].x,p[1].y-p[0].y,p[1].z-p[0].z};
    Point b={p[2].x-p[0].x,p[2].y-p[0].y,p[2].z-p[0].z};
    float nx=fabsf(a.y*b.z-a.z*b.y), ny=fabsf(a.z*b.x-a.x*b.z), nz=fabsf(a.x*b.y-a.y*b.x);
    if ((color&255)>195 || ((color>>16)&255)>220) return Glow;
    return (nx>ny && nx>nz ? UseYForU : 0) | (nz>=nx && nz>=ny ? UseYForV : 0);
}

void prepareFaces(Triangle *faces, unsigned size, visibility::Bounds *boxes=bounds) {
    for (unsigned i=0;i<size;++i) {
        Triangle &face=faces[i];
        auto &box=boxes[i/groupSize];
        if (i%groupSize==0) box={face.p[0],face.p[0]};
        for (auto v:face.p) box.include(v);
        unsigned flags=projection(face.p,face.color);
        if (i%groupSize && (faces[i-1].color&(UseYForU|UseYForV|Glow))==flags &&
            !memcmp(&faces[i-1].p[0],&face.p[0],sizeof(Point)) &&
            !memcmp(&faces[i-1].p[2],&face.p[1],sizeof(Point)))
        {
            flags |= Reuse;
            if (((faces[i-1].color^face.color)&0xffffffu)==0) flags |= SameRGB;
        }
        face.color=(face.color&0xffffffu)|flags;
    }
}

Triangle *mesh;
uint32_t count;
Point eye;
float yaw, pitch;
bool report;
bool second;
bool mission, cargo, won, missing;
unsigned oldButtons;
uint64_t lastTick;
pvr_poly_hdr_t panelHeader;
pvr_ptr_t panelTexture;

unsigned panelBytes;
bool modifierBins;
bool loadVQ(vq::Layout &layout) {
    FILE *f=fopen("/cd/panel.dt","rb");
    if (!f) return false;
    pvr_ptr_t texture=nullptr;
    if (vq::readHeader(f,layout)) texture=pvr_mem_malloc(layout.allocation);
    bool ok=texture && vq::upload(f,layout,[texture](uint8_t *block,unsigned pos,unsigned count) {
        pvr_txr_load(block,static_cast<uint8_t *>(texture)+pos,count);
    });
    fclose(f);
    if (!ok) {
        if (texture) pvr_mem_free(texture);
        return false;
    }
    panelTexture=texture;
    panelBytes=layout.allocation;
    return true;
}

bool generatePanels() {
    panelTexture = pvr_mem_malloc(64*64*2);
    if (!panelTexture) return false;
    alignas(32) uint16_t pixels[4*64];
    for (int y=0;y<64;++y) {
        for (int x=0;x<64;++x) {
            int u = x<32 ? x : 63-x, v = y<32 ? y : 63-y;
            int edge = u<v ? u : v;
            int value = 24 + ((x*13+y*71+x*y)%4);
            if (edge==0) value=9;
            if (edge==1) value=31;
            if (u>=4 && u<=6 && v>=4 && v<=6) value=12;
            if (u<17 && v>=23 && v%3==0) value=17;
            pixels[(y%4)*64+x] = (value<<11)|(value<<6)|value;
        }
        if (y%4==3)
            pvr_txr_load(pixels,static_cast<uint16_t *>(panelTexture)+(y-3)*64,sizeof(pixels));
    }
    panelBytes=64*64*2;
    return true;
}

void compilePanel(pvr_poly_hdr_t &header,pvr_ptr_t texture,unsigned side,bool compressed,bool mipmaps) {
    pvr_poly_cxt_t ctx;
    unsigned format=compressed ? PVR_TXRFMT_VQ_ENABLE : PVR_TXRFMT_NONTWIDDLED;
    pvr_poly_cxt_txr(&ctx,PVR_LIST_OP_POLY,PVR_TXRFMT_RGB565|format,
                     side,side,texture,PVR_FILTER_BILINEAR);
    ctx.txr.mipmap=mipmaps;
    ctx.fmt.modifier=modifierBins;
    ctx.gen.modifier_mode=false;
    ctx.gen.culling=PVR_CULLING_NONE;
    pvr_poly_compile(&header,&ctx);
}

bool initPanels() {
    if (panelTexture) return true;
    vq::Layout layout{};
    bool compressed=loadVQ(layout);
    if (!compressed && !generatePanels()) return false;
    unsigned side=compressed ? layout.side : 64;
    bool mipmaps=compressed && layout.mipmaps;
    printf("[DC] panel %s %u bytes %ux%u mip=%d\n",compressed?"VQ":"raw",panelBytes,side,side,mipmaps);
    compilePanel(panelHeader,panelTexture,side,compressed,mipmaps);
    return true;
}

static_assert(maxFaces*3<=dc::VertexCache::stride,"DCA2 index must fit cache key");
dc::VertexCache vertexCache;
#ifdef DC_VERTEX_PROBE
bool bypassCache,bypassStrips;
unsigned rotations;
#endif

inline float localLight(float x,float y,float z) {
    return 1.3f/(1+(x*x+y*y+z*z)/30000);
}

inline float vertexLight(Point v,float x,float y,float z) {
    float dx=v.x-(second ? 240 : 320), dz=v.z-80;
    return 0.46f + 1.35f/(1+(dx*dx+v.y*v.y+dz*dz)/24000)
                 + localLight(x,y,z);
}

struct Corner { float x,y,z,u,v,light; };


float distance(Corner v, int plane) {
    switch (plane) {
        case 0: return v.z - 2;
        case 1: return v.z + v.x;
        case 2: return v.z - v.x;
        case 3: return 0.75f*v.z + v.y;
        default: return 0.75f*v.z - v.y;
    }
}

// Clip in camera space before reciprocal depth. Each plane adds at most one vertex.
int clip(const Corner *src, int n, Corner *out, int plane) {
    int used = 0;
    Corner prev = src[n-1];
    float a = distance(prev,plane);
    for (int i=0; i<n; ++i) {
        Corner v = src[i];
        float b = distance(v,plane);
        if ((a < 0) != (b < 0)) {
            float t = a/(a-b);
            out[used++] = {prev.x+t*(v.x-prev.x),prev.y+t*(v.y-prev.y),prev.z+t*(v.z-prev.z),
                           prev.u+t*(v.u-prev.u),prev.v+t*(v.v-prev.v),
                           prev.light+t*(v.light-prev.light)};
        }
        if (b >= 0) out[used++] = v;
        prev = v;
        a = b;
    }
    return used;
}

// Expand B,C,A,D back to A,B,C and A,C,D for the legacy benchmark hash.
static void hashTriangle(pvr_vertex_t a,pvr_vertex_t b,pvr_vertex_t c) {
    pvr_vertex_t tri[]={a,b,c};
    tri[0].flags=tri[1].flags=PVR_CMD_VERTEX;
    tri[2].flags=PVR_CMD_VERTEX_EOL;
    const auto *data=reinterpret_cast<const unsigned char *>(tri);
    for (unsigned i=0;i<sizeof(tri);++i) dcVertexHash=(dcVertexHash^data[i])*16777619u;
}

// Reserve complete strips so no strip crosses a transfer or material change.
struct VertexBatch {
    static constexpr unsigned capacity=48;
    alignas(32) pvr_vertex_t vertices[capacity];
    unsigned used = 0;

    void flush() {
        if (!used) return;
        const unsigned bytes=used*sizeof(vertices[0]);
        if (dcCheckVertices) {
            for (unsigned i=0;i<used;) {
                const auto *p=vertices+i;
                if (p[2].flags==PVR_CMD_VERTEX_EOL) {
                    hashTriangle(p[0],p[1],p[2]);
                    i+=3;
                } else {
                    hashTriangle(p[2],p[0],p[1]);
                    hashTriangle(p[2],p[1],p[3]);
                    unsigned n=4;
                    while (i+n<used && p[n-1].flags!=PVR_CMD_VERTEX_EOL) {
                        if (n&1) hashTriangle(p[n-1],p[n-2],p[n]);
                        else hashTriangle(p[n-2],p[n-1],p[n]);
                        ++n;
                    }
                    i+=n;
                }
            }
        }
        pvr_prim(vertices,bytes);
        used=0;
    }
};

void emit(VertexBatch &batch, const Corner &v, unsigned color, bool end) {
    pvr_vertex_t &vert=batch.vertices[batch.used++];
    vert.oargb=0;
    vert.flags = end ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
    vert.z = 1.0f/v.z;
    vert.x = 320+320*v.x*vert.z;
    vert.y = 240-320*v.y*vert.z;
    vert.u=v.u;
    vert.v=v.v;
    unsigned lit=0xff000000;
    for (int shift=0;shift<=16;shift+=8) {
        // SH-4 converts signed integers directly. Both values fit in 0..255.
        int component=int((color>>shift)&255);
        float channel=component*v.light;
        // Light is finite and nonnegative. Avoid a libm call per channel on SH-4.
        float capped=dcReferenceGeometry ? fminf(channel,255) : (channel>255 ? 255 : channel);
        lit |= unsigned(int(capped)) << shift;
    }
    vert.argb = lit;
}

// A fan pair ABC, ACD becomes BCA, ACD with alternating strip winding.
// The shared edge keeps the same diagonal even after clipping.
static void emitFan(VertexBatch &batch,const Corner &a,const Corner &b,const Corner &c,
                    const Corner *d,unsigned color) {
    if (batch.used+(d ? 4 : 3)>VertexBatch::capacity) batch.flush();
    if (d) {
        emit(batch,b,color,false);
        emit(batch,c,color,false);
        emit(batch,a,color,false);
        emit(batch,*d,color,true);
    } else {
        emit(batch,a,color,false);
        emit(batch,b,color,false);
        emit(batch,c,color,true);
    }
}
#include "dc_disc.inl"
#include "dc_stream.inl"
#include "dc_dummy.inl"
#include "dc_room_textures.inl"
}

void DC_CloseArea() {
    textures::close();
    dummy::reset();
    rooms::close();
    disc::stop();
    delete[] mesh;
    mesh = nullptr;
    count = 0;
}

static bool loadArea(bool next, bool initial=false) {
    FILE *f = fopen(next ? "/cd/area2.bin" : "/cd/area.bin","rb");
    if (!f) return false;
    char tag[4];
    uint32_t size=0;
    bool tagged = fread(tag,1,4,f)==4;
    bool testRoom = tagged && !memcmp(tag,next ? "DCB1" : "DCH1",4);
    bool ok = tagged && (testRoom || !memcmp(tag,"DCA1",4))
        && (initial || testRoom==mission)
        && fread(&size,4,1,f)==1 && size>0 && size<=maxFaces;
    Triangle *candidate = ok ? new(std::nothrow) Triangle[size] : nullptr;
    ok = candidate && fread(candidate,sizeof(Triangle),size,f)==size && fgetc(f)==EOF;
    fclose(f);
    for (unsigned i=0; ok && i<size; ++i) {
        for (auto v: candidate[i].p) {
            if (!(fabsf(v.x)<=65536 && fabsf(v.y)<=65536 && fabsf(v.z)<=65536)) ok = false;
        }
    }
    if (!ok || !initPanels()) { delete[] candidate; return false; }
    printf("[DC] area %d: mesh peak %lu bytes, texture %u bytes\n",
           next ? 2 : 1,(unsigned long)((count+size)*sizeof(Triangle)),panelBytes);
    DC_CloseArea();
    prepareFaces(candidate,size);
    mesh=candidate;
    count=size;
    second=next;
    mission=testRoom;
    eye = {};
    yaw = pitch = 0;
    report = true;
    printf("[DC] area loaded: %lu triangles, %lu bytes\n",(unsigned long)count,(unsigned long)(count*sizeof(Triangle)));
    return true;
}

bool DC_OpenArea() {
    cargo = won = missing = false;
    oldButtons = CONT_A | CONT_START;
    lastTick = timer_ms_gettime64();
    FILE *portals=fopen("/cd/portals.bin","rb");
    if (portals) {
        DC_CloseArea();
        mission=second=report=false;
        eye={};
        pitch=yaw=0;
        if (rooms::open(portals)) { textures::loadMapping(); dummy::start(); return true; }
        rooms::close();
        return false;
    }
    return loadArea(false,true);
}

float DC_EyeHeight() { return eye.z; }
unsigned DC_StreamReads() { return rooms::reads; }
bool DC_IsRoute() { return mission || rooms::doorCount; }

const char *DC_RoutePrompt() {
    if (dummy::enabled) return "A DOOR   X JUMP   Y FIRE   B MENU";
    if (rooms::doorCount) return "A DOOR   X JUMP   START RESET   B MENU";
    if (missing) return "ROOM UNAVAILABLE    B  MENU";
    if (won) return "DELIVERED    START  REPLAY    B  MENU";
    if (!second) return cargo ? "RETURN TO THE START    B  MENU" : "REACH THE ORANGE DOOR    B  MENU";
    if (cargo) return "CARGO SECURED    RETURN VIA ENTRY";
    return route::action(true,false,eye.x,eye.y,true)==route::Collect ?
        "A  COLLECT CARGO" : "REACH THE CENTER OF THE ORANGE PAD";
}
bool DC_SwitchArea() { return !rooms::doorCount && loadArea(!second); }
bool DC_SecondArea() { return second; }

static void drawMesh(const dc::Camera &camera,const Triangle *mesh,unsigned count,const visibility::Bounds *bounds,
                     int throughRoom,VertexBatch &batch,unsigned &submitted,unsigned &skipped,const rooms::IndexedMesh *indexed=nullptr) {
    const float c=camera.c,s=camera.s,cp=camera.cp,sp=camera.sp;

    bool strips=!dcReferenceGeometry;
    bool cached=indexed && !dcReferenceGeometry;
#ifdef DC_VERTEX_PROBE
    cached=cached && !bypassCache;
    strips=strips && !bypassStrips;
#endif
    if (cached) vertexCache.begin();

    Corner saved[2];
    unsigned savedMasks[2]={};

    Corner middle{};
    bool pendingPair=false;
    unsigned stripLength=0;

    for (unsigned i=0;i<count && submitted<3600;++i) {
        if (i%groupSize==0) stripLength=0;
        if (i%groupSize==0 && !dcReferenceGeometry &&
            (bounds[i/groupSize].outside(eye,c,s,cp,sp) ||
             (throughRoom>=0 && rooms::hidden(throughRoom,bounds[i/groupSize])))) {
            skipped+=count-i<groupSize ? count-i : groupSize;
            i+=groupSize-1;
            continue;
        }
        Corner buf[2][8];
        Triangle decoded;
        if (indexed && !cached) indexed->decode(i,decoded);
        const Triangle *face=indexed ? &decoded : &mesh[i];
        unsigned color=cached ? indexed->triangles[i].color() : face->color;
        unsigned flags=dcReferenceGeometry ? projection(face->p,color) : color;
        bool luminous=flags&Glow;
        int first=0;
        if (flags&Reuse) {
            buf[0][0]=saved[0];
            buf[0][1]=saved[1];
            first=2;
        }
        for (int j=first;j<3;++j) {
            Point v,q;
            float light;
            if (cached) {
                unsigned index=indexed->triangles[i].index[j];
                const auto &entry=vertexCache.get(index,[&](dc::VertexCache::Entry &out) {
                    out.world=indexed->point(index);
                    float x=out.world.x-eye.x, y=out.world.y-eye.y, z=out.world.z-eye.z;
                    out.view=camera.rotate(x,y,z);
                    out.light=indexed->lighting ?
                        indexed->lighting[index]*(1.f/32768)+localLight(x,y,z) :
                        vertexLight(out.world,x,y,z);
#ifdef DC_VERTEX_PROBE
                    ++rotations;
#endif
                });
                v=entry.world;
                q=entry.view;
                light=entry.light;
            } else {
                v=face->p[j];
                float x=v.x-eye.x, y=v.y-eye.y, z=v.z-eye.z;
                q=camera.rotate(x,y,z,dcReferenceGeometry);
                if (luminous) light=1.3f;
                else if (indexed && indexed->lighting)
                    light=indexed->lighting[indexed->triangles[i].index[j]]*(1.f/32768)+localLight(x,y,z);
                else light=vertexLight(v,x,y,z);
#ifdef DC_VERTEX_PROBE
                ++rotations;
#endif
            }
            if (luminous) {
                buf[0][j]={q.x,q.y,q.z,0.25f,0.25f,1.3f};
                continue;
            }
            float u=(flags&UseYForU ? v.y : v.x)/64;
            float t=(flags&UseYForV ? v.y : v.z)/64;
            buf[0][j]={q.x,q.y,q.z,u,t,light};
        }
        unsigned masks[3];
        if (first) {
            masks[0]=savedMasks[0];
            masks[1]=savedMasks[1];
        }
        for (int j=first;j<3;++j) {
            const Corner &v=buf[0][j];
            masks[j]=(v.z<2) | ((v.x < -v.z)<<1) | ((v.x > v.z)<<2)
                | ((v.y < -0.75f*v.z)<<3) | ((v.y > 0.75f*v.z)<<4);
        }
        unsigned planes=masks[0]|masks[1]|masks[2];
        unsigned shared=masks[0]&masks[1]&masks[2];
        if (pendingPair) {
            // SameRGB also guarantees Reuse, hence saved A,C are still valid.
            pendingPair=false;
            // Keep the entire potential run in one 48-vertex transfer.
            if (indexed && !planes && batch.used+groupSize+2>VertexBatch::capacity)
                batch.flush();
            emitFan(batch,saved[0],middle,saved[1],planes ? nullptr : &buf[0][2],color);
            ++submitted;
            if (!planes) {
                // A third fan triangle may reuse A,D even though this
                // strip ends here. Both endpoints are inside all planes.
                saved[1]=buf[0][2];
                savedMasks[1]=0;
                if (indexed) stripLength=2;
                ++submitted;
                continue;
            }
        }
        // Reuse never crosses a culling group. Only delay ABC if the next
        // face shares its edge, projection, RGB and fits the triangle limit.
        unsigned nextFlags=0;
        if (!dcReferenceGeometry && i+1<count)
            nextFlags=indexed ? indexed->triangles[i+1].color() : mesh[i+1].color;
        if (nextFlags&Reuse) {
            saved[0]=buf[0][0];
            saved[1]=buf[0][2];
            savedMasks[0]=masks[0];
            savedMasks[1]=masks[2];
        }
        if (stripLength) {
            if (!planes && indexed->extendsStrip(i,stripLength)) {
                batch.vertices[batch.used-1].flags=PVR_CMD_VERTEX;
                emit(batch,buf[0][2],color,true);
                ++stripLength;
                ++submitted;
                continue;
            }
            stripLength=0;
        }
        if (strips && !planes && (nextFlags&SameRGB) && submitted+1<3600) {
            middle=buf[0][1];
            pendingPair=true;
            continue;
        }
        if (shared) continue;
        int n=3,src=0;
        for (int k=0;k<5 && n>=3;++k) {
            if (!(planes & (1u<<k))) continue;
            n=clip(buf[src],n,buf[1-src],k);
            src=1-src;
        }
        // Keep the emitted vertex stream below the 512 KiB PVR buffer.
        for (int j=2;j<n && submitted<3600;) {
            bool pair=strips && j+1<n && submitted+1<3600;
            emitFan(batch,buf[src][0],buf[src][j-1],buf[src][j],
                    pair ? &buf[src][j+1] : nullptr,color);
            submitted+=pair ? 2 : 1;
            j+=pair ? 2 : 1;
        }
    }
}

void DC_DrawArea(unsigned buttons, int stickX, int stickY, int left, int right) {
    unsigned hit=buttons & ~oldButtons;
    oldButtons=buttons;
    uint64_t now=timer_ms_gettime64();
    float dt=fminf(0.08f,float(now-lastTick)*0.001f);
    lastTick=now;
    if (((hit & CONT_START) || rooms::resetQueued) && rooms::doorCount) {
        if (rooms::reset()) {
            rooms::motion=rooms::Motion();
            eye={};
            yaw=pitch=0;
        }
    } else if (hit & CONT_START) {
        if (!mission || !second || loadArea(false)) {
            eye={};
            yaw=pitch=0;
            cargo=won=missing=false;
        } else missing=true;
    }
    if (abs(stickX)>18) yaw -= stickX*dt*0.0192f;
    if (abs(stickY)>18) pitch = fmaxf(-1.45f,fminf(1.45f,pitch-stickY*dt*0.015f));
    float c=cosf(yaw), s=sinf(yaw);
    float forward=!!(buttons&CONT_DPAD_UP)-!!(buttons&CONT_DPAD_DOWN);
    float side=!!(buttons&CONT_DPAD_RIGHT)-!!(buttons&CONT_DPAD_LEFT);
    float speed=dt*(forward && side ? 106.066f : 150.0f);
    float dx=speed*(forward*c + side*s), dy=speed*(forward*s - side*c);
    Point previousEye=eye;
    if (rooms::doorCount) {
        rooms::update(dx,dy,dt,hit&CONT_X,
                      hit&CONT_A,c,s,cosf(pitch),sinf(pitch));
    } else if (!mission) {
        eye.x+=dx;
        eye.y+=dy;
        eye.z+=(right-left)*dt*0.48f;
    } else if (!won) {
        route::move(second,eye.x,eye.y,dx,dy);
        auto action=route::action(second,cargo,eye.x,eye.y,hit&CONT_A);
        if (action==route::EnterBay || action==route::EnterHall) {
            if (!missing || (hit&CONT_A)) {
                float heading=yaw, lateral=eye.y;
                missing=!loadArea(!second);
                if (!missing) {
                    yaw=heading;
                    eye.x=second ? -60 : 570;
                    eye.y=lateral;
                    printf("[DC] route entered %s\n",second ? "bay" : "hall");
                }
            }
        } else {
            missing=false;
            if (action==route::Collect) {
                cargo=true;
                printf("[DC] cargo collected\n");
            } else if (action==route::Finish) {
                won=true;
                printf("[DC] delivery complete\n");
            }
        }
    }
    if (dummy::enabled) dummy::update(dt,hit&CONT_Y,cosf(yaw),sinf(yaw),cosf(pitch),sinf(pitch));
    if (rooms::doorCount) textures::update(eye.x-previousEye.x,eye.y-previousEye.y);
    pvr_poly_hdr_t *bound=rooms::doorCount ? textures::header(rooms::current) : &panelHeader;
    pvr_prim(bound,sizeof(*bound));
    dc::Camera camera(yaw,pitch);
    camera.load();
    VertexBatch batch;
    unsigned submitted=0,skipped=0;
    if (rooms::doorCount) {
        auto bind=[&](pvr_poly_hdr_t *header) {
            if (header==bound) return;
            batch.flush();
            bound=header;
            pvr_prim(bound,sizeof(*bound));
        };
        auto &here=rooms::slot(rooms::current);
        here.distant=false;
        drawMesh(camera,here.faces,here.size,here.boxes,-1,batch,submitted,skipped,
                     here.faces ? nullptr : &here.indexed);
        if (dummy::visible) {
            bind(&panelHeader);
            drawMesh(camera,dummy::actor.faces,dummy::actor.faceCount,dummy::actor.boxes,-1,batch,submitted,skipped);
        }
        bool drawn[portal::maxRooms]={};
        for (unsigned k=1;k<rooms::viewCount;++k) {
            unsigned id=rooms::views[k].room;
            if (drawn[id]) continue;
            drawn[id]=true;
            bind(textures::header(id));
            auto &next=rooms::slot(id);
            if (!dcReferenceGeometry && next.useDistant()) {
                auto farMesh=next.farMesh();
                drawMesh(camera,nullptr,next.farCount,next.farBoxes,id,batch,submitted,skipped,&farMesh);
            } else {
                drawMesh(camera,next.faces,next.size,next.boxes,id,batch,submitted,skipped,
                         next.faces ? nullptr : &next.indexed);
            }
        }
        for (unsigned i=0;i<rooms::doorCount;++i) {
            if (!rooms::panel[i]) continue;
            bind(&panelHeader);
            auto &d=rooms::doors[i];
            Point a={d.x,d.y0,d.z0},b={d.x,d.y1,d.z0};
            Point e={d.x,d.y1,d.z1},f={d.x,d.y0,d.z1};
            Triangle panel[2]={{{a,b,e},0xaa5522},{{a,e,f},0xaa5522}};
            visibility::Bounds box;
            prepareFaces(panel,2,&box);
            drawMesh(camera,panel,2,&box,-1,batch,submitted,skipped);
        }
    } else drawMesh(camera,mesh,count,bounds,-1,batch,submitted,skipped);
    batch.flush();
    if (report) {
        printf("[DC] area submitted: %u triangles\n",submitted);
        printf("[DC] area culled: %u of %u triangles before transform\n",skipped,unsigned(count));
        report = false;
    }
}

int DC_InitPVR() {
    static bool started=false;
    if (started) return 0;
    started=true;
    pvr_init_params_t params=pvr_default_params;
    params.opb_sizes[PVR_LIST_PT_POLY]=PVR_BINSIZE_16;  // grates of the maps
    params.opb_sizes[PVR_LIST_OP_MOD]=PVR_BINSIZE_16;   // shadows
    // Of the 3600 blocks for full tile lists that 3 would give, busy rooms took
    // 1000: the vertices get the memory of 1200. dc_world.cpp counts them.
    params.opb_overflow_count=2;
    params.vertex_buf_size=DC_VERTEX_MEMORY;
    int result=pvr_init(&params);
    if (!result) {
        // polygons of the test viewer ask for shadows on its calibration disc only
        FILE *test=fopen("/cd/target.flag","rb");
        modifierBins=test!=NULL;
        if (test) fclose(test);
        pvr_set_shadow_scale(true,0.5f);
    }
    return result;
}

void DC_DrawModifiers() {
    if (!modifierBins || !dummy::visible) return;
    // A closed, sheared prism around the shadow footprint on the test floor.
    // Avoid submitting an open volume when the near plane cuts the prism.
    dc::Camera camera(yaw,pitch);
    camera.load();
    Point screen[8];
    const auto &head=dummy::actor.rig.zones[target::Head];
    float lean=(head.lo.y+head.hi.y)*0.5f;
    for (unsigned i=0;i<8;++i) {
        float x=(i&1 ? 43 : 29)+(i&2 ? lean*0.5f : 0);
        float y=i&2 ? 40+lean : -7;
        float z=i&4 ? -45 : -51;
        Point q=camera.rotate(x-eye.x,y-eye.y,z-eye.z);
        if (q.z<2) return;
        screen[i]={320+320*q.x/q.z,240-320*q.y/q.z,1/q.z};
    }
    alignas(32) pvr_mod_hdr_t header;
    alignas(32) pvr_modifier_vol_t tri={};
    tri.flags=PVR_CMD_VERTEX_EOL;
    pvr_list_begin(PVR_LIST_OP_MOD);
    for (unsigned i=0;i<12;++i) {
        if (i==0 || i==11) {
            pvr_mod_compile(&header,PVR_LIST_OP_MOD,
                i==11 ? PVR_MODIFIER_INCLUDE_LAST_POLY : PVR_MODIFIER_OTHER_POLY,
                PVR_CULLING_NONE);
            pvr_prim(&header,sizeof(header));
        }
        const auto &face=target::boxFaces[i];
        Point a=screen[face[0]],b=screen[face[1]],c=screen[face[2]];
        tri.ax=a.x; tri.ay=a.y; tri.az=a.z;
        tri.bx=b.x; tri.by=b.y; tri.bz=b.z;
        tri.cx=c.x; tri.cy=c.y; tri.cz=c.z;
        pvr_prim(&tri,sizeof(tri));
    }
    pvr_list_finish();
    static bool reported=false;
    if (!reported) {
        printf("[target] opaque modifier submitted: 12 triangles\n");
        reported=true;
    }
}
