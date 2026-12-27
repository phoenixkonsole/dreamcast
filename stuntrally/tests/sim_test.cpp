/* Drives cars on a flat field: speed, braking, standing still. sim_test FOLDER CAR... (c) 2026 Pascal Papara, GPL v3 */
#include "sim.h"
#include "configfile.h"
#include <chrono>
#include <cstring>
int main(int n, char **a) {
    std::string dir = std::string(a[1]) + "/"; GAME game; if (!game.LoadAll(dir)) return puts("no tyres"), 1;
    static struct { uint32_t n; float cell, x, y, z, scale, lift; uint32_t pad; int16_t h[513 * 513]; uint8_t s[513 * 513]; } g = {513, 8, -2048, -2048, 0, .01f, 0, 0, {}, {}}; memset(g.s, RK_ROAD, sizeof g.s);
    rkWorld w; rk_world_use(&w, &g, nullptr, nullptr); Scene sc; COLLISION_WORLD cw; cw.w = &w; cw.scene = &sc; cw.surfaces = &game.surfaces; SETTINGS set; FluidsXml fl; int bad = 0;
    int id = game.surf_map["Asphalt"] - 1; if (id < 0) id = 0; sc.td.layerRoad.push_back({0, id}); sc.td.layersAll.push_back({0, id}); sc.td.layers.push_back(0);
    int hz = getenv("HZ") ? atoi(getenv("HZ")) : 120; if (getenv("ITER")) set.dyn_iter = atoi(getenv("ITER"));
    for (int i = 2; i < n; i++) {
        CARDYNAMICS cd; float at[3] = {-1900, 0, .7f}, rot[4] = {0, 0, 0, 1}; if (!sim_car(cd, game, dir + a[i], set, sc, fl, cw, at, rot)) { printf("%s: cannot load\n", a[i]); bad = 1; continue; }
        auto t0 = std::chrono::steady_clock::now(); float t = 0, t100 = 0, top = 0, dt = 1.f / hz, creep; int steps = 0;
        auto run = [&](float s, float gas, float brake, float steer) { for (float e = t + s; t < e; t += dt) { cd.SetThrottle(gas); cd.SetBrake(brake); cd.SetSteering(steer, 1); sim_step(cd, cw, dt); cd.Update(); steps++; if (!t100 && cd.GetSpeed() > 27.78f) t100 = t - 2; top = fmaxf(top, cd.GetSpeed()); } };
        run(2, 0, 0, 0); creep = cd.GetSpeed(); float z = cd.GetPosition()[2]; run(25, 1, 0, 0); float v = cd.GetSpeed(), yaw = cd.GetPosition()[1]; float x = cd.GetPosition()[0]; run(8, 0, 1, 0); float stop = cd.GetPosition()[0] - x, left = cd.GetSpeed(); run(3, .6f, 0, 0); run(3, .5f, 0, .5f);
        double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); auto up = cd.GetDownVector();
        printf("%-7s creep %.3f z %.2f  0-100 %.1f s  27 s: %.0f km/h  off line %.1f m  brake %.0f m, then %.2f m/s  curve %.1f deg/s  up %.2f  %.2f us/step\n", a[i], creep, z, t100, v * 3.6f, yaw, stop, left, cd.GetAngularVelocity()[2] * 57.3f, -up[2], ms * 1000 / steps);
        if (!(v > 15) || !(creep < 1) || !(-up[2] > .7f)) bad = 1;
    }
    return bad;
}
