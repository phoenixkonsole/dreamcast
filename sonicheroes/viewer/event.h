/* Scenes that are drawn in the level they belong to: a camera ride, the figures with their heads, lids and mouths, voices, music and what they say. Part of viewer.c.
   (c) 2026 Pascal Papara, GPL v3. Exxxx.SHE, .SHM, .SHN, .SHV: see event.py */
typedef struct { uint32_t number, ticks, first, count, way[4][2]; } ActRec;
typedef struct { uint16_t mesh, motion, shapes; int16_t on, who; uint16_t lid; } CastRec;
typedef struct { int16_t part, tick, kind, value; uint16_t ticks, zero; } CallRec;
typedef struct { int16_t part, tick, who, lid, mouth, zero; } LookRec;
typedef struct { uint32_t place, count, rate, loud; } HeardRec;

static struct { const uint8_t *at; uint32_t left; } voice_;
static void *voiced(snd_stream_hnd_t h, int wanted, int *got) {
    static uint8_t piece[16384 * 2] __attribute__((aligned(32)));
    (void)h; if (wanted > (int)sizeof piece) wanted = sizeof piece;
    uint32_t n = voice_.left < (uint32_t)wanted ? voice_.left : (uint32_t)wanted;
    if (n) memcpy(piece, voice_.at, n);
    memset(piece + n, 0x80, wanted - n); voice_.at += n; voice_.left -= n;     /* up, down, up: silence */
    *got = wanted; return piece;
}

/* where a track is at a tick */
static int along(const float (*key)[4], const uint32_t *way, float t, float *out) {
    const float (*k)[4] = key + way[0]; uint32_t i = 0, n = way[1];
    if (!n) return 0;
    while (i + 1 < n && k[i + 1][0] <= t) i++;
    float f = i + 1 < n && k[i + 1][0] > k[i][0] ? fmaxf((t - k[i][0]) / (k[i + 1][0] - k[i][0]), 0) : 0;
    for (int j = 0; j < 3; j++) out[j] = k[i][1 + j] + (f > 0 ? (k[i + 1][1 + j] - k[i][1 + j]) * f : 0);
    return 1;
}

static void tilt(float a) {                             /* look() and then the head to the side */
    float c = fcos(a), s = fsin(a), r[3], u[3];
    for (int i = 0; i < 3; i++) { r[i] = right[i] * c + up[i] * s; u[i] = up[i] * c - right[i] * s; }
    memcpy(right, r, 12); memcpy(up, u, 12); view[3][0] = view[3][1] = 0;
    for (int i = 0; i < 3; i++) {
        view[i][0] = right[i] * zoom + ahead[i] * 320; view[i][1] = -up[i] * zoom + ahead[i] * 240;
        for (int k = 0; k < 2; k++) view[3][k] -= view[i][k] * eye[i];
    }
}

/* up to three lines of what is said, broken where there is a gap */
static int tell(const char *s, int *wide) {
    int n = 0;
    for (; n < LINES; n++) {
        int last = 0, i = 0;
        while (*s == ' ') s++;
        for (; s[i] && s[i] != '\n' && i < 42; i++) if (s[i] == ' ') last = i;
        if (!s[0]) break;
        if (s[i] && s[i] != '\n' && s[i] != ' ' && last) i = last;
        say(n, "%.*s", i, s); wide[n] = 12 * i; s += i; if (*s == '\n') s++;
    }
    return n;
}

static int fits_in(const char *n, int pictures) {       /* is there room for this file? */
    char path[24]; uint32_t h[16]; snprintf(path, sizeof path, "/cd/%s", n);
    file_t f = fs_open(path, O_RDONLY); if (f < 0) return 0;
    uint32_t size = fs_total(f); int ok = !pictures || (fs_read(f, h, 64) == 64 && h[11] < pvr_mem_available()); fs_close(f);
    void *p = ok ? malloc(size + (pictures ? 400 << 10 : 0)) : NULL; free(p);
    return p != NULL;
}

/* plays a scene in the level that is there; 0: it is missing, or too large */
static int act(const char *n) {
    static const LampRec day = { { .42f, .44f, .47f }, { .85f, .85f, .82f }, { -.34f, -.87f, -.34f } };
    char file[16]; uint32_t size, *h; Bank b = { 0 }; snd_stream_hnd_t speech = SND_STREAM_INVALID; sfxhnd_t noise[24]; int noises = 0;
    snprintf(file, sizeof file, "%s.SHE", n); if (!(h = load(file, &size, 0))) return 0;
    const float *place = (const float *)(h + 7), top = place[3];
    const ActRec *part = (const ActRec *)(h + 11); const CastRec *cast = (const CastRec *)(part + h[1]); const float (*key)[4] = (const void *)(cast + h[2]);
    const CallRec *call = (const CallRec *)(key + h[3]); const LookRec *face_ = (const LookRec *)(call + h[4]); const char *text = (const char *)(face_ + h[5]);
    if (memcmp(h, "SHE1", 4) || (uint32_t)(text - (const char *)h) + h[6] != size) stop("wrong file:", file);
    snprintf(file, sizeof file, "%s.SHM", n); int room = fits_in(file, 1);
    uint32_t most_ = 0; for (uint32_t i = 0; i < h[1]; i++) if (part[i].count > most_) most_ = part[i].count;
    float (*bones)[BONES][12] = room ? malloc((most_ + 1) * sizeof *bones) : NULL, (*where)[12] = room ? malloc((most_ + 1) * 48) : NULL, (*much)[SHAPES] = room ? malloc((most_ + 1) * sizeof *much) : NULL;
    if (!bones || !where || !much) { printf("SHV scene %s: not enough memory\n", n); free(bones); free(where); free(much); free(h); return 0; }
    open_bank(&b, file); open_kept();
    snprintf(file, sizeof file, "%s.SHV", n); uint32_t *v = fits_in(file, 0) ? load(file, &size, 0) : NULL; const HeardRec *sound = v ? (const HeardRec *)(v + 4) : NULL; const uint8_t *sounds = v ? (const uint8_t *)(sound + v[1]) : NULL;
    if (v && (memcmp(v, "SHV1", 4) || 16 + 16 * v[1] + v[2] != size)) stop("wrong file:", file);
    if (v && v[1]) { speech = snd_stream_alloc(voiced, 16384); voice_.left = 0; }
    printf("SHV scene %s: %lu parts, %lu models\n", n, (unsigned long)h[1], (unsigned long)b.meshes);
    float zoom_ = zoom, from = now_; uint32_t was = ~0u, shown = 0, c = 0, f = 0; int lid[14], mouth[14], skip = 0, lines = 0, wide[LINES] = { 0 }, until = 0, rate = 0;
    for (int i = 0; i < 14; i++) lid[i] = 1, mouth[i] = 0;
    for (uint32_t p = 0; p < h[1] && !skip; p++) {
        const ActRec *a = &part[p]; uint64_t begun = timer_ms_gettime64(); int t = 0; lines = 0;
#ifdef TOUR
        int shot_ = 0;
#endif
        while (t < (int)a->ticks) {
            maple_device_t *d = maple_enum_type(0, MAPLE_FUNC_CONTROLLER); cont_state_t *s = d ? (cont_state_t *)maple_dev_status(d) : NULL; uint32_t held = s ? s->buttons : 0;
            if (held & ~was & (CONT_START | CONT_A)) { skip = 1; break; }
            was = held;
            for (; c < h[4] && (call[c].part < (int)a->number || (call[c].part == (int)a->number && call[c].tick <= t)); c++) {
                const CallRec *q = &call[c]; const HeardRec *r = v && q->value >= 0 && q->value < (int)v[1] ? &sound[q->value] : NULL;
                if (q->part < (int)a->number) continue;
                if (q->kind == 2) { if (q->value < 0) play_song(-1); else song_for(text + q->value, strlen(text + q->value)); }
                if (q->kind == 5) { lines = tell(text + q->value, wide); until = q->ticks ? t + q->ticks : (int)a->ticks; }
                if (q->kind == 1 && r && r->count <= 65534 && noises < 24) { noise[noises] = snd_sfx_load_raw_buf((char *)sounds + r->place, r->count / 2, r->rate, 4, 1); if (noise[noises] != SFXHND_INVALID) snd_sfx_play(noise[noises++], r->loud, 128); }
                if (q->kind == 3 && r && speech != SND_STREAM_INVALID) {
                    if (rate) snd_stream_stop(speech);
                    voice_.at = sounds + r->place; voice_.left = r->count / 2; rate = r->rate; snd_stream_start_adpcm(speech, rate, 0); snd_stream_volume(speech, r->loud);
                }
            }
            for (; f < h[5] && (face_[f].part < (int)a->number || (face_[f].part == (int)a->number && face_[f].tick <= t)); f++) { const LookRec *q = &face_[f]; if (q->lid >= 0) lid[q->who] = q->lid; if (q->mouth >= 0) mouth[q->who] = q->mouth; }
            if (t >= until) lines = 0;
            float e[3], g[3], x[3], tt = t;
            along(key, a->way[0], tt, e); along(key, a->way[1], tt, g);
            zoom = along(key, a->way[3], tt, x) ? fminf(fmaxf(320 / (.9f * ftan(fminf(fmaxf(x[0], 1800), 24000) * (F_PI / 65536))), 200), 3000) : zoom_;
            for (int i = 0; i < 3; i++) { e[i] += place[i]; g[i] += place[i]; }
            if (fabsf(g[0] - e[0]) + fabsf(g[2] - e[2]) < 1e-3f) g[2] += 1e-2f;
            look(e, g); if (along(key, a->way[2], tt, x)) tilt(x[0] * (2 * F_PI / 65536));
            now_ = from + shown / 60.f; corners = lost = 0; near_ = fmaxf(near_, 8);
            for (uint32_t i = 0; i < a->count; i++) {
                const CastRec *q = &cast[a->first + i]; const MeshRec *m = &b.mesh[q->mesh]; const MotionRec *k = q->motion ? &b.motion[q->motion - 1] : NULL;
                static const float still[12] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 }; float w[12];
                if (q->on < 0) { memcpy(where[i], still, 48); for (int j = 0; j < 3; j++) where[i][9 + j] = place[j]; }          /* else its body has said where it is */
                if (!k) for (uint32_t j = i + 1; j < a->count; j++) if (cast[a->first + j].on == (int)(a->first + i)) memcpy(where[j], where[i], 48);
                if (k && fits(m, k)) {
                    pose(&b, m, k, fminf(tt / 60, k->length), bones[i]);
                    for (uint32_t j = i + 1; j < a->count; j++) if (cast[a->first + j].on == (int)(a->first + i) && bone_whole(&b, m, 1, w)) mix(where[j], w, where[i]);
                }
                if (q->shapes && fits(m, &b.motion[q->shapes - 1])) { const MotionRec *z = &b.motion[q->shapes - 1]; amounts(&b, m, z, q->who >= 0 ? z->length * fminf(mouth[q->who] / top, 1) : fmodf(tt / 60, z->length), much[i]); }
            }
            pvr_wait_ready(); pvr_set_bg_color(0, 0, 0); pvr_scene_begin(); frame_++;
            for (int list = 0; list < 3; list++) {
                pvr_list_begin(list == 0 ? PVR_LIST_OP_POLY : list == 1 ? PVR_LIST_PT_POLY : PVR_LIST_TR_POLY);
                most = MOST - 9000; for (uint32_t i = 0; i < bank.meshes; i++) if (visible(&bank.mesh[i])) draw_mesh(&bank, &bank.mesh[i], list, &(How){ NULL, 1, NULL, NULL, &day, 1, 1, 0, NULL, 0, 0, 0 });
                most = MOST;
                for (uint32_t i = 0; i < a->count; i++) {
                    const CastRec *q = &cast[a->first + i]; const MeshRec *m = &b.mesh[q->mesh];
                    if (q->lid && q->who >= 0 && q->lid != lid[q->who]) continue;
                    How how = { where[i], 1, q->motion && fits(m, &b.motion[q->motion - 1]) ? (const float (*)[12])bones[i] : NULL, q->shapes && fits(m, &b.motion[q->shapes - 1]) ? much[i] : NULL, &day, 1, 1, 0, NULL, 0, 0, 0 };
                    draw_mesh(&b, m, list, &how);
                }
                if (list == 2 && lines) { quad(&plain[1], 24, 372, 592, 28 * lines + 12, 0, 0, 0x90000000, 1); for (int i = 0; i < lines; i++) quad(&text_head[i], 320 - wide[i] / 2, 378 + 28 * i, 512, 32, 1, 1, 0xffffffff, 1.1f); }
                pvr_list_finish();
            }
            pvr_scene_finish(); shown++;
            if (lost || corners > MOST * .9f) range = fmaxf(range * .95f, 1500); else if (corners < MOST * .75f) range = fminf(range * 1.01f, FAR);
            if (playing >= 0) snd_stream_poll(stream);
            if (rate) snd_stream_poll(speech);
#ifdef TOUR
            if (t >= (shot_ + 1) * (int)a->ticks / 4 && shot_ < 3) { uint64_t o = timer_ms_gettime64(); printf("[SHOT] %s-%lu%d\n", n, (unsigned long)p, shot_++); thd_sleep(600); begun += timer_ms_gettime64() - o; }
#endif
            t = (timer_ms_gettime64() - begun) * 60 / 1000;
        }
    }
    pvr_wait_ready(); pvr_wait_render_done();
    if (speech != SND_STREAM_INVALID) { if (rate) snd_stream_stop(speech); snd_stream_destroy(speech); }
    for (int i = 0; i < noises; i++) snd_sfx_unload(noise[i]);
    printf("SHV scene %s is over: %lu pictures\n", n, (unsigned long)shown);
    zoom = zoom_; range = FAR; unload_bank(&b); forget_skins(); free(v); free(h); free(bones); free(where); free(much); for (int i = 0; i < LINES; i++) say(i, " ");
    return 1;
}

/* the scene of this level for the team that is playing, when its story is told */
static void act_in(const char *level) {
    if (tale.single || !tale.now || strncmp(tale.now, level, 3)) return;
    for (int i = 0; i < tale.scenes; i++) if (tale.scene[i].team == tale.team && !strncmp(tale.scene[i].level, level, 3)) { close_team(); close_screens(&over_); close_screens(&stage_); act(tale.scene[i].name); return; }
}
