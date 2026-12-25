/* A lit, textured cube over a chequered floor, in an ordinary window: the 3D sample of the SDK */
#include <stdio.h>
#include <math.h>
#include <qrx/qgl.h>

static const float v[8][3] = { {-1,-1,-1}, {1,-1,-1}, {1,1,-1}, {-1,1,-1}, {-1,-1,1}, {1,-1,1}, {1,1,1}, {-1,1,1} };
static const unsigned char f[6][4] = { {4,5,6,7}, {1,0,3,2}, {5,1,2,6}, {0,4,7,3}, {7,6,2,3}, {0,1,5,4} };
static const float n[6][3] = { {0,0,1}, {0,0,-1}, {1,0,0}, {-1,0,0}, {0,1,0}, {0,-1,0} };
static const float col[6][3] = { {1,.62f,.04f}, {.23f,.51f,.96f}, {.06f,.73f,.5f}, {.85f,.27f,.94f}, {.95f,.95f,1}, {.94f,.27f,.27f} };

int main(int argc, char **argv)
{
    static unsigned short tex[64 * 64];
    static const float light[4] = { .4f, .8f, 1, 0 }, amb[4] = { .25f, .25f, .3f, 1 };
    const int W = 320, H = 240;
    QWin *w = qwin_open(-1, -1, W, H, "Cube 3D", 0);
    GLuint t;
    unsigned t0 = qrx_ms(), fr = 0, ft = t0;
    int x, y, spin = 1;
    if (!w || !qglOpen(w, W, H)) { printf("no video memory for 3D\n"); return 20; }
    w->icon = 0xF59E0B;
    for (y = 0; y < 64; y++) for (x = 0; x < 64; x++) tex[y * 64 + x] = x < 3 || y < 3 || x > 60 || y > 60 ? 0x4208 : ((x ^ y) & 16) ? 0xFFFF : 0xC618;
    glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, 64, 64, 0, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, tex);
    glClearColor(.04f, .06f, .13f, 1);
    glEnable(GL_DEPTH_TEST); glEnable(GL_CULL_FACE); glEnable(GL_LIGHT0);
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, amb);
    glEnable(GL_COLOR_MATERIAL);
    glMatrixMode(GL_PROJECTION); glLoadIdentity(); gluPerspective(45, (float)W / H, .5f, 40);
    while (!qrx_broken()) {
        QEvent e;
        float a = (qrx_ms() - t0) * .05f;
        while (qwin_event(w, &e, 0)) { if (e.type == QEV_CLOSE || (e.type == QEV_KDOWN && e.ch == 27)) goto out; if (e.type == QEV_KDOWN && e.ch == ' ') spin = !spin; }
        if (!spin) a = 30;
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glMatrixMode(GL_MODELVIEW); glLoadIdentity();
        gluLookAt(0, 1.6f, 6, 0, 0, 0, 0, 1, 0);
        glLightfv(GL_LIGHT0, GL_POSITION, light);
        glDisable(GL_LIGHTING); glDisable(GL_TEXTURE_2D);
        glBegin(GL_QUADS);
        for (y = -4; y < 4; y++) for (x = -4; x < 4; x++) {
            if ((x ^ y) & 1) glColor3f(.12f, .16f, .28f); else glColor3f(.07f, .10f, .18f);
            glVertex3f(x, -1.8f, y + 1); glVertex3f(x + 1, -1.8f, y + 1); glVertex3f(x + 1, -1.8f, y); glVertex3f(x, -1.8f, y);
        }
        glEnd();
        glEnable(GL_LIGHTING); glEnable(GL_TEXTURE_2D);
        glRotatef(a, 0, 1, 0); glRotatef(a * .7f, 1, 0, 0);
        glBegin(GL_QUADS);
        for (y = 0; y < 6; y++) {
            glNormal3fv(n[y]); glColor3fv(col[y]);
            glTexCoord2f(0, 1); glVertex3fv(v[f[y][0]]); glTexCoord2f(1, 1); glVertex3fv(v[f[y][1]]);
            glTexCoord2f(1, 0); glVertex3fv(v[f[y][2]]); glTexCoord2f(0, 0); glVertex3fv(v[f[y][3]]);
        }
        glEnd();
        qglSwap();
        if (++fr == 120) { unsigned now = qrx_ms(); char s[40]; snprintf(s, sizeof s, "Cube 3D - %u fps", 120000 / (now - ft)); qwin_title(w, s); qrx_log("%s", s); fr = 0; ft = now; }
    }
out:
    glDeleteTextures(1, &t);
    qglClose();
    qwin_close(w);
    return 0;
}
