/* Lights that the game itself turns on, dims and carries about: torches and lightning. They brighten what the picture shows
   where they point. Lamps that never change are in the scene. Belongs to game.c. (c) 2026 Pascal Papara, GPL v3 */
typedef struct { Piece *p; float most; int spot; } Torch;
static Torch torches[16]; static int ntorches; static Beam beams_[4]; static int nbeams;
static Torch *torch(Piece *p) {
    if (!p || !is_a(p->o, ID("LightComponent"))) return NULL; for (int i = 0; i < ntorches; i++) if (torches[i].p == p) return &torches[i];
    if (ntorches == 16) return NULL; Torch *t = &torches[ntorches++]; t->p = p; t->most = getf(p->o, ID("Intensity"), 5000); t->spot = is_a(p->o, ID("SpotLightComponent")); return t;
}
static void carried(Piece *p) { torch(p); }
static void torchlight(void) {
    nbeams = 0;
    for (int i = ntorches; i--;) {
        Torch *t = &torches[i]; Piece *p = t->p; if (p->o->gone) { *t = torches[--ntorches]; continue; } float k = getf(p->o, ID("Intensity"), 0), reach = getf(p->o, ID("AttenuationRadius"), 1000), l; if (k > t->most) t->most = k;
        if (p->dark || p->a->dark || k <= 0 || nbeams == 4 || (!t->spot && reach < 5000)) continue;
        Beam *b = &beams_[nbeams]; float to[3], turn[3]; freshen(p); where(p); for (int j = 0; j < 3; j++) { b->at[j] = p->w[j][3]; b->to[j] = p->w[j][0]; to[j] = b->at[j] - game.eye[j]; turn[j] = b->to[j] * b->to[j]; }
        l = sqrtf(turn[0] + turn[1] + turn[2]); if (l > 0) for (int j = 0; j < 3; j++) b->to[j] /= l; l = sqrtf(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]); if (l > reach + 3000) continue;
        b->strong = sqrtf(k / t->most) * (t->spot ? 1 : 1 - l / (reach + 3000)); b->wide = t->spot ? getf(p->o, ID("OuterConeAngle"), 44) : 0; b->reach = reach; Val *v = var(p->o, ID("LightColor")); b->colour = 0xffffff;
        if (v && v->t == T_STRUCT) b->colour = ((int)field(v, ID("R"), 255) & 255) << 16 | ((int)field(v, ID("G"), 255) & 255) << 8 | ((int)field(v, ID("B"), 255) & 255);
        nbeams++;
    }
    game.beam = beams_; game.nbeams = nbeams;
}
G(SetIntensity, 1) Torch *t = torch(PART(me)); set(me, ID("Intensity"), num(F(0))); if (t && F(0) > t->most) t->most = F(0); }
G(SetAttenuationRadius, 1) set(me, ID("AttenuationRadius"), num(F(0))); }
G(SetOuterConeAngle, 1) set(me, ID("OuterConeAngle"), num(F(0))); }
