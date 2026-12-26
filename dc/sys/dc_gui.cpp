// Stream just the top-level PC menu layout and textures from the mounted PK4.
#include "sys/platform.h"
#include "framework/Common.h"
#include "framework/FileSystem.h"
#include "framework/File.h"
#include "idlib/LangDict.h"
#include "framework/CVarSystem.h"
#include "framework/Session_local.h"
#include "dc_gui.h"
#include <dc/pvr.h>
#include <cstdio>
#include <cstring>

void DC_SetSkill(int skill) {
    cvarSystem->SetCVarInteger("g_skill", skill);
}

void DC_SetPlayers(int num) {
    cvarSystem->SetCVarBool("g_coop", num > 1);
}

void DC_Command(const char *text) {
    cmdSystem->BufferCommandText(CMD_EXEC_APPEND, text);
}

bool DC_StartGame() {
    // the image creator names the first map if the disc does not hold all of them
    char first[128] = "";
    idFile *file = fileSystem->OpenFileRead("dcworld/start.txt", false);
    if (file) {
        first[Max(0, file->Read(first, sizeof(first) - 1))] = 0;
        fileSystem->CloseFile(file);
    }
    const char *maps[] = {first, "game/mars_city1", "game/demo_mars_city1"};
    for (int i = first[0] ? 0 : 1; i < 3; ++i) {
        if (fileSystem->ReadFile(va("maps/%s.dcw", maps[i]), NULL, NULL) > 0) {
            DC_Command(va("map %s\n", maps[i]));
            return true;
        }
    }
    return false;
}

void DC_RestartMap() {
    DC_Command(va("map %s\n", sessLocal.mapSpawnData.serverInfo.GetString("si_map")));
}

bool DC_ToggleInvertLook(bool toggle) {
    if (toggle) {
        const bool invert = !cvarSystem->GetCVarBool("joy_invertLook");
        cvarSystem->SetCVarBool("joy_invertLook", invert);
        cvarSystem->SetCVarInteger("m_invertLook", invert);
    }
    return cvarSystem->GetCVarBool("joy_invertLook");
}

bool DC_ReadLayout(MenuItem *items, int count) {
    const bool demo = !idStr::Icmp(cvarSystem->GetCVarString("fs_game"), "demo");
    idFile *file = fileSystem->OpenFileRead(demo ? "guis/demo_mainmenu.gui" : "guis/mainmenu.gui", false);
    if (!file) return false;
    char block[4096], line[256];
    int used = 0, bytes;
    MenuItem *current = nullptr;
    while ((bytes = file->Read(block, sizeof(block))) > 0) {
        for (int i = 0; i < bytes; ++i) {
            if (block[i] != '\n') {
                if (used < 255) line[used++] = block[i];
                continue;
            }
            line[used] = 0;
            used = 0;
            char *p = line + strspn(line, " \t");
            char key[64];
            if (!strncmp(p, "windowDef", 9)) {
                current = nullptr;
                if (sscanf(p,"windowDef %63s",key) == 1) {
                    for (int j = 0; j < count; ++j)
                        if (!strcmp(items[j].name,key)) current = &items[j];
                }
            } else if (current && !strncmp(p,"rect",4)) {
                sscanf(p,"rect %d , %d , %d , %d",&current->x,&current->y,&current->w,&current->h);
            } else if (current && sscanf(p,"text \"%63[^\"]\"",key) == 1) {
                idStr::Copynz(current->label, common->GetLanguageDict()->GetString(key), sizeof(current->label));
                current = nullptr;
            }
        }
    }
    fileSystem->CloseFile(file);
    for (int j = 0; j < count; ++j) {
        if (items[j].w <= 0 || items[j].h <= 0 || !items[j].label[0]) {
            printf("[DC] missing GUI item %s\n", items[j].name);
            return false;
        }
    }
    return true;
}

// The demo uses uncompressed BGR(A) TGAs. Keep just one row in system RAM.
bool DC_ReadTexture(const char *path, unsigned w, unsigned h, void *target) {
    idFile *file = fileSystem->OpenFileRead(path,false);
    if (!file) return false;
    unsigned char head[18], src[4096];
    alignas(32) unsigned short dst[1024];
    bool ok = file->Read(head,18) == 18 && !head[0] && !head[1] && head[2] == 2 &&
        (head[16] == 24 || head[16] == 32) && w <= 1024 && w % 16 == 0 &&
        w == unsigned(head[12]+256*head[13]) && h == unsigned(head[14]+256*head[15]);
    for (unsigned y = 0; ok && y < h; ++y) {
        const int stride = head[16]/8, bytes = w*stride;
        if (file->Read(src,bytes) != bytes) { ok = false; break; }
        for (unsigned x = 0; x < w; ++x) {
            const unsigned char *p = src + x*stride;
            dst[x] = ((stride == 4 ? p[3] : 255) >> 4 << 12) | ((p[2] >> 4) << 8)
                   | ((p[1] >> 4) << 4) | (p[0] >> 4);
        }
        unsigned row = (head[17] & 32) ? y : h-1-y;
        pvr_txr_load(dst, static_cast<unsigned short *>(target)+row*w, w*2);
    }
    fileSystem->CloseFile(file);
    return ok;
}
