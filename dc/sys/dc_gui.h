#pragma once
struct MenuItem {
    const char *name;
    int x, y, w, h;
    char label[32];
    explicit MenuItem(const char *n) : name(n), x(0), y(0), w(0), h(0), label{} {}
};
bool DC_ReadLayout(MenuItem *items, int count);
bool DC_ReadTexture(const char *path, unsigned w, unsigned h, void *target);
// engine/neo/framework/Session_menu.cpp
void DC_SetPaused(bool pause);
void DC_MenuSound(const char *name, int channel);
void DC_SetSkill(int skill);
void DC_SetPlayers(int num);       // 2: split screen
// first map with converted geometry, false: none on the disc
bool DC_StartGame();
void DC_RestartMap();
void DC_Command(const char *text);
bool DC_ToggleInvertLook(bool toggle);
