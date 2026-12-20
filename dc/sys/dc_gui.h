#pragma once
struct MenuItem {
    const char *name;
    int x, y, w, h;
    char label[32];
    explicit MenuItem(const char *n) : name(n), x(0), y(0), w(0), h(0), label{} {}
};
bool DC_ReadLayout(MenuItem *items, int count);
bool DC_ReadTexture(const char *path, unsigned w, unsigned h, void *target);
void DC_SetSkill(int skill);
