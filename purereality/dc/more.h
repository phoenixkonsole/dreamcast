/* More functions of the engine. Belongs to game.c. (c) 2026 Pascal Papara, GPL v3 */
static Piece *body(Obj *o) { Piece *p = PART(o); if (p) return p; if (o && o->kind == K_ANIM && o->thing) return ((Anim *)o->thing)->p; Actor *a = ACTOR(o); for (int i = 0; a && i < a->nparts; i++) if (a->part[i]->play && !a->part[i]->o->gone) return a->part[i]; return NULL; }
#define ASSETOF(v) ((v)->t == T_OBJ ? (v)->o : NULL)
G(CreateProxyObjectForPlayMontage, 2) static Obj *pool[32]; static int npool; Obj *o = NULL; OBJ(NULL) Piece *p = a[0]->o && a[0]->o->kind == K_PART ? (Piece *)a[0]->o->thing : NULL; int c = ID("PlayMontageCallbackProxy");
    for (int i = 0; i < npool; i++) if (!pool[i]->begun) o = pool[i];
    if (!o) { o = thing(class_(c), c, K_ASSET, NULL); if (!o) return; if (npool < 32) pool[npool++] = o; }
    static const char *const says[5] = { "OnCompleted", "OnBlendOut", "OnInterrupted", "OnNotifyBegin", "OnNotifyEnd" }; for (int i = 0; i < 5; i++) { Val *v = var(o, name_id(says[i])); if (v && v->t == T_ARR && v->a) v->a->n = 0; }
    if (startmontage(p, ASSETOF(a[1]), n > 2 ? F(2) : 1, n > 4 ? a[4]->i : 0) > 0) { o->begun = 1; p->play->proxy = o; } OBJ(o) }
G(PlayAnimMontage, 1) FLT(startmontage(body(me), ASSETOF(a[0]), n > 1 ? F(1) : 1, n > 2 ? a[2]->i : 0)) } G(Montage_Play, 1) FLT(startmontage(body(me), ASSETOF(a[0]), n > 1 ? F(1) : 1, 0)) }
G(StopAnimMontage, 0) Piece *p = body(me); if (p && p->play && p->play->mont) p->play->mout = 1; } G(Montage_Stop, 0) Piece *p = body(me); if (p && p->play && p->play->mont) p->play->mout = 1; }
G(Montage_JumpToSection, 1) Piece *p = body(me); const Montage *m = p && p->play ? p->play->mont : NULL; for (int k = 0; m && k < m->nsections; k++) { const uint8_t *q = m->section + 7 * k; if (g2(&q) == a[0]->i) p->play->mtime = sectionstart(m, k); } }
static Obj *playing(Obj *me) { Piece *p = body(me); const Montage *m = p && p->play && !p->play->mout ? p->play->mont : NULL; for (int i = 0; m && i < nasset; i++) { typeof(things) t = assets[i]->thing; if (t && t->what == 4 && t->i == m - montages) return assets[i]; } return NULL; }
G(GetCurrentMontage, 0) OBJ(playing(me)) } G(GetCurrentActiveMontage, 0) OBJ(playing(me)) } G(Montage_IsPlaying, 0) Obj *o = playing(me); BOOL(o && (n < 1 || !a[0]->o || a[0]->o == o)) } G(IsAnyMontagePlaying, 0) BOOL(playing(me) != NULL) }
GP(GetSocketLocation, 0) float m[3][4]; socketat(p, n ? a[0]->i : 0, m); VEC(m[0][3], m[1][3], m[2][3]) } GP(GetSocketRotation, 0) float m[3][4], t[3]; socketat(p, n ? a[0]->i : 0, m); apart((const float (*)[4])m, NULL, t, NULL); ROT3(t) }
GP(GetSocketTransform, 0) float m[3][4]; socketat(p, n ? a[0]->i : 0, m); *r = transform((const float (*)[4])m); } GP(DoesSocketExist, 1) const float *s; BOOL(bonenamed(p->figure, a[0]->i, &s) >= 0) }
/* how: 0 keeps the numbers, 1 keeps the place, 2 and 3 go there */
static void fasten(Piece *p, Piece *u, int name, int how) { for (Piece *q = u; q; q = q->up) if (q == p) return; if (!p || !u) return; float w[3][4]; where(p); memcpy(w, p->w, sizeof w); hang(p, u); p->bone = bonenamed(u->figure, name, &p->socket); if (how >= 2) { memset(p->at, 0, 12); memset(p->turn, 0, 12); tellplace(p); } else if (how == 1) setworld(p, (const float (*)[4])w); else tellplace(p); p->sim = 0; }
G(K2_AttachTo, 1) fasten(PART(me), PART(a[0]->o), n > 1 ? a[1]->i : 0, n > 2 ? a[2]->i : 0); BOOL(1) } G(K2_AttachToComponent, 1) fasten(PART(me), PART(a[0]->o), n > 1 ? a[1]->i : 0, n > 2 ? a[2]->i == 2 ? 2 : !a[2]->i ? 0 : 1 : 0); BOOL(1) }
G(K2_AttachRootComponentTo, 1) Actor *q = ACTOR(me); if (q) fasten(q->root, PART(a[0]->o), n > 1 ? a[1]->i : 0, n > 2 ? a[2]->i : 0); } G(K2_AttachRootComponentToActor, 1) Actor *q = ACTOR(me), *u = ACTOR(a[0]->o); if (q && u) fasten(q->root, u->root, n > 1 ? a[1]->i : 0, n > 2 ? a[2]->i : 0); }
G(K2_AttachToActor, 1) Actor *q = ACTOR(me), *u = ACTOR(a[0]->o); if (q && u) fasten(q->root, u->root, n > 1 ? a[1]->i : 0, n > 2 ? a[2]->i == 2 ? 2 : !a[2]->i ? 0 : 1 : 0); }
static void loosen(Piece *p) { if (!p) return; float w[3][4]; where(p); memcpy(w, p->w, sizeof w); hang(p, NULL); setworld(p, (const float (*)[4])w); } G(DetachFromParent, 0) loosen(PART(me)); } G(DetachRootComponentFromParent, 0) Actor *q = ACTOR(me); if (q) loosen(q->root); } G(K2_DetachFromActor, 0) Actor *q = ACTOR(me); if (q) loosen(q->root); }
G(AddComponent, 1) Actor *q = ACTOR(me); OBJ(NULL) if (!q) return; const uint8_t *k = ways[me->cls].spares; int m = g2(&k), u; while (m--) { int name = g2(&k); const uint8_t *h = here; here = k; if (name != a[0]->i) { readpart(NULL, NULL, &u); k = here; here = h; continue; }
    Piece *p = readpart(q, NULL, &u); here = h; if (!p) return; Piece **x = realloc(q->part, (q->nparts + 2) * sizeof *x); if (!x) return; q->part = x; x[q->nparts++] = p; if (p->scene && q->root && !(n > 1 && a[1]->i)) hang(p, q->root); if (n > 2 && a[2]->t >= 32) parts3(a[2], p->at, p->turn, p->size); else if (n > 2) { Val *t = part(a[2], ID("Translation")); if (t) parts3(a[2], p->at, p->turn, p->size); } show_(p); tellplace(p); q->rest = 0; childof(p, 1); OBJ(p->o) return; } }
/* rays */
static int objects_(Val *v) { int m = 0; for (int i = 0; v->t == T_ARR && v->a && i < v->a->n; i++) { int k = v->a->v[i].i; if (k >= 0 && k < 24) m |= 1 << channels[1][k]; } return m; }
static void thick(const float *a, const float *b, const float *half, int type, uint32_t block, const Actor *not, Hit *h) {        /* a box or a ball on its way: five rays */
    ray(a, b, type, block, not, h); float d[3], u[3], w[3], up[3] = { 0, 0, 1 }; for (int i = 0; i < 3; i++) d[i] = b[i] - a[i]; cross3(u, d, up); float l = sqrtf(dot3(u, u)); if (l < 1e-3f) { u[0] = 1; u[1] = u[2] = 0; l = 1; } for (int i = 0; i < 3; i++) u[i] /= l; cross3(w, u, d); l = fmaxf(sqrtf(dot3(w, w)), 1e-3f); for (int i = 0; i < 3; i++) w[i] /= l;
    for (int k = 0; k < 4; k++) { float x = (k & 1 ? 1 : -1) * fmaxf(half[0], half[1]) * .8f, y = (k & 2 ? 1 : -1) * half[2] * .8f, p[3], q[3]; for (int i = 0; i < 3; i++) { float o = u[i] * x + w[i] * y; p[i] = a[i] + o; q[i] = b[i] + o; } Hit g; rayto(p, q, type, block, not, &g, h->hit ? h->t : 1); if (g.hit && (!h->hit || g.t < h->t)) *h = g; }
}
static void hits(Val *to, const Hit *h, const float *a, const float *b) { Val list = zero(T_ARR), *z; Arr *x = arr(&list); if (h->hit && x && (z = room(x))) *z = hitval(h, a, b, NULL); give(to, list); }
#define SELF(k) (n > k && a[k]->i ? walker(me) : NULL)
G(BoxTraceSingle, 10) Hit h; thick(a[1]->v, a[2]->v, a[3]->v, tracetype(a[5]->i), ~0u, SELF(10), &h); give(a[9], hitval(&h, a[1]->v, a[2]->v, NULL)); BOOL(h.hit) } G(BoxTraceSingleForObjects, 10) Hit h; thick(a[1]->v, a[2]->v, a[3]->v, 3, objects_(a[5]), SELF(10), &h); give(a[9], hitval(&h, a[1]->v, a[2]->v, NULL)); BOOL(h.hit) }
G(BoxTraceMulti, 10) Hit h; thick(a[1]->v, a[2]->v, a[3]->v, tracetype(a[5]->i), ~0u, SELF(10), &h); hits(a[9], &h, a[1]->v, a[2]->v); BOOL(h.hit) } G(BoxTraceMultiForObjects, 10) Hit h; thick(a[1]->v, a[2]->v, a[3]->v, 3, objects_(a[5]), SELF(10), &h); hits(a[9], &h, a[1]->v, a[2]->v); BOOL(h.hit) }
G(LineTraceMulti, 8) Hit h; ray(a[1]->v, a[2]->v, tracetype(a[3]->i), ~0u, SELF(8), &h); hits(a[7], &h, a[1]->v, a[2]->v); BOOL(h.hit) } G(LineTraceSingleForObjects, 8) Hit h; ray(a[1]->v, a[2]->v, 3, objects_(a[3]), SELF(8), &h); give(a[7], hitval(&h, a[1]->v, a[2]->v, NULL)); BOOL(h.hit) }
G(SphereTraceSingleForObjects, 9) float f[3] = { F(3), F(3), F(3) }; Hit h; thick(a[1]->v, a[2]->v, f, 3, objects_(a[4]), SELF(9), &h); give(a[8], hitval(&h, a[1]->v, a[2]->v, NULL)); BOOL(h.hit) } G(SphereTraceMultiForObjects, 9) float f[3] = { F(3), F(3), F(3) }; Hit h; thick(a[1]->v, a[2]->v, f, 3, objects_(a[4]), SELF(9), &h); hits(a[8], &h, a[1]->v, a[2]->v); BOOL(h.hit) }
G(GetHitResultUnderCursorByChannel, 3) float b[3]; for (int i = 0; i < 3; i++) b[i] = game.eye[i] + (game.at[i] - game.eye[i]) * 100; Hit h; ray(game.eye, b, tracetype(a[0]->i), ~0u, ACTOR(player), &h); give(a[2], hitval(&h, game.eye, b, NULL)); BOOL(h.hit) }
/* damage */
static void hurt(Obj *who, float by, Obj *from, Obj *cause) { if (!who || who->gone || by == 0) return; Val v[4] = { num(by), zero(T_OBJ), obj(from), obj(cause) }; happen(who, ID("ReceiveAnyDamage"), v, 4); Val w[5] = { obj(who), num(by), zero(T_OBJ), obj(from), obj(cause) }; if (!who->gone) tell(who, ID("OnTakeAnyDamage"), w, 5); }
G(ApplyDamage, 2) hurt(a[0]->o, F(1), n > 2 ? a[2]->o : NULL, n > 3 ? a[3]->o : NULL); FLT(F(1)) } G(ApplyPointDamage, 2) hurt(a[0]->o, F(1), n > 4 ? a[4]->o : NULL, n > 5 ? a[5]->o : NULL); FLT(F(1)) }
G(ApplyRadialDamage, 4) int m = pr.nactor; for (int i = 0; i < m && i < pr.nactor; i++) { Actor *q = ACTOR(pr.actor[i]); float p[3]; if (!q || !q->root) continue; place_(q->root, p); float d = 0; for (int k = 0; k < 3; k++) d += (p[k] - a[2]->v[k]) * (p[k] - a[2]->v[k]); if (d < F(3) * F(3)) hurt(pr.actor[i], F(1), NULL, n > 6 ? a[6]->o : NULL); } BOOL(1) }
/* classes, games, names */
G(GetObjectClass, 1) Obj *o = a[0]->t == T_OBJ ? a[0]->o : NULL; if (o) { r->t = T_CLASS; r->i = o->cls; } else OBJ(NULL) }
static int sameclass(const Val *x, const Val *y) { return x->t == T_CLASS && y->t == T_CLASS ? x->i == y->i : x->t != T_CLASS && y->t != T_CLASS; } G(EqualEqual_ClassClass, 2) BOOL(sameclass(a[0], a[1])) } G(NotEqual_ClassClass, 2) BOOL(!sameclass(a[0], a[1])) } G(IsValidClass, 1) BOOL(a[0]->t == T_CLASS) }
G(ClassIsChildOf, 2) int k = 0; if (a[0]->t == T_CLASS && a[1]->t == T_CLASS) { const Cls *c = &pr.cls[a[0]->i]; for (int i = 0; i < c->nis; i++) k |= c->is[i] == pr.cls[a[1]->i].name; } BOOL(k) }
G(DoesImplementInterface, 2) BOOL(a[0]->o && a[1]->t == T_CLASS && is_a(a[0]->o, pr.cls[a[1]->i].name)) } G(GetAllActorsWithInterface, 3) Val v = zero(T_ARR), *z; Arr *l = arr(&v); for (int i = 0; l && a[1]->t == T_CLASS && i < pr.nactor; i++) if (!pr.actor[i]->gone && is_a(pr.actor[i], pr.cls[a[1]->i].name) && (z = room(l))) *z = obj(pr.actor[i]); give(a[2], v); }
/* what a game keeps from one level to the next */
static const char *kept;
static Val *along(Val *v, const char **p) {     /* .NAME.NAME, up to a tab */
    while (v && **p == '.') { char w[96]; int n = 0; (*p)++; while (**p && **p != '.' && **p != '\t' && n < 95) w[n++] = *(*p)++; w[n] = 0; int id = name_id(w); v = id >= 0 ? part(v, id) : NULL; } return **p == '\t' ? v : NULL;
}
static void recall(Obj *o) {
    const char *p = kept; char w[96]; while (*p) {
        const char *line = p; int n = 0; while (*p && *p != '\t' && *p != '.' && n < 95) w[n++] = *p++; w[n] = 0; (void)line; int id = name_id(w); Val *v = id >= 0 ? var(o, id) : NULL; v = along(v, &p); while (*p && *p != '\t') p++; if (*p) p++;
        char kind = *p; if (*p) p++; n = 0; while (*p && *p != '\n' && n < 95) w[n++] = *p++; w[n] = 0; while (*p && *p != '\n') p++; if (*p) p++;
        if (!v) continue; if (kind == 'i' && (v->t == T_INT || v->t == T_BOOL)) v->i = atoi(w); else if (kind == 'f' && v->t == T_FLOAT) v->f = strtof(w, NULL); else if (kind == 'v' && (v->t == T_VEC || v->t == T_ROT)) sscanf(w, "%f %f %f", v->v, v->v + 1, v->v + 2);
        else if (kind == 'n' && v->t == T_NAME && (id = name_id(w)) >= 0) v->i = id; else if (kind == 'c') { if ((id = name_id(w)) >= 0) for (int i = 0; i < pr.ncls; i++) if (pr.cls[i].name == id) { drop(v); *v = zero(T_CLASS); v->i = i; } }
    }
}
static int keep_(char *to, int most, const char *name, Val *v) {
    char w[96]; const char *k; switch (v->t) { case T_INT: case T_BOOL: k = "i"; snprintf(w, sizeof w, "%d", v->i); break; case T_FLOAT: k = "f"; snprintf(w, sizeof w, "%g", (double)v->f); break; case T_NAME: k = "n"; snprintf(w, sizeof w, "%s", pr_name(v->i)); break;
        case T_VEC: case T_ROT: k = "v"; snprintf(w, sizeof w, "%g %g %g", (double)v->v[0], (double)v->v[1], (double)v->v[2]); break; case T_CLASS: k = "c"; if (v->i < 0 || v->i >= pr.ncls) return 0; snprintf(w, sizeof w, "%s", pr_name(pr.cls[v->i].name)); break;
        case T_STRUCT: { int n = 0; if (strlen(name) > 150 || !parts(v)) return 0; const struct Shape *s = &shapes[v->h]; for (int i = 0; i < s->n && i < v->a->n; i++) { char deep[200]; snprintf(deep, sizeof deep, "%s.%s", name, pr_name(s->field[i])); n += keep_(to + n, most - n, deep, &v->a->v[i]); } return n; } default: return 0; }
    int n = snprintf(NULL, 0, "%s\t%s%s\n", name, k, w); if (n >= most) return 0; return snprintf(to, most, "%s\t%s%s\n", name, k, w);
}
static Obj *one;
int game_keep(char *to, int most) { *to = 0; int n = 0; for (int i = 0; one && i < pr.cls[one->cls].nvar; i++) { int name = pr.cls[one->cls].vname[i]; Val *v = var(one, name); if (v) n += keep_(to + n, most - n, pr_name(name), v); } return n; }
void game_recall(const char *text) { kept = text; }
G(GetGameInstance, 0) if (!one) { int k = class_(ID("GameInstance")); for (int i = 0; i < pr.ncls; i++) for (int j = 0; j < pr.cls[i].nis; j++) if (pr.cls[i].is[j] == ID("GameInstance") && pr.cls[i].nis > pr.cls[k].nis) k = i; one = thing(k, pr.cls[k].name, K_ASSET, NULL); if (one && kept) recall(one); else if (one) happen(one, ID("ReceiveInit"), NULL, 0); } OBJ(one) }
G(GetCharacterOwner, 0) Actor *q = walker(me); OBJ(q ? q->o : NULL) } G(GetPawnOwner, 0) Actor *q = walker(me); OBJ(q ? q->o : NULL) } G(GetOwningPlayerPawn, 0) OBJ(player) } G(GetOwningPlayer, 0) OBJ(boss) } G(GetOwningPawn, 0) OBJ(player) }
#define BYNAME(k) G(Set##k##PropertyByName, 3) if (a[0]->t == T_OBJ && a[0]->o) set(a[0]->o, a[1]->i, copy(a[2])); }
BYNAME(Float) BYNAME(Object) BYNAME(Byte) BYNAME(Int) BYNAME(Bool) BYNAME(Name) BYNAME(Vector) BYNAME(Rotator) BYNAME(String) BYNAME(Text) BYNAME(Class) BYNAME(Structure) BYNAME(LinearColor)
/* what the player does */
static float axisof(const uint8_t **k) { int c = *(*k)++; float v = 0; while (c--) { int s = *(*k)++; float by = gf(k), x = !pad_ ? 0 : s < 16 ? pad_->buttons >> s & 1 : pad_->axis[s - 16]; if (fabsf(x * by) > fabsf(v)) v = x * by; } return v; }
G(GetInputAxisValue, 1) FLT(0) if (!me || me->kind != K_ACTOR) return; const uint8_t *k = ways[me->cls].keys; int m = g2(&k); k += 6 * m; m = g2(&k); while (m--) { k += 2; int name = g2(&k); float v = axisof(&k); if (name == a[0]->i) FLT(v) } }
static float stick(const char *s) { static const char *const nm[] = { "Gamepad_LeftX", "Gamepad_LeftY", "Gamepad_RightX", "Gamepad_RightY", "Gamepad_LeftTriggerAxis", "Gamepad_RightTriggerAxis" }; if (!pad_) return 0; for (int i = 0; i < 6; i++) if (!strcmp(s, nm[i])) return pad_->axis[i]; return !strcmp(s, "MouseX") ? pad_->axis[2] : !strcmp(s, "MouseY") ? pad_->axis[3] : 0; }
G(GetInputAxisKeyValue, 1) Val *v = part(a[0], ID("KeyName")); FLT(v ? stick(pr_name(v->i)) : 0) } G(GetInputAnalogKeyState, 1) Val *v = part(a[0], ID("KeyName")); FLT(v ? stick(pr_name(v->i)) : 0) } G(GetInputMouseDelta, 2) give(a[0], num(pad_ ? pad_->axis[2] : 0)); give(a[1], num(pad_ ? pad_->axis[3] : 0)); }
G(SetInputMode_GameAndUI, 0) uionly = 0; } G(SetInputMode_UIOnly, 0) uionly = 1; }
/* parts */
GP(SetCapsuleHalfHeight, 1) p->dims[1] = F(0); touch(p); set(me, ID("CapsuleHalfHeight"), num(F(0))); } GP(SetCapsuleSize, 2) p->dims[0] = F(0); p->dims[1] = F(1); touch(p); } GP(SetCapsuleRadius, 1) p->dims[0] = F(0); touch(p); } GP(SetBoxExtent, 1) memcpy(p->dims, a[0]->v, 12); touch(p); set(me, ID("BoxExtent"), copy(a[0])); } GP(SetSphereRadius, 1) p->dims[0] = p->dims[1] = p->dims[2] = F(0); touch(p); set(me, ID("SphereRadius"), num(F(0))); }
GP(SetCollisionObjectType, 1) p->type = a[0]->i; } GP(GetCollisionObjectType, 0) INT(p->type) } GP(IsAnySimulatingPhysics, 0) BOOL(p->sim || p->limp) } GP(IsSimulatingPhysics, 0) BOOL(p->sim || p->limp) } GP(SetOwnerNoSee, 1) set(me, ID("bOwnerNoSee"), yes(a[0]->i)); light_(p); } GP(SetOnlyOwnerSee, 1) set(me, ID("bOnlyOwnerSee"), yes(a[0]->i)); light_(p); }
GP(SetSimulatePhysics, 1) if (p->play) { if (a[0]->i && !p->limp) p->limp = 1; } else { p->sim = a[0]->i; p->calm = 0; } } GP(SetAllBodiesSimulatePhysics, 1) if (p->play && a[0]->i && !p->limp) p->limp = 1; } GP(SetAllBodiesBelowSimulatePhysics, 2) if (p->play && a[1]->i && !p->limp) p->limp = 1; }
GP(GetChildrenComponents, 2) Val v = zero(T_ARR), *z; Arr *l = arr(&v); for (int i = 0; l && i < nparts; i++) { Piece *q = parts_[i]; if (!q || q->o->gone) continue; int k = 0; for (Piece *u = q->up; u; u = a[0]->i ? u->up : NULL) k |= u == p; if (k && (z = room(l))) *z = obj(q->o); } give(a[1], v); }
G(StopMovementKeepPathing, 0) Actor *q = walker(me); if (q) { memset(q->vel, 0, 12); set(me, ID("Velocity"), vec(q->vel)); } }
/* there is no map of the ways: every way is a straight line that leads there */
static Obj *partly[16]; static uint8_t part_[16];
static Obj *straight(const float *from, const float *to) {
    static int turn_; int k = turn_++ & 15; Obj **o = &partly[k]; if (!*o) *o = thing(class_(ID("NavigationPath")), ID("NavigationPath"), K_ASSET, NULL); if (!*o) return NULL; float way[TURNS][3], p[3] = { from[0], from[1], from[2] - 60 }, q[3] = { to[0], to[1], to[2] - 60 }; int n = 0, r = 2;
    if (quester) { for (int i = 0; i < nwalks; i++) if (walks[i].pawn == quester) walks[i].state = 0; quester = NULL; } if (seek(p, q)) { r = seekon(3000, 60000); quest.on = 0; n = route(way, TURNS, 0); } part_[k] = r != 1;
    Val l = zero(T_ARR), *z; Arr *x = arr(&l); if (x && (z = room(x))) *z = vec(from); for (int i = 0; i < n; i++) { way[i][2] += 60; if (x && (z = room(x))) *z = vec(way[i]); } if (!n && x && (z = room(x))) *z = vec(to); set(*o, ID("PathPoints"), l); return *o;
}
G(FindPathToLocationSynchronously, 3) Obj *o = straight(a[1]->v, a[2]->v); OBJ(o) } G(FindPathToActorSynchronously, 3) float to[3]; Actor *q = ACTOR(a[2]->o); OBJ(NULL) if (!q || !q->root) return; place_(q->root, to); Obj *o = straight(a[1]->v, to); OBJ(o) } G(IsPartial, 0) int k = 0; for (int i = 0; i < 16; i++) if (partly[i] == me) k = part_[i]; BOOL(k) } G(IsStringPulled, 0) BOOL(1) }
G(ExecuteConsoleCommand, 1) (void)me; }        /* settings of a big machine */
/* numbers */
static float steady(float x, float to, float by) { float d = to - x; return fabsf(d) <= by ? to : x + (d < 0 ? -by : by); }
G(FInterpTo_Constant, 4) FLT(steady(F(0), F(1), F(2) * F(3))) } G(VInterpTo_Constant, 4) float d[3], o[3]; for (int i = 0; i < 3; i++) d[i] = a[1]->v[i] - a[0]->v[i]; float l = sqrtf(dot3(d, d)), k = l > F(2) * F(3) ? F(2) * F(3) / l : 1; for (int i = 0; i < 3; i++) o[i] = a[0]->v[i] + d[i] * k; VEC3(o) }
G(RInterpTo_Constant, 4) float o[3]; for (int i = 0; i < 3; i++) o[i] = toward(a[0]->v[i], a[1]->v[i], F(2) * F(3)); ROT3(o) } G(EqualEqual_RotatorRotator, 2) float t = n > 2 ? F(2) : 1e-4f; int k = 1; for (int i = 0; i < 3; i++) k &= fabsf(level_(a[0]->v[i] - a[1]->v[i])) <= t; BOOL(k) }
static void facing(const float *v, float *t) { t[0] = atan2f(v[2], sqrtf(v[0] * v[0] + v[1] * v[1])) * 180 / PI; t[1] = atan2f(v[1], v[0]) * 180 / PI; t[2] = 0; } G(MakeRotFromX, 1) float t[3]; facing(a[0]->v, t); ROT3(t) } G(MakeRotFromZ, 1) float t[3]; facing(a[0]->v, t); t[0] -= 90; ROT3(t) }
G(RandomRotator, 0) float t[3] = { chance() * 360, chance() * 360, n && a[0]->i ? chance() * 360 : 0 }; ROT3(t) } G(RandomUnitVectorInCone, 2) float t[3], s, c, x = chance() * 360, w = sqrtf(chance()) * F(1) * 180 / PI, m[3][4], one[3] = { 1, 1, 1 }, d[3]; facing(a[0]->v, t); turned(t, m, one); both(w, &s, &c); float u, v; both(x, &u, &v); for (int i = 0; i < 3; i++) d[i] = m[i][0] * c + (m[i][1] * u + m[i][2] * v) * s; VEC3(d) }
G(MirrorVectorByNormal, 2) float k = 2 * dot3(a[0]->v, a[1]->v), o[3]; for (int i = 0; i < 3; i++) o[i] = a[0]->v[i] - k * a[1]->v[i]; VEC3(o) } G(Multiply_RotatorInt, 2) float o[3]; for (int i = 0; i < 3; i++) o[i] = a[0]->v[i] * a[1]->i; ROT3(o) } G(DegAcos, 1) float x = F(0); FLT(acosf(x < -1 ? -1 : x > 1 ? 1 : x) * 180 / PI) } G(DegAsin, 1) float x = F(0); FLT(asinf(x < -1 ? -1 : x > 1 ? 1 : x) * 180 / PI) }
G(GetGlobalTimeDilation, 0) FLT(slow) }
/* pictures on the screen */
static void look__(Obj *me, const Val *v) { Leaf *l = LEAF(me); typeof(things) t = v->t == T_OBJ && v->o && v->o->kind == K_ASSET ? v->o->thing : NULL; if (l && t && t->what == 5) l->look = t->i; } G(SetBrushFromTexture, 1) look__(me, a[0]); } G(SetBrush, 1) Val *v = part(a[0], ID("ResourceObject")); if (v) look__(me, v); }
/* asked for, but nothing to be seen or felt of them here */
#define QUIET(x) G(x, 0) }
QUIET(SetRenderCustomDepth) QUIET(SetAvoidanceEnabled) QUIET(SetCastShadow) QUIET(SetLinearDamping) QUIET(SetAngularDamping) QUIET(DrawDebugLine) QUIET(SetShadowColorAndOpacity) QUIET(SetRenderAngle) QUIET(SetInterpolationSpeed) QUIET(PlayWorldCameraShake)   
   QUIET(SetConstraintMode) QUIET(SetBrushFromMaterial)  QUIET(SetEnableGravity) QUIET(SetBeamTargetPoint) QUIET(SetBeamTargetTangent) QUIET(SetBeamSourceTangent)
/* another model for a figure, with the movements it had. Nothing: it is not to be seen */
static int nclothes, nfig_; static const uint8_t *clothes;
static const uint8_t *readclothes(const uint8_t *k) { nclothes = g2(&k); nfig_ = scene->nfigures; clothes = k; return k + 2 * nclothes * nfig_; }
GP(SetSkeletalMesh, 1) Obj *o = a[0]->t == T_OBJ ? a[0]->o : NULL; Val *own = var(me, ID("SkeletalMesh")); if (own && own->t == T_OBJ && own->o == o && !p->bare) return; if (own) { Val v = copy(a[0]); assign(own, &v); drop(&v); }
    if (!o) { p->bare = 1; light_(p); return; } if (p->bare) { p->bare = 0; light_(p); } typeof(things) t = o->kind == K_ASSET ? o->thing : NULL; if (!t || t->what != 8 || t->i < 0 || t->i >= nclothes || p->figure < 0 || p->figure >= nfig_) return;
    if (p->first < 0) p->first = p->figure; const uint8_t *q = clothes + 2 * (t->i * nfig_ + p->first); int f = (int16_t)g2(&q); if (f >= 0 && f < nfig_) p->figure = f; }
