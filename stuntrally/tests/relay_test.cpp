// Is every part of a track to be driven? The car starts at each place of the ghost as fast as that was and has to stay on its way. A few manners of driving may try.
// (c) 2026 Pascal Papara, GPL v3
#define main game_test_main
#include "game_test.cpp"
#undef main
extern float game_relay(int from, float seconds);
int main(int argc, char **argv) {
    if (argc < 5 || chdir(argv[1])) return 2;
    test_folder = "."; int t = atoi(argv[2]); if (game_init()) return 1;
    char b[32]; snprintf(b, sizeof b, "T%02d.TRK", t); unsigned char *f = (unsigned char *)rk_load(b, NULL, 1); const TrackHead *h = trk = (const TrackHead *)f; rk_world_use(&world, f + h->at[K_HGT], f + h->at[K_TRI], f + h->at[K_POST]);
    race.track = t; race.reverse = atoi(argv[4]); race.laps = 1000; snprintf(b, sizeof b, "C%02d.PHY", atoi(argv[3])); if (game_load(f, b)) return 1;
    int all = 0, good = 0; static const float how[][3] = { { 0, .4f, 1 }, { 3, .3f, 1 }, { 5, .2f, 1 }, { 0, .25f, 1.1f }, { 4, .5f, .95f }, { 6, .35f, 1.15f }, { 0, .3f, .9f } };
    for (int i = 5;; i += 5) {
        float best = 1e9f; for (auto &q : how) { pilot_gain = q[0]; pilot_look = q[1]; pilot_first = q[2]; float d = game_relay(i, 3); if (d < best) best = d; if (best < 7) break; }
        if (best >= 1e9f) break;
        all++; if (best < 7) good++; else printf("  track %d way %d, %d s: %.0f m off after 3 s\n", t, race.reverse, i / 5, best);
    }
    printf("track %2d way %d: %d of %d parts driven\n", t, race.reverse, good, all); return good * 100 < all * 96;       /* a few places only a person gets right */
}
