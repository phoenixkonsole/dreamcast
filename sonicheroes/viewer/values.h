/* Values of the game: points, times, how hard something hits, how much a boss takes. Part of viewer.c. (c) 2026 Pascal Papara, GPL v3
   The converter reads them from the program of the player's own game into RULES.TXT (rules.py has the same list). What stands here is our own choice: it holds
   for each value that is not in that file, because its place in the program was not found */
#define VALUES(X) \
    X(rings_a, 4) X(rings_b, 8) X(rings_c, 16) X(worth_a, 20) X(worth_b, 40) X(worth_c, 80) X(worth_item, 150) X(worth_full, 400) X(worth_less, -320) X(fast_time, 800) \
    X(sure_time, 1200) X(still_time, 540) X(loose_time, 200) X(loose_up, 0.8) X(loose_slide, 0.5) X(loose_fall, 0.045) X(bonus_quick, 100) X(bonus_most, 40000) \
    X(bonus_end, 600) X(bonus_each, 4) X(bonus_level, 400) X(blast_off, 200) X(blast_flash, 230) X(blast_flash2, 300) X(blast_calm, 360) X(blast_end, 450) \
    X(blast_drain, 640) X(dark_call, 15) X(dark_dim, 60) X(dark_dim2, 90) X(dark_globes, 75) X(dark_hit, 170) X(dark_end, 300) X(rose_call, 40) X(rose_call2, 100) \
    X(rose_hit, 170) X(rose_out, 20) X(rose_up, 35) X(band_a, 30) X(band_b, 70) X(band_c, 220) X(band_end, 700) X(drain_rose, 900) X(blast_far, 280) X(lost_safe, 130) \
    X(pawn_hard, 2) X(pawn_gold_hard, 8) X(pawn_light_hard, 1) X(worth_pawn, 150) X(worth_gold, 450) X(worth_king, 250) X(worth_flyer, 80) X(pawn_run, 1.25) \
    X(pawn_stroll, 0.6) X(pawn_faster, 0.25) X(pawn_turn, 400) X(pawn_look, 150) X(shot_gathers, 0.93) X(shot_far, 900) X(swirl_grow, 0.025) X(swirl_time, 100) \
    X(bomb_grow, 0.03) X(bomb_fall, 0.05) X(bomb_slide, 0.5) X(bomb_rest, 0.15) X(missile_far, 140) X(gum_grow, 0.04) X(gum_slow, 0.97) X(gum_far, 140) X(gum_time, 200) \
    X(breath_time, 80) X(fist_hard, 2) X(fist_harder, 5) X(sure_hard, 12) X(dash_b, 2) X(dash_c, 4) X(rail_fast, 18) X(rail_slow, 14) X(rail_stand, 7) X(rail_down, 1.5) \
    X(rail_up, 0.75) X(rail_down_stand, 0.65) X(hawk_hp, 80) X(alba_hp, 80) X(alba_a_hp, 12) X(alba_b_hp, 8) X(alba_c_hp, 4) X(cam_a, 45) X(cam_b, 150) X(cam_c, 500) \
    X(cam_d, 1500) X(cam_e, 3000) X(cam_f, 20000)

static struct {
#define X(n, own) float n;
    VALUES(X)
#undef X
} of_game = {
#define X(n, own) own,
    VALUES(X)
#undef X
};

static void open_values(void) {
    static const char *const name[] = {
#define X(n, own) #n,
        VALUES(X)
#undef X
    };
    uint32_t size; char *t = load("RULES.TXT", &size, 0), n[24]; float v; int known = 0, used;
    if (t) t[size] = 0;
    if (t) for (char *p = t; sscanf(p, "%23s %f%n", n, &v, &used) == 2; p += used)
        for (unsigned i = 0; i < sizeof name / sizeof *name; i++) if (!strcmp(n, name[i])) { ((float *)&of_game)[i] = v; known++; }
    free(t); printf("SHV values: %d of %u read from the game\n", known, (unsigned)(sizeof name / sizeof *name));
}
