// Native Dreamcast frontend. Opaque strips go straight to the tile accelerator.
#include <dc/pvr.h>
#include <dc/maple.h>
#include <dc/maple/controller.h>
#include "dc_gui.h"
#include "dc_area.h"
#include "dc_bench.h"
#include "dc_world.h"
#include "dc_vmu.h"
#include "dc_input.h"
#include "dc_crash.h"
#include <arch/arch.h>
#include <cstring>
#include <cmath>
#include <cstdio>

bool DC_CoopGame();       // game/Player.cpp
void DC_JoinPartner(int player);
int DC_SegmentLoading();     // game/Segments_dc.cpp
#ifdef DC_TDM
void DC_TdmMenu(unsigned buttons);              // dc_menu_tdm.cpp
extern const char *const dc_tdmControls[13][2];
#endif

namespace {
enum Page { Home, Preview, Options, Controls, Difficulty, Unavailable, Credits, Exit, Area };
Page page = Home;
int selected, setting;
bool amber, paused;
float angle;
unsigned previous;
pvr_poly_hdr_t header;

// Five columns per glyph, low bit on top.
const unsigned char font[][5] = {
    {126,9,9,9,126},{127,73,73,73,54},{62,65,65,65,34},{127,65,65,34,28},
    {127,73,73,73,65},{127,9,9,9,1},{62,65,73,73,122},{127,8,8,8,127},
    {65,65,127,65,65},{32,64,65,63,1},{127,8,20,34,65},{127,64,64,64,64},
    {127,2,12,2,127},{127,4,8,16,127},{62,65,65,65,62},{127,9,9,9,6},
    {62,65,81,33,94},{127,9,25,41,70},{38,73,73,73,50},{1,1,127,1,1},
    {63,64,64,64,63},{31,32,64,32,31},{127,32,24,32,127},{99,20,8,20,99},
    {3,4,120,4,3},{97,81,73,69,67},{62,81,73,69,62},{0,66,127,64,0},
    {98,81,73,73,70},{34,65,73,73,54},{24,20,18,127,16},{39,69,69,69,57},
    {60,74,73,73,48},{1,113,9,5,3},{54,73,73,73,54},{6,73,73,41,30},
    // a to z
    {32,84,84,84,120},{127,72,68,68,56},{56,68,68,68,32},{56,68,68,72,127},
    {56,84,84,84,24},{8,126,9,1,2},{12,82,82,82,62},{127,8,4,4,120},
    {0,68,125,64,0},{32,64,68,61,0},{127,16,40,68,0},{0,65,127,64,0},
    {124,4,24,4,120},{124,8,4,4,120},{56,68,68,68,56},{124,20,20,20,8},
    {8,20,20,24,124},{124,8,4,4,8},{72,84,84,84,32},{4,63,68,64,32},
    {60,64,64,32,124},{28,32,64,32,28},{60,64,48,64,60},{68,40,16,40,68},
    {12,80,80,80,60},{68,100,84,76,68}
};
const unsigned white = 0xfff3f0e5, muted = 0xff94a6b0;
unsigned accent() { return amber ? 0xffffb938 : 0xffff5031; }

void vertex(float x, float y, float z, unsigned color, bool last = false) {
    pvr_vertex_t v = {};
    v.flags = last ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
    v.x = x; v.y = y; v.z = z; v.argb = color;
    pvr_prim(&v, sizeof(v));
}

void rect(int x, int y, int w, int h, unsigned color, float z = 2) {
    vertex(x,y,z,color); vertex(x+w,y,z,color);
    vertex(x,y+h,z,color); vertex(x+w,y+h,z,color,true);
}

float textZ = 3;
const char credit[] = "Dreamcast Port by Pascal Papara";
const char testers[] = "Tested by Carlos David Cuello";
const char testers2[] = "and Retro Gaming Systems";

void text(int x, int y, int scale, const char *s, unsigned color) {
    for (; *s; ++s, x += 6 * scale) {
        int i = *s >= 'A' && *s <= 'Z' ? *s - 'A' :
                *s >= '0' && *s <= '9' ? *s - '0' + 26 :
                *s >= 'a' && *s <= 'z' ? *s - 'a' + 36 : -1;
        if (i < 0) continue;
        for (int col = 0; col < 5; ++col) {
            for (int row = 0; row < 7;) {
                if (!(font[i][col] & (1 << row))) { ++row; continue; }
                int start = row++;
                while (font[i][col] & (1 << row)) ++row;
                rect(x+col*scale,y+start*scale,scale,(row-start)*scale,color,textZ);
            }
        }
    }
}

// Stacked faceted rings, perspective projected with reciprocal depth.
void reactor(bool fullscreen) {
    float center = fullscreen ? 320 : 466;
    float focal = fullscreen ? 465 : 330;
    for (int layer = -3; layer <= 3; ++layer) {
        float r = layer == 0 ? 0.72f : 1.0f - 0.055f * std::abs(layer);
        for (int i = 0; i < 12; ++i) {
            float a = angle + i * 0.523599f + layer * 0.11f;
            unsigned light = 30 + int(74 * (1 + cosf(a + 1.7f)));
            unsigned color = (layer % 2 == 0) ? accent() :
                0xff000000u | (light << 16) | ((light+9) << 8) | (light+16);
            for (int j = 0; j < 4; ++j) {
                float t = a + (j & 1) * 0.49f;
                float y = layer * 0.39f + (j < 2 ? -1 : 1) * (layer%2 ? 0.155f : 0.048f);
                float x = r*cosf(t), z = r*sinf(t);
                float inv = 1.0f / (3.8f + 0.94f*z + 0.34f*y);
                vertex(center+focal*x*inv,235+focal*(0.94f*y-0.34f*z)*inv,inv,color,j==3);
            }
        }
    }
}

void input(unsigned buttons) {
    unsigned pressed = buttons & ~previous;
    previous = buttons;
    if (!pressed) return;
    if (pressed & CONT_B) page = Home;
    else if (page == Home) {
        if (pressed & CONT_DPAD_UP) selected = (selected+2)%3;
        if (pressed & CONT_DPAD_DOWN) selected = (selected+1)%3;
        if (pressed & (CONT_A|CONT_START)) page = Page(selected+1);
    } else if (page == Options) {
        if (pressed & (CONT_DPAD_UP|CONT_DPAD_DOWN)) setting ^= 1;
        if (pressed & (CONT_A|CONT_DPAD_LEFT|CONT_DPAD_RIGHT)) {
            if (setting) paused = !paused;
            else amber = !amber;
        }
    } else if (page == Preview && (pressed & CONT_A)) paused = !paused;
    printf("[DC] menu page=%d item=%d amber=%d paused=%d\n",int(page),selected,amber,paused);
}

void row(int index, int active, const char *label) {
    int y = 201+index*51;
    if (index == active) {
        rect(48,y,fmaxf(260,strlen(label)*18+36),42,0xff29343c,2.2f);
        rect(48,y,5,42,accent(),2.5f);
    }
    text(68,y+11,3,label,index == active ? white : muted);
}
MenuItem items[] = {
    MenuItem("NewGameBtnText"), MenuItem("LoadBtnText"), MenuItem("MultiplayerBtnText"),
    MenuItem("OptionsBtnText"), MenuItem("CreditsBtnText"), MenuItem("ExitBtnText"),
    MenuItem("NGBtnText1"), MenuItem("NGBtnText2"), MenuItem("NGBtnText3")
};
struct Texture {
    pvr_poly_hdr_t poly;
    pvr_ptr_t data;
    void release() {
        if (data) pvr_mem_free(data);
        data = nullptr;
    }
    bool load(const char *path, int w, int h, bool alpha, bool additive = false) {
        pvr_ptr_t mem = pvr_mem_malloc(w*h*2);
        if (!mem) return false;
        if (!DC_ReadTexture(path,w,h,mem)) {
            pvr_mem_free(mem);
            printf("[DC] cannot load %s\n",path);
            return false;
        }
        pvr_poly_cxt_t c;
        pvr_poly_cxt_txr(&c, alpha ? PVR_LIST_TR_POLY : PVR_LIST_OP_POLY,
            PVR_TXRFMT_ARGB4444 | PVR_TXRFMT_NONTWIDDLED, w,h,mem,PVR_FILTER_BILINEAR);
        c.gen.culling = PVR_CULLING_NONE;
        // The highlight is an additive layer with opaque black in its center.
        if (additive) c.blend.dst = PVR_BLEND_ONE;
        pvr_poly_compile(&poly,&c);
        data = mem;
        return true;
    }
    void draw(float x, float y, float w, float h, float z) {
        pvr_prim(&poly,sizeof(poly));
        for (int i=0; i<4; ++i) {
            pvr_vertex_t v = {};
            v.flags = i==3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
            v.u = i&1; v.v = i>>1;
            v.x = x+w*v.u; v.y = y+h*v.v; v.z = z;
            v.argb = 0xffffffff;
            pvr_prim(&v,sizeof(v));
        }
    }
};
Texture stars, planet, halo, logo;
bool pc;
bool switchFailed;
int skill = 1;
const char *savedGame;     // on the memory card, for LOAD GAME

void globe() {
    pvr_prim(&planet.poly,sizeof(planet.poly));
    for (int j=0; j<18; ++j) {
        for (int i=0; i<=32; ++i) {
            float a = (i-16)*0.09817477f;
            for (int k=0; k<2; ++k) {
                float b = (j+k-9)*0.17453293f;
                float x = sinf(a)*cosf(b), y = sinf(b), z = cosf(a)*cosf(b);
                float light = fmaxf(0,-0.83f*y-0.18f*x+0.34f*z);
                unsigned l = 28+unsigned(224*light);
                pvr_vertex_t v = {};
                v.flags = i==32 && k ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
                v.x = 320+170*x; v.y = 243+170*y; v.z = 0.3f+0.1f*z;
                v.u = 0.5f+a/6.283185f+angle/6.283185f;
                v.v = (j+k)/18.0f;
                v.argb = 0xff000000 | (l<<16) | (l<<8) | l;
                pvr_prim(&v,sizeof(v));
            }
        }
    }
}

// for the pages about the controls
const char *const lines[] = {
        "STICK       LOOK", "Y A X B     MOVE", "Y TWICE     RUN", "R           FIRE  USE", "L           JUMP",
        "UP          FLASHLIGHT", "DOWN        CROUCH", "LEFT        RELOAD", "RIGHT       NEXT WEAPON",
        "L   UP      PDA", "L   DOWN    ZOOM", "L   LEFT    LAST WEAPON", "L   RIGHT   FISTS"
};
const char *const keys[] = {
        "MOUSE       LOOK", "W A S D     MOVE", "SHIFT       RUN", "LEFT        FIRE  USE", "RIGHT       JUMP",
        "WHEEL       WEAPON", "MIDDLE  Z   ZOOM", "SPACE       JUMP", "C           CROUCH",
#ifdef DC_TDM
        "RIGHT  F    USE", "Q E         LEAN", "TAB         OBJECTIVES", "0 TO 9      WEAPONS"
#else
        "F           FLASHLIGHT", "R           RELOAD", "TAB         PDA", "0 TO 9      WEAPONS"
#endif
};

enum { O_CONTROLS, O_INVERT, O_STICK, O_KEYS, O_SPEED, O_RUMBLE, O_COLOR, optionItems };
bool keyboardPage;

void pcInput(unsigned buttons) {
    unsigned hit = buttons & ~previous;
    previous = buttons;
    if (!hit) return;
    DC_MenuSound("guisounds_menuclickup", 1);
    if (page == Options && (hit & CONT_B)) DC_StoreSettings();
    if (page == Controls) {
        if (hit & (CONT_B|CONT_START)) page = Options;
        else if (hit & CONT_A) keyboardPage = !keyboardPage;
        return;
    }
    if (hit & CONT_B) {
        if (page == Area) DC_CloseArea();
        page = Home;
    }
    else if (page == Home) {
        if (hit & CONT_DPAD_LEFT) selected = (selected+5)%6;
        if (hit & CONT_DPAD_RIGHT) selected = (selected+1)%6;
        if (hit & (CONT_DPAD_UP|CONT_DPAD_DOWN)) selected = (selected+3)%6;
        if (hit & (CONT_A|CONT_START)) {
#ifdef DC_TDM
            const Page actions[] = {Difficulty,Unavailable,Unavailable,Options,Credits,Exit};
#else
            const Page actions[] = {Difficulty,Unavailable,Difficulty,Options,Credits,Exit};
#endif
            page = actions[selected];
            if (selected == 1) savedGame = DC_SavedGame();
        }
    } else if (page == Difficulty) {
        if (hit & CONT_DPAD_UP) skill = (skill+2)%3;
        if (hit & CONT_DPAD_DOWN) skill = (skill+1)%3;
        if (hit & (CONT_A|CONT_START)) { switchFailed=false; DC_SetSkill(skill); DC_SetPlayers(selected == 2 ? 2 : 1); page = DC_StartGame() ? Home : DC_OpenArea() ? Area : Unavailable; }
    } else if (page == Area && !DC_IsRoute() && (hit & CONT_A)) {
        switchFailed = !DC_SwitchArea();
    } else if (page == Options) {
        if (hit & CONT_DPAD_UP) setting = (setting+optionItems-1)%optionItems;
        if (hit & CONT_DPAD_DOWN) setting = (setting+1)%optionItems;
        if (setting == O_CONTROLS) {
            if (hit & CONT_A) { page = Controls; keyboardPage = false; }
        } else if (hit & (CONT_A|CONT_DPAD_LEFT|CONT_DPAD_RIGHT)) {
            const int step = hit & CONT_DPAD_LEFT ? -1 : 1;
            if (setting == O_INVERT) DC_ToggleInvertLook(true);
            else if (setting == O_STICK) DC_StickSpeed(step);
            else if (setting == O_KEYS) DC_ToggleKeyboardMouse(true);
            else if (setting == O_SPEED) DC_MouseSpeed(step);
            else if (setting == O_RUMBLE) DC_ToggleRumble(true);
            else amber = !amber;
        }
    } else if (page == Unavailable && selected == 1 && savedGame && (hit & CONT_A)) {
        page = Home;
        DC_LoadGame();
    } else if (page == Exit && (hit & CONT_A)) {
        arch_exit();
    } else if (page != Area && (hit & CONT_A)) page = Home;
    printf("[DC] PC menu page=%d item=%d skill=%d paused=%d\n",int(page),selected,skill,paused);
}

void pcDraw() {
    stars.draw(0,0,640,480,0.1f);
    globe();
    pvr_prim(&header,sizeof(header));
    unsigned focus = amber ? 0xffffb938 : 0xff9eddf8;
    rect(0,0,640,6,0xff293a49);
    rect(0,411,640,69,0xff101924);
    rect(0,410,640,2,focus,2.5f);
    for (int i=0; i<6; ++i) {
        const MenuItem &m = items[i];
        rect(m.x,m.y,m.w,m.h,selected==i ? 0xff345a71 : 0xff1a2935,2.2f);
        text(m.x+(m.w-int(strlen(m.label))*12)/2,m.y+3,2,m.label,selected==i ? white : 0xff8caabf);
    }
    if (page == Home) {
        dcPad_t pad;
        DC_MenuState(pad);
        text(24,20,2,pad.connected ? "D PAD OR STICK  MOVE     A  SELECT" : "CONNECT CONTROLLER",pad.connected ? muted : 0xffff5031);
        text((640-int(sizeof(credit)-1)*12)/2,346,2,credit,white);
        text((640-int(sizeof(testers)-1)*12)/2,368,2,testers,muted);
        text((640-int(sizeof(testers2)-1)*12)/2,388,2,testers2,muted);
    } else if (page == Controls) {
        rect(30,60,580,340,0xff101924);
        rect(30,60,580,3,focus,2.5f);
        for (int i=0; i<13; ++i) text(55,78+i*22,2,(keyboardPage ? keys : lines)[i],white);
        text(55,374,2,keyboardPage ? "A  CONTROLLER" : "A  KEYBOARD AND MOUSE",muted);
        text(445,374,2,"B  BACK",muted);
    } else {
        rect(30,125,580,230,0xff101924);
        rect(30,125,580,3,focus,2.5f);
        text(55,149,3,items[selected].label,focus);
        if (page == Difficulty) {
            for (int i=0;i<3;++i) row(i,skill,items[6+i].label);
            if (selected == 2) {
                const char *line = DC_NumControllers() > 1 ? "2 PLAYERS" : "CONNECT CONTROLLER 2";
                text(585-12*(int)strlen(line),153,2,line,DC_NumControllers() > 1 ? muted : 0xffff5031);
            }
        } else if (page == Options) {
            char speed[24], stick[24];
            sprintf(speed,"MOUSE SPEED  %d",DC_MouseSpeed(0));
            sprintf(stick,"STICK SPEED  %d",DC_StickSpeed(0));
            const char *const labels[optionItems] = {"CONTROLS", DC_ToggleInvertLook(false) ? "INVERT LOOK  ON" : "INVERT LOOK  OFF",
                stick, DC_ToggleKeyboardMouse(false) ? "KEYBOARD MOUSE  ON" : "KEYBOARD MOUSE  OFF", speed,
                DC_ToggleRumble(false) ? "JUMP PACK  ON" : "JUMP PACK  OFF", amber ? "COLOR  AMBER" : "COLOR  BLUE"};
            for (int i=0; i<optionItems; ++i) {
                if (i == setting) rect(48,180+i*23,320,22,0xff345a71,2.2f);
                text(60,184+i*23,2,labels[i],i == setting ? white : muted);
            }
        } else if (page == Credits) {
            text(55,194,2,credit,white);
            text(55,216,2,testers,white);
            text(55,234,2,testers2,white);
            text(55,260,2,"ID SOFTWARE     DHEWM3",muted);
            text(55,282,2,"KALLISTIOS",muted);
        } else if (page == Exit) text(55,218,2,"A  CONFIRM EXIT",white);
        else text(55,218,2,selected==0 ? "AREA FILE MISSING OR INVALID" :
            selected==1 ? savedGame ? savedGame : "NO SAVED GAMES" : "SINGLE PLAYER BUILD",white);
        if (page == Unavailable && selected == 1 && savedGame) text(55,322,2,"A  LOAD",muted);
        text(445,322,2,"B  BACK",muted);
    }
    pvr_list_finish();
    pvr_list_begin(PVR_LIST_TR_POLY);
    halo.draw(133,57,373,373,0.5f);
    if (page == Home) logo.draw(212,155,256,128,0.7f);
}
}

// Pause menu in front of the running map
namespace {
enum { P_CONTINUE,
#ifdef DC_TDM
    P_OBJECTIVES,
#endif
    P_PARTNER, P_SAVE, P_LOAD, P_CONTROLS, P_INVERT, P_STICK, P_KEYS, P_SPEED, P_RUMBLE, P_RESTART, P_MENU, pauseItems };
int pauseItem;
int pauseControls;     // 1 controller, 2 keyboard and mouse
int saving;            // frames since SAVE GAME, 0: not saving
const char *question;  // LOAD GAME: what is on the card

void pauseInput(unsigned buttons) {
    unsigned hit = buttons & ~previous;
    previous = buttons;
    if (hit) DC_MenuSound("guisounds_menuclickup", 1);
    if (saving) {
        // the text has to be on the screen before everything stops
        if (++saving == 5) DC_SaveGame();
        if (saving > 5 && DC_SaveResult() && hit) saving = 0;
        return;
    }
    if (question) {
        if ((hit & CONT_A) && question[0]) {
            DC_SetPaused(false);
            DC_LoadGame();
        }
        if (hit) question = nullptr;
        return;
    }
    if (pauseControls) {
        if (hit & (CONT_B|CONT_START)) pauseControls = 0;
        else if (hit & CONT_A) pauseControls = (pauseControls+1)%3;
        return;
    }
    if (hit & (CONT_DPAD_UP|CONT_DPAD_DOWN)) {
        const int step = hit & CONT_DPAD_UP ? pauseItems-1 : 1;
        do pauseItem = (pauseItem+step)%pauseItems;
        while (pauseItem == P_PARTNER && !DC_CoopGame());
    }
    if ((hit & (CONT_DPAD_LEFT|CONT_DPAD_RIGHT)) && pauseItem >= P_INVERT && pauseItem <= P_RUMBLE) {
        const int step = hit & CONT_DPAD_LEFT ? -1 : 1;
        if (pauseItem == P_INVERT) DC_ToggleInvertLook(true);
        else if (pauseItem == P_STICK) DC_StickSpeed(step);
        else if (pauseItem == P_KEYS) DC_ToggleKeyboardMouse(true);
        else if (pauseItem == P_SPEED) DC_MouseSpeed(step);
        else DC_ToggleRumble(true);
    }
    if (hit & (CONT_B|CONT_START)) DC_SetPaused(false);
    else if (hit & CONT_A) {
        if (pauseItem == P_SAVE) saving = 1;
        else if (pauseItem == P_LOAD) {
            question = DC_SavedGame();
            if (!question) question = "";
        }
        else if (pauseItem == P_CONTROLS) pauseControls = 1;
        else if (pauseItem == P_INVERT) DC_ToggleInvertLook(true);
        else if (pauseItem == P_STICK) DC_StickSpeed(1);
        else if (pauseItem == P_KEYS) DC_ToggleKeyboardMouse(true);
        else if (pauseItem == P_SPEED) DC_MouseSpeed(1);
        else if (pauseItem == P_RUMBLE) DC_ToggleRumble(true);
        else {
            DC_SetPaused(false);
#ifdef DC_TDM
            if (pauseItem == P_OBJECTIVES) DC_TapObjectives();
#endif
            if (pauseItem == P_PARTNER) DC_JoinPartner(DC_MenuPlayer(CONT_A));
            if (pauseItem == P_RESTART) DC_RestartMap();
            if (pauseItem == P_MENU) DC_Command("disconnect\n");
        }
    }
}

void pauseDraw() {
    const float back = DC_WORLD_DEPTH*100, front = DC_WORLD_DEPTH*101, top = DC_WORLD_DEPTH*102;     // nearer than the world
    pvr_prim(&header,sizeof(header));
    if (saving || question) {
        const char *result = saving > 5 ? DC_SaveResult() : nullptr;
        const char *line = question ? question[0] ? "LOAD THIS GAME" : "NO SAVED GAMES" : result ? result : "SAVING";
        const char *below = question ? question : result ? "" : "DO NOT REMOVE THE CARD";
        rect(100,180,440,120,0xff101924,back);
        rect(100,180,440,3,0xff9eddf8,front);
        textZ = top;
        text(120,200,2,line,0xff9eddf8);
        text(120,230,2,below,white);
        text(120,268,2,question && question[0] ? "A  LOAD     B  BACK" : question || result ? "A  OK" : "",muted);
        textZ = 3;
        return;
    }
    const int count = DC_CoopGame() ? pauseItems : pauseItems-1, pauseStep = count > 11 ? 28 : count > 10 ? 31 : 34;
    rect(150,44,340,58+pauseStep*count,0xff101924,back);
    rect(150,44,340,3,0xff9eddf8,front);
    textZ = top;
#ifdef DC_TDM
    if (pauseControls == 1) {
        for (int i=0; i<13 && dc_tdmControls[i][0]; ++i) {
            text(162,66+i*21,2,dc_tdmControls[i][0],0xff9eddf8);
            text(162+12*14,66+i*21,1,dc_tdmControls[i][1],white);
        }
    } else
#endif
    if (pauseControls) {
        for (int i=0; i<13; ++i) {
            text(168,66+i*21,2,(pauseControls == 1 ? lines : keys)[i],white);
        }
    } else {
        char speed[24], stick[24];
        sprintf(speed,"MOUSE SPEED  %d",DC_MouseSpeed(0));
        sprintf(stick,"STICK SPEED  %d",DC_StickSpeed(0));
        const char *labels[] = {"CONTINUE",
#ifdef DC_TDM
            "OBJECTIVES",
#endif
            "GO TO PARTNER",
            "SAVE GAME", "LOAD GAME", "CONTROLS", DC_ToggleInvertLook(false) ? "INVERT LOOK  ON" : "INVERT LOOK  OFF",
            stick, DC_ToggleKeyboardMouse(false) ? "KEYBOARD MOUSE  ON" : "KEYBOARD MOUSE  OFF", speed,
            DC_ToggleRumble(false) ? "JUMP PACK  ON" : "JUMP PACK  OFF",
            "RESTART MAP", "MAIN MENU"};
        text(170,60,3,"PAUSE",0xff9eddf8);
        for (int i=0, y=94; i<pauseItems; ++i) {
            if (i == P_PARTNER && !DC_CoopGame()) continue;
            if (i == pauseItem) rect(160,y,320,pauseStep-3,0xff345a71,front);
            text(176,y+(pauseStep-17)/2,2,labels[i],i == pauseItem ? white : muted);
            y += pauseStep;
        }
    }
    textZ = 3;
}

// the next part of the map comes from the disc (game/Segments_dc.cpp)
bool loadingScene;      // between two parts of a cutscene: nothing of the place in between
void loadingDraw() {
    pvr_prim(&header,sizeof(header));
    if (loadingScene) rect(0,0,640,480,0xff000000,DC_WORLD_DEPTH*100);
    rect(244,222,152,34,0xff101924,DC_WORLD_DEPTH*101);
    textZ = DC_WORLD_DEPTH*102;
    text(257,229,3,"LOADING",0xff9eddf8);
    textZ = 3;
}
}

void DC_PlayerStatus(int num, int status[4]);   // game/Player.cpp

// Two players: the line between them and what the HUD does not say
void DC_SplitStatus() {
    pvr_prim(&header,sizeof(header));
    const float back = DC_WORLD_DEPTH*95, front = DC_WORLD_DEPTH*96;
    rect(0,238,640,4,0xff101924,back);
    textZ = front;
    int s[2][4];
    for (int i=0; i<2; ++i) DC_PlayerStatus(i,s[i]);
    for (int i=0; i<2; ++i) {
        const int y = i*240;
        char line[32];
        if (!DC_PadConnected(i)) {
            snprintf(line,sizeof(line),"CONNECT CONTROLLER %d",i+1);
            text(320-6*(int)strlen(line),y+40,2,line,0xff9eddf8);
        }
        if (s[i][0] <= 0) {
            static const char *const hint[] = { "YOU ARE DOWN", "RIGHT TRIGGER - BACK TO YOUR PARTNER" };
            for (int k=0; k<(s[i^1][0] > 0 ? 2 : 1); ++k) text(320-6*(int)strlen(hint[k]),y+100+k*20,2,hint[k],0xffd8e8f0);
        }
    }
    textZ = 3;
}

bool DC_BenchScene(int scene) {
    if (page == Area) DC_CloseArea();
    page=Home;
    if (scene==0) return true;
    if (!DC_OpenArea()) return false;
    page=Area;
    return scene==1 || DC_SwitchArea();
}

void DC_MenuFrame() {
    static bool started = false;
    if (!started) {
        static bool vmu = false;
        if (!vmu) DC_VmuInit();
        vmu = true;
        if (DC_InitPVR() < 0) {
            printf("[DC] PVR initialization failed\n");
            return;
        }
        pvr_poly_cxt_t ctx;
        pvr_poly_cxt_col(&ctx,PVR_LIST_OP_POLY);
        ctx.gen.culling = PVR_CULLING_NONE;
        pvr_poly_compile(&header,&ctx);
        pvr_set_bg_color(0.035f,0.055f,0.075f);
#ifndef DC_TDM
        if (!DC_ReadLayout(items,9)) {
            // another menu script than expected: own positions, English texts
            static const char *labels[] = {"NEW GAME","LOAD GAME","MULTIPLAYER","OPTIONS","CREDITS","EXIT",
                                           "RECRUIT","MARINE","VETERAN"};
            for (int i=0; i<9; ++i) {
                items[i].x = 23+i%3*201; items[i].y = 422+i/3*26; items[i].w = 192; items[i].h = 20;
                strcpy(items[i].label,labels[i]);
            }
        }
        pc = stars.load("guis/assets/mainmenu/stars.tga",256,256,false)
            && planet.load("models/wipes/hst_mars.tga",1024,512,false)
            && halo.load("guis/assets/mainmenu/marshighlight.tga",256,256,true,true)
            && logo.load("guis/assets/mainmenu/doom3.tga",256,128,true);
        if (!pc) {
            stars.release();
            planet.release();
            halo.release();
            logo.release();
        }
        printf("[DC] %s menu ready, %lu VRAM bytes free\n",pc ? "PC" : "native", (unsigned long)pvr_mem_available());
        if (!DC_WorldActive()) DC_MenuSound("guisounds_menu", 2);
#endif
        started = true;
    }
    static bool inWorld = false;
    if (DC_WorldActive()) {
        if (!inWorld) {
            // the last menu frame has to leave the PVR before its textures go
            if (page == Area) DC_CloseArea();
            page = Home;
            pvr_wait_render_done();
            stars.release();
            planet.release();
            halo.release();
            logo.release();
            inWorld = true;
        }
        if (dc_paused) {
            dcPad_t pad;
            DC_MenuState(pad);
            pauseInput(pad.buttons);
        } else {
            previous = ~0u;     // a button has to be released before the menu takes it
            pauseItem = 0;
            saving = 0;
            question = nullptr;
            DC_StoreSettings();
        }
        const int loading = DC_SegmentLoading();
        loadingScene = loading == 2;
        DC_WorldFrame(dc_paused ? pauseDraw : loading ? loadingDraw : nullptr);
        return;
    }
    if (inWorld) {
        // back to the menu: load its textures again
        pvr_wait_render_done();
        DC_WorldRelease();
        inWorld = started = false;
        DC_SetPaused(false);
        previous = ~0u;
        return;
    }
    dcPad_t pad;
    DC_MenuState(pad);
#ifdef DC_TDM
    DC_TdmMenu(pad.buttons);
    return;
#endif
    (pc ? pcInput : input)(pad.buttons);
    if (!paused) angle = fmodf(angle+(pc ? 0.0007f : 0.013f),6.283185f);
    if (page == Preview) angle += pad.x * 0.0007f;
    DC_WaitGraphics();
    pvr_set_presort_mode(false);
    DC_BenchDraw();
    pvr_scene_begin();
    pvr_list_begin(PVR_LIST_OP_POLY);
    if (page == Area) {
        DC_DrawArea(pad.buttons, pad.x, pad.y, pad.left, pad.right);
        pvr_prim(&header,sizeof(header));
        rect(10,443,620,28,0xff101924);
        text(20,450,2,DC_IsRoute() ? DC_RoutePrompt() : switchFailed ? "AREA UNAVAILABLE    B  MENU" :
             DC_SecondArea() ? "02    A  HALL    START  RESET    B  MENU" :
                               "01    A  BAY     START  RESET    B  MENU",white);
        pvr_list_finish();
        DC_DrawModifiers();
        pvr_scene_finish();
        return;
    }
    if (pc) {
        pcDraw();
        pvr_list_finish();
        pvr_scene_finish();
        return;
    }
    pvr_prim(&header,sizeof(header));
    reactor(page == Preview);
    rect(48,67,544,2,0xff41505a);
    rect(48,396,544,2,0xff41505a);
    text(48,40,2,"DREAMCAST",accent());
    text(452,40,2,"POWERVR 2",muted);
    if (page == Home) {
        text(48,101,8,"DOOM",white);
        text(254,101,8,"3",accent());
        row(0,selected,"3D PREVIEW");
        row(1,selected,"OPTIONS");
        row(2,selected,"CONTROLS");
    } else if (page == Options) {
        text(48,109,5,"OPTIONS",white);
        row(0,setting,amber ? "COLOR  AMBER" : "COLOR  RED");
        row(1,setting,paused ? "ROTATION OFF" : "ROTATION ON");
    } else if (page == Controls) {
        text(48,109,5,"CONTROLS",white);
        text(48,206,2,"D PAD    NAVIGATE",white);
        text(48,243,2,"A        SELECT",white);
        text(48,280,2,"B        BACK",white);
        text(48,317,2,"STICK    ROTATE IN 3D",white);
    }
    text(48,420,2,!pad.connected ? "CONNECT CONTROLLER" :
         page == Home ? "D PAD  MOVE     A  SELECT" :
         page == Preview ? "STICK  ROTATE    A  PAUSE    B  BACK" :
         page == Options ? "A  CHANGE    B  BACK" : "B  BACK",muted);
    pvr_list_finish();
    pvr_scene_finish();
}
