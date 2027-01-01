/* The functions of the engine that need the parts of actors. Belongs to game.c. (c) 2026 Pascal Papara, GPL v3 */
#define G(name, least) static void g_##name(Obj *me, Val **a, int n, Val *r) { (void)me; (void)a; (void)r; if (n < least) { fail(#name ": arguments missing"); return; }
#define GP(name, least) G(name, least) Piece *p = PART(me); if (!p) return;                 /* for a component */
#define GA(name, least) G(name, least) Actor *q = ACTOR(me); if (!q) return; Piece *p = q->root; if (!p) return;      /* for an actor */
#define VEC3(f) VEC((f)[0], (f)[1], (f)[2])
#define ROT3(f) { VEC3(f) r->t = T_ROT; }
#define OBJ(e) { Obj *x_ = (e); r->t = T_OBJ; r->o = x_; }
static void give(Val *to, Val v) { assign(to, &v); drop(&v); }
static Obj *cameraman, *paint_; static int uionly;
static Val transform(const float (*m)[4]) { float a[3], t[3], s[3]; apart(m, a, t, s); Val v = make(ID("Transform")); put(&v, ID("Rotation"), rot(t)); put(&v, ID("Translation"), vec(a)); put(&v, ID("Scale3D"), vec(s)); return v; }
static void parts3(Val *v, float *a, float *t, float *s) { static const float o[3], one[3] = { 1, 1, 1 }; Val *x = part(v, ID("Translation")), *y = part(v, ID("Rotation")), *z = part(v, ID("Scale3D")); memcpy(a, x ? x->v : o, 12); memcpy(t, y ? y->v : o, 12); memcpy(s, z ? z->v : one, 12); }
/* actors */
G(K2_GetActorLocation, 0) Actor *q = ACTOR(me); float f[3] = { 0, 0, 0 }; if (q && q->root) place_(q->root, f); VEC3(f) }
GA(K2_GetActorRotation, 0) float t[3]; where(p); apart((const float (*)[4])p->w, NULL, t, NULL); ROT3(t) }
GA(GetActorScale3D, 0) VEC3(p->size) }
GA(SetActorScale3D, 1) memcpy(p->size, a[0]->v, 12); tellplace(p); }
static int swept(Piece *p, const float *to, Val *hit) {       /* moves an actor there, or until something is in the way */
    float a[3]; place_(p, a); Hit h; ray(a, to, p->type, p->block, p->a, &h); float b[3]; memcpy(b, h.hit ? h.at : to, 12); if (h.hit) for (int i = 0; i < 3; i++) b[i] += h.n[i]; worldpart(p, b, NULL, NULL); if (hit) give(hit, hitval(&h, a, to, NULL)); return !h.hit; }
GA(K2_SetActorLocation, 2) if (a[1]->i) BOOL(swept(p, a[0]->v, n > 2 ? a[2] : NULL)) else { worldpart(p, a[0]->v, NULL, NULL); BOOL(1) } q->floor = NULL; }
GA(K2_SetActorRotation, 1) worldpart(p, NULL, a[0]->v, NULL); BOOL(1) }
GA(K2_SetActorLocationAndRotation, 2) worldpart(p, a[0]->v, a[1]->v, NULL); q->floor = NULL; BOOL(1) }
GA(K2_TeleportTo, 2) worldpart(p, a[0]->v, a[1]->v, NULL); q->floor = NULL; BOOL(1) }
GA(K2_SetActorTransform, 1) float x[3], t[3], s[3]; parts3(a[0], x, t, s); worldpart(p, x, t, s); q->floor = NULL; BOOL(1) }
GA(K2_AddActorWorldOffset, 1) float x[3]; place_(p, x); for (int i = 0; i < 3; i++) x[i] += a[0]->v[i]; if (n > 1 && a[1]->i) swept(p, x, n > 2 ? a[2] : NULL); else worldpart(p, x, NULL, NULL); }
static void nudge(Piece *p, const float *by) { float m[3][4], one[3] = { 1, 1, 1 }; turned(p->turn, m, one); for (int i = 0; i < 3; i++) p->at[i] += m[i][0] * by[0] + m[i][1] * by[1] + m[i][2] * by[2]; tellplace(p); }
static void twist(Piece *p, const float *by, int before) { float m[3][4], q[3][4], o[3][4], one[3] = { 1, 1, 1 }; turned(p->turn, m, one); turned(by, q, one); for (int i = 0; i < 3; i++) m[i][3] = q[i][3] = 0; if (before) times(o, (const float (*)[4])q, (const float (*)[4])m); else times(o, (const float (*)[4])m, (const float (*)[4])q); apart((const float (*)[4])o, NULL, p->turn, NULL); tellplace(p); }
GA(K2_AddActorLocalOffset, 1) nudge(p, a[0]->v); }
GA(K2_AddActorLocalRotation, 1) twist(p, a[0]->v, 0); }
GA(K2_AddActorWorldRotation, 1) twist(p, a[0]->v, 1); }
static void axis_(Piece *p, int k, Val *r) { where(p); float f[3] = { p->w[0][k], p->w[1][k], p->w[2][k] }, l = sqrtf(dot3(f, f)); if (l > 0) for (int i = 0; i < 3; i++) f[i] /= l; VEC3(f) }
GA(GetActorForwardVector, 0) axis_(p, 0, r); }
GA(GetActorRightVector, 0) axis_(p, 1, r); }
GA(GetActorUpVector, 0) axis_(p, 2, r); }
G(GetForwardVector, 0) if (n) { n_GetForwardVector(me, a, n, r); return; } if (PART(me)) axis_(PART(me), 0, r); }
G(GetRightVector, 0) if (!n) { if (PART(me)) axis_(PART(me), 1, r); return; } float m[3][4], one[3] = { 1, 1, 1 }; turned(a[0]->v, m, one); VEC(m[0][1], m[1][1], m[2][1]) }
G(GetUpVector, 0) if (!n) { if (PART(me)) axis_(PART(me), 2, r); return; } float m[3][4], one[3] = { 1, 1, 1 }; turned(a[0]->v, m, one); VEC(m[0][2], m[1][2], m[2][2]) }
GA(GetTransform, 0) where(p); *r = transform((const float (*)[4])p->w); }
G(GetDistanceTo, 1) Actor *q = ACTOR(me), *o = a[0]->t == T_OBJ ? ACTOR(a[0]->o) : NULL; if (!q || !o) { FLT(0) return; } float x[3], y[3]; place_(q->root, x); place_(o->root, y); for (int i = 0; i < 3; i++) x[i] -= y[i]; FLT(sqrtf(dot3(x, x))) }
G(K2_DestroyActor, 0) if (me) destroy(me); }
GA(SetLifeSpan, 1) (void)p; q->dies = F(0) > 0 ? pr.time + F(0) : 0; }
G(SetActorHiddenInGame, 1) set(me, ID("bHidden"), yes(a[0]->i)); if (ACTOR(me)) ACTOR(me)->dark = a[0]->i; }
GA(SetActorEnableCollision, 1) (void)p; for (int i = 0; i < q->nparts; i++) { Piece *k = q->part[i]; if (!a[0]->i) { if (k->on < 16) k->on = k->on << 4; } else if (k->on >= 16) k->on >>= 4; queue(k); } }
GA(GetVelocity, 0) (void)p; Val *v = q->walk ? var(q->walk->o, ID("Velocity")) : NULL; if (v) VEC3(v->v) else VEC(0, 0, 0) }
static Obj *spawning(int cls, Val *t) { float x[3], y[3], s[3]; parts3(t, x, y, s); return spawn(cls, x, y, s); }
G(BeginDeferredActorSpawnFromClass, 3) r->t = T_OBJ; r->o = NULL; if (a[1]->t == T_CLASS && a[1]->i < pr.ncls) { Obj *o = spawning(a[1]->i, a[2]); if (o && n > 4 && a[4]->t == T_OBJ) set(o, ID("Owner"), obj(a[4]->o)); OBJ(o) } }
static void g_RunBehaviorTree(Obj *me, Val **a, int n, Val *r);
G(SpawnAIFromClass, 4) OBJ(NULL) if (a[1]->t != T_CLASS || a[1]->i >= pr.ncls) return; Obj *o = spawn(a[1]->i, a[3]->v, n > 4 ? a[4]->v : NULL, NULL); if (!o) return; if (n > 6 && a[6]->t == T_OBJ) set(o, ID("Owner"), obj(a[6]->o)); born(o); Obj *b = o->gone ? NULL : geto(o, ID("Controller")); if (b && a[2]->t == T_OBJ && a[2]->o) { Val t = *a[2], *q = &t, z = zero(0); g_RunBehaviorTree(b, &q, 1, &z); } OBJ(o->gone ? NULL : o) }
G(FinishSpawningActor, 1) if (a[0]->t == T_OBJ && a[0]->o) born(a[0]->o); OBJ(a[0]->t == T_OBJ ? a[0]->o : NULL) }
G(GetComponentByClass, 1) Actor *q = ACTOR(me); OBJ(NULL) for (int i = 0; q && a[0]->t == T_CLASS && i < q->nparts; i++) if (!q->part[i]->o->gone && is_a(q->part[i]->o, pr.cls[a[0]->i].name)) { OBJ(q->part[i]->o) return; } }
GA(K2_GetRootComponent, 0) OBJ(p->o) }
G(ComponentHasTag, 1) Val *v = var(me, ID("ComponentTags")); int k = 0; for (int i = 0; v && v->t == T_ARR && v->a && i < v->a->n; i++) k |= v->a->v[i].i == a[0]->i; BOOL(k) }
GA(ActorHasTag, 1) (void)p; Val *v = var(me, ID("Tags")); int k = 0; for (int i = 0; v && v->t == T_ARR && v->a && i < v->a->n; i++) k |= v->a->v[i].i == a[0]->i; BOOL(k) }
G(GetOwner, 0) Piece *p = PART(me); OBJ(p ? p->a->o : geto(me, ID("Owner"))) }
G(EnableInput, 0) Actor *q = ACTOR(me); if (q) { q->listens = 1; q->deaf = 0; } }
G(DisableInput, 0) Actor *q = ACTOR(me); if (q) { q->listens = 0; q->deaf = 1; } }
static void overlaps(Val **a, Piece *p, Actor *q, int actors, int cls) {
    Val v = zero(T_ARR); Arr *l = arr(&v); int m = p ? 1 : q ? q->nparts : 0;
    for (int i = 0; l && i < m; i++) { const Piece *x = p ? p : q->part[i]; for (int k = 0; k < x->nwith; k++) { const Piece *y = x->with[k]; Val o = obj(actors ? y->a->o : y->o); if ((cls >= 0 && !is_a(o.o, cls)) || index_of(l, &o) >= 0) continue; Val *z = room(l); if (z) *z = o; } }
    drop(a[0]); *a[0] = v; }
static int classname_(Val **a, int n, int i) { return n > i && a[i]->t == T_CLASS ? pr.cls[a[i]->i].name : -1; }
G(GetOverlappingComponents, 1) overlaps(a, PART(me), ACTOR(me), 0, -1); }
G(GetOverlappingActors, 1) overlaps(a, PART(me), ACTOR(me), 1, classname_(a, n, 1)); }
G(IsOverlappingActor, 1) Actor *o = a[0]->t == T_OBJ ? ACTOR(a[0]->o) : NULL, *q = ACTOR(me); Piece *p = PART(me); int k = 0; if (o && p) { for (int i = 0; i < p->nwith; i++) k |= p->with[i]->a == o; } else if (o && q && q->nparts) k = others(q->part[0], o); BOOL(k) }
G(SetGenerateOverlapEvents, 1) Piece *p = PART(me); if (p) { p->tells = a[0]->i; queue(p); } set(me, ID("bGenerateOverlapEvents"), yes(a[0]->i)); }
/* components */
GP(K2_GetComponentLocation, 0) float f[3]; place_(p, f); VEC3(f) }
GP(K2_GetComponentRotation, 0) float t[3]; where(p); apart((const float (*)[4])p->w, NULL, t, NULL); ROT3(t) }
GP(K2_GetComponentScale, 0) float t[3]; where(p); apart((const float (*)[4])p->w, NULL, NULL, t); VEC3(t) }
GP(K2_GetComponentToWorld, 0) where(p); *r = transform((const float (*)[4])p->w); }
GP(K2_SetRelativeLocation, 1) memcpy(p->at, a[0]->v, 12); tellplace(p); }
GP(K2_SetRelativeRotation, 1) memcpy(p->turn, a[0]->v, 12); tellplace(p); }
GP(K2_SetRelativeLocationAndRotation, 2) memcpy(p->at, a[0]->v, 12); memcpy(p->turn, a[1]->v, 12); tellplace(p); }
GP(K2_SetRelativeTransform, 1) parts3(a[0], p->at, p->turn, p->size); tellplace(p); }
GP(SetRelativeScale3D, 1) memcpy(p->size, a[0]->v, 12); tellplace(p); }
GP(K2_AddRelativeLocation, 1) for (int i = 0; i < 3; i++) p->at[i] += a[0]->v[i]; tellplace(p); }
GP(K2_AddRelativeRotation, 1) twist(p, a[0]->v, 1); }
GP(K2_AddLocalOffset, 1) nudge(p, a[0]->v); }
GP(K2_AddLocalRotation, 1) twist(p, a[0]->v, 0); }
GP(K2_AddWorldOffset, 1) float x[3]; place_(p, x); for (int i = 0; i < 3; i++) x[i] += a[0]->v[i]; worldpart(p, x, NULL, NULL); }
GP(K2_SetWorldLocation, 1) worldpart(p, a[0]->v, NULL, NULL); }
GP(K2_SetWorldRotation, 1) worldpart(p, NULL, a[0]->v, NULL); }
GP(K2_SetWorldLocationAndRotation, 2) worldpart(p, a[0]->v, a[1]->v, NULL); }
GP(K2_SetWorldTransform, 1) float x[3], t[3], s[3]; parts3(a[0], x, t, s); worldpart(p, x, t, s); }
GP(SetWorldScale3D, 1) worldpart(p, NULL, NULL, a[0]->v); }
GP(K2_DestroyComponent, 0) unpart(p); }
GP(GetAttachParent, 0) OBJ(p->up ? p->up->o : NULL) }
GP(K2_DetachFromComponent, 0) float w[3][4]; where(p); memcpy(w, p->w, sizeof w); hang(p, NULL); setworld(p, (const float (*)[4])w); }
G(SetVisibility, 1) Piece *p = PART(me); if (!p) { set(me, ID("Visibility"), whole(a[0]->i)); return; } set(me, ID("bVisible"), yes(a[0]->i)); light_(p); if (n > 1 && a[1]->i) for (int i = 0; i < p->a->nparts; i++) { Piece *u = p->a->part[i]->up; while (u && u != p) u = u->up; if (u) { set(p->a->part[i]->o, ID("bVisible"), yes(a[0]->i)); light_(p->a->part[i]); } } }
G(SetHiddenInGame, 1) set(me, ID("bHiddenInGame"), yes(a[0]->i)); if (PART(me)) light_(PART(me)); }
G(IsVisible, 0) BOOL(geti(me, ID("bVisible"), geti(me, ID("Visibility"), 0) != 1)) }
GP(SetCollisionEnabled, 1) p->on = a[0]->i; queue(p); }
GP(SetCollisionResponseToAllChannels, 1) p->block = a[0]->i == 2 ? ~0u : 0; p->notice = a[0]->i == 1 ? ~0u : 0; queue(p); }
GP(SetCollisionResponseToChannel, 2) uint32_t b = 1u << (a[0]->i & 31); p->block = a[1]->i == 2 ? p->block | b : p->block & ~b; p->notice = a[1]->i == 1 ? p->notice | b : p->notice & ~b; queue(p); }
static void impulse(Piece *p, const float *v, int direct) { where(p); float k = direct ? 1 : 1 / fmaxf(p->r * p->r * p->r * .0015f, 1); for (int i = 0; i < 3; i++) { p->vel[i] += v[i] * k; p->spin[i] += v[(i + 1) % 3] * k * .5f; } float l = sqrtf(dot3(p->vel, p->vel)); if (l > 3000) for (int i = 0; i < 3; i++) p->vel[i] *= 3000 / l; p->calm = 0; }
GP(AddImpulse, 1) if (p->limp) { int big = n > 2 && a[2]->i; float v[3]; for (int k = 0; k < 3; k++) v[k] = fmaxf(-900, fminf(900, a[0]->v[k] * (big ? 1 : 1 / 60.f))); if (!p->rag) p->rag = ragbegin(p); if (p->rag) ragpush(p->rag, NULL, v); } else impulse(p, a[0]->v, n > 2 && a[2]->i); }
GP(AddImpulseAtLocation, 1) if (p->limp) { float v[3]; for (int k = 0; k < 3; k++) v[k] = fmaxf(-900, fminf(900, a[0]->v[k] * (1 / 60.f))); if (!p->rag) p->rag = ragbegin(p); if (p->rag) ragpush(p->rag, n > 1 ? a[1]->v : NULL, v); } else impulse(p, a[0]->v, 0); }
GP(SetPhysicsLinearVelocity, 1) memcpy(p->vel, a[0]->v, 12); p->calm = 0; }
GP(SetStaticMesh, 1) const Obj *o = a[0]->t == T_OBJ ? a[0]->o : NULL; set(me, ID("StaticMesh"), obj((Obj *)o)); int k = o && o->kind == K_ASSET && o->thing && ((typeof(things))o->thing)->what == 2 ? ((typeof(things))o->thing)->i : -1; p->model = k; p->stale = 1; BOOL(1) }
G(CreateDynamicMaterialInstance, 0) for (int i = 0; i < n && i < 2; i++) if (a[i]->t == T_OBJ && a[i]->o && a[i]->o->kind == K_ASSET && a[i]->o->thing) { OBJ(a[i]->o) return; } if (!paint_) paint_ = thing(0, ID("Object"), K_ASSET, NULL); OBJ(paint_) }
G(SetVectorParameterValue, 0) }
G(SetScalarParameterValue, 0) }
G(SetMaterial, 0) }
/* walking */
static Actor *walker(Obj *o) { return PART(o) ? PART(o)->a : ACTOR(o); }
G(AddMovementInput, 1) Actor *q = walker(me); float k = n > 1 ? F(1) : 1; if (q) for (int i = 0; i < 3; i++) q->push[i] += a[0]->v[i] * k; }
G(Jump, 0) Actor *q = walker(me); if (q) q->jump = 1; }
G(StopJumping, 0) Actor *q = walker(me); if (q) q->jump = 0; }
G(LaunchCharacter, 3) Actor *q = walker(me); if (q) { memcpy(q->launch, a[0]->v, 12); q->launched = 1 | (a[1]->i ? 2 : 0) | (a[2]->i ? 4 : 0); } }
G(IsFalling, 0) Actor *q = walker(me); BOOL(q && q->mode == 3) }
G(IsMovingOnGround, 0) Actor *q = walker(me); BOOL(q && (q->mode == 1 || q->mode == 2)) }
G(IsFlying, 0) Actor *q = walker(me); BOOL(q && q->mode == 5) }
G(IsCrouching, 0) Actor *q = walker(me); BOOL(q && geti(q->o, ID("bIsCrouched"), 0)) }
G(StopMovementImmediately, 0) Actor *q = walker(me); static const float o[3]; if (q && q->walk) { memset(q->vel, 0, 12); set(q->walk->o, ID("Velocity"), vec(o)); } }
G(SetMovementMode, 1) Actor *q = walker(me); if (q) setmode(q, a[0]->i); }
G(DisableMovement, 0) Actor *q = walker(me); if (q) setmode(q, 0); }
G(GetMovementComponent, 0) Actor *q = walker(me); OBJ(q && q->walk ? q->walk->o : NULL) }
/* player, camera */
G(GetPlayerController, 0) OBJ(boss) }
G(GetPlayerPawn, 0) OBJ(player && !player->gone ? player : NULL) }
G(GetGameMode, 0) OBJ(NULL) for (int i = 0; i < pr.nactor; i++) if (is_a(pr.actor[i], ID("GameModeBase"))) OBJ(pr.actor[i]) }
G(GetController, 0) OBJ(geto(me, ID("Controller"))) }
G(K2_GetPawn, 0) OBJ(geto(me, ID("Pawn"))) }
G(GetPlayerCameraManager, 0) if (!cameraman) cameraman = thing(class_(ID("PlayerCameraManager")), ID("PlayerCameraManager"), K_ASSET, NULL); OBJ(cameraman) }
static void glance(float *t) { float d[3] = { game.at[0] - game.eye[0], game.at[1] - game.eye[1], game.at[2] - game.eye[2] }; t[0] = atan2f(d[2], sqrtf(d[0] * d[0] + d[1] * d[1])) * 180 / PI; t[1] = atan2f(d[1], d[0]) * 180 / PI; t[2] = 0; }
G(GetCameraRotation, 0) float t[3]; glance(t); ROT3(t) }
G(GetCameraLocation, 0) VEC3(game.eye) }
G(GetControlRotation, 0) Obj *c = is_a(me, ID("Controller")) ? me : geto(me, ID("Controller")); if (c == boss) ROT3(gaze) else { Val *v = var(c, ID("ControlRotation")); if (v) ROT3(v->v) else { VEC(0, 0, 0) r->t = T_ROT; } } }
G(SetControlRotation, 1) if (me == boss) memcpy(gaze, a[0]->v, 12); else set(me, ID("ControlRotation"), rot(a[0]->v)); }
static int mine(Obj *o) { return o && (o == boss || o == player); }
G(AddControllerPitchInput, 1) if (mine(me)) gaze[0] += F(0) * getf(boss, ID("InputPitchScale"), -2.5f); }
G(AddControllerYawInput, 1) if (mine(me)) gaze[1] += F(0) * getf(boss, ID("InputYawScale"), 2.5f); }
G(SetViewTargetWithBlend, 1) if (a[0]->t != T_OBJ || a[0]->o == view) return; view = a[0]->o; mixing = mixtime = n > 1 ? F(1) : 0; }
G(GetViewTarget, 0) OBJ(view) }
G(Possess, 1) if (me && a[0]->t == T_OBJ && a[0]->o) { possess(me, a[0]->o); if (me == boss) { player = view = a[0]->o; } } }
G(ResetOrientationAndPosition, 0) }
G(IsGamePaused, 0) BOOL(game.paused) }
G(SetGamePaused, 2) game.paused = a[1]->i; BOOL(1) }
G(SetGlobalTimeDilation, 2) slow = F(1); }
G(OpenLevel, 2) snprintf(game.next, sizeof game.next, "%s", chars(a[1])); }
G(QuitGame, 0) snprintf(game.next, sizeof game.next, "?quit"); }
G(GetObjectName, 1) const char *s = a[0]->t == T_OBJ && a[0]->o ? a[0]->o->name : "None"; *r = text(s, strlen(s)); }
/* what is on the way */
static int tracetype(int query) { return channels[0][query < 0 || query > 23 ? 0 : query]; }
G(LineTraceSingle, 8) Hit h; ray(a[1]->v, a[2]->v, tracetype(a[3]->i), ~0u, n > 8 && a[8]->i ? walker(me) : NULL, &h); give(a[7], hitval(&h, a[1]->v, a[2]->v, NULL)); BOOL(h.hit) }
G(SphereTraceSingle, 9) Hit h; ray(a[1]->v, a[2]->v, tracetype(a[4]->i), ~0u, n > 9 && a[9]->i ? walker(me) : NULL, &h); give(a[8], hitval(&h, a[1]->v, a[2]->v, NULL)); BOOL(h.hit) }
G(BreakHitResult, 14) static const char *const f[] = { "bBlockingHit", "bStartPenetrating", "Time", "Distance", "Location", "ImpactPoint", "Normal", "ImpactNormal", "PhysMaterial", "Actor", "Component", "BoneName", "Item", "ElementIndex", "FaceIndex", "TraceStart", "TraceEnd" };
    static int id[17], done; if (!done) { done = 1; for (int i = 0; i < 17; i++) id[i] = name_id(f[i]); } int k = 1; for (int i = 0; i < 17 && k < n; i++) { if ((i == 3 && n < 17) || (i == 13 && n < 18) || (i == 14 && n < 16)) continue; Val *v = part(a[0], id[i]); if (v) assign(a[k], v); k++; } }
/* timelines, sounds */
static void go(Obj *o, int start, int back) { if (o && o->kind == K_LINE) { Line *l = o->thing; l->back = back; if (start) l->at = back ? l->length : 0; l->on = 1; } }
static void hear(Val *s, float loud) { if (s->t == T_OBJ && s->o && s->o->kind == K_ASSET && s->o->thing && game.sound && loud > .01f) { typeof(things) t = s->o->thing; if (t->what == 1) game.sound(t->i, loud > 1 ? 1 : loud); } }
static float near_(const float *p) { float d[3] = { p[0] - game.eye[0], p[1] - game.eye[1], p[2] - game.eye[2] }, l = sqrtf(dot3(d, d)); return l < 400 ? 1 : l > 4000 ? 0 : (4000 - l) / 3600; }
#include "tunes.h"
#include "torch.h"
G(Play, 0) if (me && me->kind == K_LINE) go(me, 0, 0); else if (PART(me) && is_a(me, ID("AudioComponent"))) sing(PART(me), 0, 1); }
G(PlayFromStart, 0) go(me, 1, 0); } G(Reverse, 0) go(me, 0, 1); } G(ReverseFromEnd, 0) go(me, 1, 1); }
G(Stop, 0) if (me && me->kind == K_LINE) ((Line *)me->thing)->on = 0; else if (PART(me)) hush(PART(me)); }
#define LINE(name, least, e) G(name, least) if (!me || me->kind != K_LINE) return; Line *l = me->thing; e }
LINE(SetNewTime, 1, l->at = F(0);) LINE(SetPlaybackPosition, 1, l->at = F(0);) LINE(SetPlayRate, 1, l->rate = F(0);) LINE(SetLooping, 1, l->loop = a[0]->i;) LINE(GetPlaybackPosition, 0, FLT(l->at)) G(IsPlaying, 0) if (me && me->kind == K_LINE) { BOOL(((Line *)me->thing)->on) } else BOOL(PART(me) && voiceof(PART(me)) != NULL) } LINE(GetTimelineLength, 0, FLT(l->length))
G(PlaySound2D, 2) hear(a[1], n > 2 && a[2]->t == T_FLOAT ? F(2) : 1); }
G(PlaySoundAtLocation, 3) int k = n > 3 && a[3]->t == T_ROT ? 4 : 3; hear(a[1], near_(a[2]->v) * (n > k && a[k]->t == T_FLOAT ? F(k) : 1)); }
/* figures */
static Anim *anim(Obj *o) { return o && o->kind == K_ANIM ? o->thing : NULL; }
G(TryGetPawnOwner, 0) Anim *m = anim(me); OBJ(m ? m->p->a->o : NULL) }
G(GetOwningActor, 0) Anim *m = anim(me); OBJ(m ? m->p->a->o : NULL) }
GP(GetAnimInstance, 0) OBJ(p->play ? p->play->o : NULL) }
G(GetInstanceAssetPlayerTimeFromEndFraction, 0) Anim *m = anim(me); FLT(m ? 1 - m->time : 1) }
G(GetInstanceAssetPlayerTimeFromEnd, 0) Anim *m = anim(me); Now w; if (!m) return; now(m, m->state, &w); FLT(left(m, &w)) }
G(GetInstanceAssetPlayerTimeFraction, 0) Anim *m = anim(me); FLT(m ? m->time : 0) }
/* numbers */
G(VLerp, 3) float k = F(2), o[3]; for (int i = 0; i < 3; i++) o[i] = a[0]->v[i] + (a[1]->v[i] - a[0]->v[i]) * k; VEC3(o) }
static void rlerp(float *o, const float *a, const float *b, float k, int near) { for (int i = 0; i < 3; i++) { float d = b[i] - a[i]; o[i] = a[i] + (near ? level_(d) : d) * k; } }
G(RLerp, 3) float o[3]; rlerp(o, a[0]->v, a[1]->v, F(2), n > 3 && a[3]->i); ROT3(o) }
G(TLerp, 3) float x[2][3], t[2][3], s[2][3], o[3], k = F(2); for (int i = 0; i < 2; i++) parts3(a[i], x[i], t[i], s[i]); Val v = make(ID("Transform")); for (int i = 0; i < 3; i++) { x[0][i] += (x[1][i] - x[0][i]) * k; s[0][i] += (s[1][i] - s[0][i]) * k; } rlerp(o, t[0], t[1], k, 1); put(&v, ID("Translation"), vec(x[0])); put(&v, ID("Rotation"), rot(o)); put(&v, ID("Scale3D"), vec(s[0])); *r = v; }
G(MakeTransform, 3) Val v = make(ID("Transform")); put(&v, ID("Translation"), copy(a[0])); put(&v, ID("Rotation"), copy(a[1])); put(&v, ID("Scale3D"), copy(a[2])); *r = v; }
G(BreakTransform, 4) float x[3], t[3], s[3]; parts3(a[0], x, t, s); give(a[1], vec(x)); give(a[2], rot(t)); give(a[3], vec(s)); }
G(MakeRotator, 3) VEC(F(1), F(2), F(0)) r->t = T_ROT; }
G(BreakRotator, 4) give(a[1], num(a[0]->v[2])); give(a[2], num(a[0]->v[0])); give(a[3], num(a[0]->v[1])); }
G(Conv_RotatorToVector, 1) n_GetForwardVector(me, a, n, r); }
G(Conv_VectorToRotator, 1) const float *v = a[0]->v; VEC(atan2f(v[2], sqrtf(v[0] * v[0] + v[1] * v[1])) * 180 / PI, atan2f(v[1], v[0]) * 180 / PI, 0) r->t = T_ROT; }
G(ComposeRotators, 2) float m[3][4], q[3][4], o[3][4], t[3], one[3] = { 1, 1, 1 }; turned(a[0]->v, m, one); turned(a[1]->v, q, one); for (int i = 0; i < 3; i++) m[i][3] = q[i][3] = 0; times(o, (const float (*)[4])q, (const float (*)[4])m); apart((const float (*)[4])o, NULL, t, NULL); ROT3(t) }
G(NormalizedDeltaRotator, 2) float o[3]; for (int i = 0; i < 3; i++) o[i] = level_(a[0]->v[i] - a[1]->v[i]); ROT3(o) }
static void interp(float *o, const float *a, const float *b, float dt, float speed, int turn) { for (int i = 0; i < 3; i++) { float d = turn ? level_(b[i] - a[i]) : b[i] - a[i], k = speed <= 0 ? 1 : dt * speed; o[i] = a[i] + d * (k > 1 ? 1 : k < 0 ? 0 : k); } }
G(FInterpTo, 4) float k = F(3) <= 0 ? 1 : F(2) * F(3); FLT(F(0) + (F(1) - F(0)) * (k > 1 ? 1 : k < 0 ? 0 : k)) } G(VInterpTo, 4) float o[3]; interp(o, a[0]->v, a[1]->v, F(2), F(3), 0); VEC3(o) } G(RInterpTo, 4) float o[3]; interp(o, a[0]->v, a[1]->v, F(2), F(3), 1); ROT3(o) }
G(Divide_VectorFloat, 2) float k = F(1); k = k != 0 ? 1 / k : 0; VEC(a[0]->v[0] * k, a[0]->v[1] * k, a[0]->v[2] * k) } G(Multiply_VectorInt, 2) float k = F(1); VEC(a[0]->v[0] * k, a[0]->v[1] * k, a[0]->v[2] * k) } G(Conv_FloatToVector, 1) float k = F(0); VEC(k, k, k) }
G(EqualEqual_VectorVector, 2) int k = 1; for (int i = 0; i < 3; i++) k &= fabsf(a[0]->v[i] - a[1]->v[i]) <= (n > 2 ? F(2) : 1e-4f); BOOL(k) } G(NotEqual_VectorVector, 2) int k = 1; for (int i = 0; i < 3; i++) k &= fabsf(a[0]->v[i] - a[1]->v[i]) <= (n > 2 ? F(2) : 1e-4f); BOOL(!k) }
G(Cross_VectorVector, 2) float o[3]; cross3(o, a[0]->v, a[1]->v); VEC3(o) } G(NegateVector, 1) VEC(-a[0]->v[0], -a[0]->v[1], -a[0]->v[2]) } G(NegateRotator, 1) VEC(-a[0]->v[0], -a[0]->v[1], -a[0]->v[2]) r->t = T_ROT; } G(VSizeSquared, 1) FLT(dot3(a[0]->v, a[0]->v)) }
G(RandomUnitVector, 0) float z = chance() * 2 - 1, t = chance() * 2 * PI, k = sqrtf(1 - z * z); VEC(cosf(t) * k, sinf(t) * k, z) }
G(SelectVector, 3) const float *v = a[a[2]->i ? 0 : 1]->v; VEC3(v) } G(SelectObject, 3) OBJ(a[a[2]->i ? 0 : 1]->o) }
G(EqualEqual_ByteByte, 2) BOOL(a[0]->i == a[1]->i) } G(NotEqual_ByteByte, 2) BOOL(a[0]->i != a[1]->i) } G(Add_ByteByte, 2) INT((a[0]->i + a[1]->i) & 255) } G(Conv_IntToByte, 1) INT(a[0]->i & 255) } G(EqualEqual_BoolBool, 2) BOOL(!a[0]->i == !a[1]->i) } G(NotEqual_BoolBool, 2) BOOL(!a[0]->i != !a[1]->i) }
G(DegSin, 1) FLT(sinf(F(0) * PI / 180)) } G(DegCos, 1) FLT(cosf(F(0) * PI / 180)) } G(DegAtan2, 2) FLT(atan2f(F(0), F(1)) * 180 / PI) } G(MultiplyMultiply_FloatFloat, 2) FLT(powf(F(0), F(1))) } G(FFloor, 1) INT((int)floorf(F(0))) } G(Multiply_IntFloat, 2) FLT(F(0) * F(1)) } G(NearlyEqual_FloatFloat, 2) BOOL(fabsf(F(0) - F(1)) <= (n > 2 ? F(2) : 1e-6f)) }
G(Conv_IntToText, 1) char s[16]; *r = text(s, sprintf(s, "%d", a[0]->i)); } G(Conv_FloatToText, 1) char s[40]; int k = n > 5 && a[5]->t == T_INT ? a[5]->i : 2; *r = text(s, snprintf(s, sizeof s, "%.*f", k < 0 || k > 6 ? 2 : k, (double)F(0))); } G(Conv_TextToString, 1) *r = copy(a[0]); } G(Conv_NameToText, 1) const char *s = chars(a[0]); *r = text(s, strlen(s)); } G(Conv_StringToName, 1) int i = name_id(chars(a[0])); r->t = T_NAME; r->i = i < 0 ? none : i; }
static Val colour4(float x, float y, float z, float w) { Val v = make(ID("LinearColor")); put(&v, ID("R"), num(x)); put(&v, ID("G"), num(y)); put(&v, ID("B"), num(z)); put(&v, ID("A"), num(w)); return v; }
static float cf(Val *v, int k) { return k == 0 ? field(v, ID("R"), 1) : k == 1 ? field(v, ID("G"), 1) : k == 2 ? field(v, ID("B"), 1) : field(v, ID("A"), 1); }
G(Conv_VectorToLinearColor, 1) *r = colour4(a[0]->v[0], a[0]->v[1], a[0]->v[2], 1); } G(Conv_ColorToLinearColor, 1) *r = colour4(powf(cf(a[0], 0) / 255, 2.2f), powf(cf(a[0], 1) / 255, 2.2f), powf(cf(a[0], 2) / 255, 2.2f), cf(a[0], 3) / 255); } G(MakeColor, 4) *r = colour4(F(0), F(1), F(2), F(3)); }
G(LinearColorLerp, 3) float o[4], k = F(2); for (int i = 0; i < 4; i++) o[i] = cf(a[0], i) + (cf(a[1], i) - cf(a[0], i)) * k; *r = colour4(o[0], o[1], o[2], o[3]); } G(GetLinearColorValue, 0) *r = colour4(1, 1, 1, 1); }
/* a span of time counts in seconds here */
G(MakeTimespan, 4) Val v = make(ID("Timespan")); put(&v, ID("Ticks"), num(F(0) * 86400 + F(1) * 3600 + F(2) * 60 + F(3) + (n > 4 ? F(4) / 1000 : 0))); *r = v; }
G(BreakTimespan, 5) float s = field(a[0], ID("Ticks"), 0); int k = (int)s; give(a[1], whole(k / 86400)); give(a[2], whole(k / 3600 % 24)); give(a[3], whole(k / 60 % 60)); give(a[4], whole(k % 60)); if (n > 5) give(a[5], whole((int)((s - k) * 1000))); }
G(FromSeconds, 1) Val v = make(ID("Timespan")); put(&v, ID("Ticks"), num(F(0))); *r = v; }
G(MakeVector2D, 2) Val v = make(ID("Vector2D")); put(&v, ID("X"), num(F(0))); put(&v, ID("Y"), num(F(1))); *r = v; } G(BreakVector2D, 3) give(a[1], num(field(a[0], ID("X"), 0))); give(a[2], num(field(a[0], ID("Y"), 0))); }
#include "streams.h"
#include "minds.h"
/* what lies above the picture */
#include "panes.h"
#include "more.h"
#include "sparks.h"
#undef E
#define E(x) { #x, g_##x }
static const struct { const char *name; Native f; } more[] = {
    E(K2_GetActorLocation), E(K2_GetActorRotation), E(GetActorScale3D), E(SetActorScale3D), E(K2_SetActorLocation), E(K2_SetActorRotation), E(K2_SetActorLocationAndRotation),
    E(K2_TeleportTo), E(K2_SetActorTransform), E(K2_AddActorWorldOffset), E(K2_AddActorLocalOffset), E(K2_AddActorLocalRotation), E(K2_AddActorWorldRotation), E(GetActorForwardVector),
    E(GetActorRightVector), E(GetActorUpVector), E(GetForwardVector), E(GetRightVector), E(GetUpVector), E(GetTransform), E(GetDistanceTo), E(K2_DestroyActor), E(SetLifeSpan),
    E(SetActorHiddenInGame), E(SetActorEnableCollision), E(GetVelocity), E(BeginDeferredActorSpawnFromClass), E(FinishSpawningActor), E(SpawnAIFromClass), E(GetComponentByClass), E(K2_GetRootComponent),
    E(ActorHasTag), E(ExecuteConsoleCommand), { "SetAllPhysicsLinearVelocity", g_SetPhysicsLinearVelocity }, E(ComponentHasTag), E(FindPathToLocationSynchronously), E(FindPathToActorSynchronously), E(IsPartial), E(IsStringPulled), E(GetOwner), E(EnableInput), E(DisableInput), E(GetOverlappingComponents), E(GetOverlappingActors), E(IsOverlappingActor), E(SetGenerateOverlapEvents), E(K2_GetComponentLocation), E(K2_GetComponentRotation),
    E(K2_GetComponentScale), E(K2_GetComponentToWorld), E(K2_SetRelativeLocation), E(K2_SetRelativeRotation), E(K2_SetRelativeLocationAndRotation), E(K2_SetRelativeTransform),
    E(SetRelativeScale3D), E(K2_AddRelativeLocation), E(K2_AddRelativeRotation), E(K2_AddLocalOffset), E(K2_AddLocalRotation), E(K2_AddWorldOffset), E(K2_SetWorldLocation),
    E(K2_SetWorldRotation), E(K2_SetWorldLocationAndRotation), E(K2_SetWorldTransform), E(SetWorldScale3D), E(K2_DestroyComponent), E(GetAttachParent), 
    E(K2_DetachFromComponent), E(SetVisibility), E(SetHiddenInGame), E(IsVisible), E(SetCollisionEnabled), E(SetCollisionResponseToAllChannels), E(SetCollisionResponseToChannel),
    E(AddImpulse), E(AddImpulseAtLocation), E(SetPhysicsLinearVelocity), E(SetStaticMesh), E(CreateDynamicMaterialInstance), E(SetVectorParameterValue),
    E(SetScalarParameterValue), E(SetMaterial), E(AddMovementInput), E(Jump), E(StopJumping), E(LaunchCharacter), E(IsFalling), E(IsMovingOnGround), E(IsFlying), E(IsCrouching),
    E(StopMovementImmediately), E(SetMovementMode), E(DisableMovement), E(GetMovementComponent), E(GetPlayerController), E(GetPlayerPawn), E(GetGameMode), E(GetController),
    E(K2_GetPawn), E(GetPlayerCameraManager), E(GetCameraRotation), E(GetCameraLocation), E(GetControlRotation), E(SetControlRotation), E(AddControllerPitchInput), E(AddControllerYawInput),
    E(SetViewTargetWithBlend), E(GetViewTarget), E(Possess), E(ResetOrientationAndPosition), E(IsGamePaused), E(SetGamePaused), E(SetGlobalTimeDilation), E(OpenLevel), E(SetIntensity), E(SetAttenuationRadius), E(SetOuterConeAngle), E(FadeIn), E(FadeOut), E(AdjustVolume), E(SetVolumeMultiplier), E(SetPitchMultiplier), E(SetSound), E(LoadStreamLevel), E(UnloadStreamLevel), E(GetStreamingLevel), E(SetShouldBeLoaded), E(SetShouldBeVisible), E(IsLevelLoaded), E(IsLevelVisible), E(IsStreamingStatePending), E(GetWorldAssetPackageFName), E(QuitGame),
    E(GetObjectName), E(LineTraceSingle), E(SphereTraceSingle), E(BreakHitResult), E(Play), E(PlayFromStart), E(Reverse), E(ReverseFromEnd), E(Stop), E(SetNewTime), E(SetPlaybackPosition),
    E(SetPlayRate), E(SetLooping), E(GetPlaybackPosition), E(IsPlaying), E(GetTimelineLength), E(PlaySound2D), E(PlaySoundAtLocation), E(TryGetPawnOwner), E(GetOwningActor),
    E(GetAnimInstance), E(GetInstanceAssetPlayerTimeFromEndFraction), E(GetInstanceAssetPlayerTimeFromEnd), E(GetInstanceAssetPlayerTimeFraction), E(VLerp), E(RLerp), E(TLerp),
    E(MakeTransform), E(BreakTransform), E(MakeRotator), E(BreakRotator), E(Conv_RotatorToVector), E(Conv_VectorToRotator), E(ComposeRotators), E(NormalizedDeltaRotator), E(FInterpTo),
    E(VInterpTo), E(RInterpTo), E(Divide_VectorFloat), E(Multiply_VectorInt), E(Conv_FloatToVector), E(EqualEqual_VectorVector), E(NotEqual_VectorVector), E(Cross_VectorVector),
    E(NegateVector), E(NegateRotator), E(VSizeSquared), E(RandomUnitVector), E(SelectVector), E(SelectObject), E(EqualEqual_ByteByte), E(NotEqual_ByteByte), E(Add_ByteByte),
    E(Conv_IntToByte), E(EqualEqual_BoolBool), E(NotEqual_BoolBool), E(DegSin), E(DegCos), E(DegAtan2), E(MultiplyMultiply_FloatFloat), E(FFloor), E(Multiply_IntFloat), E(NearlyEqual_FloatFloat),
    E(Conv_IntToText), E(Conv_FloatToText), E(Conv_TextToString), E(Conv_NameToText), E(Conv_StringToName), E(Conv_VectorToLinearColor), E(Conv_ColorToLinearColor), E(MakeColor),
    E(LinearColorLerp), E(GetLinearColorValue), E(MakeTimespan), E(BreakTimespan), E(FromSeconds), E(MakeVector2D), E(BreakVector2D), E(GetBlackboard), E(UseBlackboard), E(RunBehaviorTree),
    E(Create), E(AddToViewport), E(RemoveFromParent), E(IsInViewport), E(SetInputMode_UIOnlyEx), E(SetInputMode_GameAndUIEx), E(SetInputMode_GameOnly), E(GetViewportSize),
    E(SetPositionInViewport), E(PlayAnimation), E(StopAnimation), E(IsAnimationPlaying), E(RemoveAllWidgets), E(GetAllWidgetsOfClass), E(GetUserWidgetObject), E(SetText), E(GetText), E(SetPercent), E(SetIsEnabled), E(SetRenderOpacity),
    E(SetColorAndOpacity), E(SetFillColorAndOpacity), E(SetBackgroundColor), E(SetBrushColor), E(SetActiveWidgetIndex), E(IsHovered), E(SetValueAsVector), E(GetValueAsVector), E(SetValueAsObject), E(GetValueAsObject), E(SetValueAsBool), E(GetValueAsBool), E(SetValueAsFloat),
    E(GetValueAsFloat), E(SetValueAsInt), E(GetValueAsInt), E(SetValueAsEnum), E(GetValueAsEnum), E(SetValueAsName), E(GetValueAsName), E(SetValueAsRotator), E(GetValueAsRotator),
    E(SetBlackboardValueAsVector), E(GetBlackboardValueAsVector), E(SetBlackboardValueAsObject), E(GetBlackboardValueAsObject), E(SetBlackboardValueAsBool), E(GetBlackboardValueAsBool), E(SetBlackboardValueAsFloat), E(GetBlackboardValueAsFloat), E(SetBlackboardValueAsInt), E(GetBlackboardValueAsInt), E(SetBlackboardValueAsEnum), E(GetBlackboardValueAsEnum), E(SetBlackboardValueAsName), E(GetBlackboardValueAsName), E(SetBlackboardValueAsRotator), E(GetBlackboardValueAsRotator), E(SetBlackboardValueAsString), E(GetBlackboardValueAsString), E(SetBlackboardValueAsClass), E(GetBlackboardValueAsClass), E(SetValueAsString), E(GetValueAsString), E(SetValueAsClass), E(GetValueAsClass),
    E(GetBlackboardValueAsActor), E(ClearBlackboardValue), E(ClearValue), E(IsVectorValueSet), E(FinishExecute), E(FinishAbort), E(StopLogic), E(RestartLogic), E(CreateMoveToProxyObject), E(MoveToActor), E(MoveToLocation), E(SimpleMoveToActor), E(SimpleMoveToLocation), E(StopMovement), E(GetCurrentlyPerceivedActors), E(GetPerceivedActors), E(GetKnownPerceivedActors), E(GetPerceivedHostileActors), E(GetRandomReachablePointInRadius), E(K2_GetRandomReachablePointInRadius), E(K2_GetRandomPointInNavigableRadius), E(GetRandomPointInNavigableRadius),
    E(PlayAnimMontage), E(CreateProxyObjectForPlayMontage), E(Montage_Play), E(StopAnimMontage), E(Montage_Stop), E(Montage_JumpToSection), E(GetCurrentMontage), E(GetCurrentActiveMontage), E(Montage_IsPlaying),
    E(IsAnyMontagePlaying), E(GetSocketLocation), E(GetSocketRotation), E(GetSocketTransform), E(DoesSocketExist), E(K2_AttachTo), E(K2_AttachToComponent), E(K2_AttachRootComponentTo),
    E(K2_AttachRootComponentToActor), E(K2_AttachToActor), E(DetachFromParent), E(DetachRootComponentFromParent), E(K2_DetachFromActor), E(AddComponent), E(BoxTraceSingle),
    E(BoxTraceSingleForObjects), E(BoxTraceMulti), E(BoxTraceMultiForObjects), E(LineTraceMulti), E(LineTraceSingleForObjects), E(SphereTraceSingleForObjects), E(SphereTraceMultiForObjects),
    E(GetHitResultUnderCursorByChannel), E(ApplyDamage), E(ApplyPointDamage), E(ApplyRadialDamage), E(GetObjectClass), E(EqualEqual_ClassClass), E(NotEqual_ClassClass), E(IsValidClass),
    E(ClassIsChildOf), E(DoesImplementInterface), E(GetAllActorsWithInterface), E(GetGameInstance), E(GetCharacterOwner), E(GetPawnOwner), E(GetOwningPlayerPawn), E(GetOwningPlayer),
    E(GetOwningPawn), E(GetInputAxisValue), E(GetInputAxisKeyValue), E(GetInputAnalogKeyState), E(GetInputMouseDelta), E(SetInputMode_GameAndUI), E(SetInputMode_UIOnly), E(SetCapsuleHalfHeight),
    E(SetCapsuleSize), E(SetCapsuleRadius), E(SetBoxExtent), E(SetSphereRadius), E(SetCollisionObjectType), E(GetCollisionObjectType), E(IsAnySimulatingPhysics), E(IsSimulatingPhysics),
    E(SetOwnerNoSee), E(SetOnlyOwnerSee), E(SetSimulatePhysics), E(SetAllBodiesSimulatePhysics), E(SetAllBodiesBelowSimulatePhysics), E(GetChildrenComponents), E(StopMovementKeepPathing),
    E(FInterpTo_Constant), E(VInterpTo_Constant), E(RInterpTo_Constant), E(EqualEqual_RotatorRotator), E(MakeRotFromX), E(MakeRotFromZ), E(RandomRotator), E(RandomUnitVectorInCone),
    E(MirrorVectorByNormal), E(Multiply_RotatorInt), E(DegAcos), E(DegAsin), E(GetGlobalTimeDilation), E(SetBrushFromTexture), E(SetBrush), E(SetRenderCustomDepth), E(SetAvoidanceEnabled),
    E(SetCastShadow), E(SetLinearDamping), E(SetAngularDamping), E(DrawDebugLine), E(SetShadowColorAndOpacity), E(SetRenderAngle), E(SetInterpolationSpeed), E(PlayWorldCameraShake),
    E(SpawnEmitterAtLocation), E(SpawnEmitterAttached), E(SpawnDecalAtLocation), E(SpawnDecalAttached), E(SetSkeletalMesh), E(ActivateSystem), E(DeactivateSystem), E(SetTemplate), E(SetActive), E(Activate), E(Deactivate), E(SetConstraintMode), E(SetBrushFromMaterial), E(SetDecalMaterial),
    E(SetEnableGravity), E(SetBeamTargetPoint), E(SetBeamTargetTangent), E(SetBeamSourceTangent), E(SetFloatPropertyByName), E(SetObjectPropertyByName), E(SetBytePropertyByName),
    E(SetIntPropertyByName), E(SetBoolPropertyByName), E(SetNamePropertyByName), E(SetVectorPropertyByName), E(SetRotatorPropertyByName), E(SetStringPropertyByName), E(SetTextPropertyByName),
    E(SetClassPropertyByName), E(SetStructurePropertyByName), E(SetLinearColorPropertyByName),
    { "SetActorRotation", g_K2_SetActorRotation }, { "LineTraceMulti_NEW", g_LineTraceMulti }, { "SphereTraceSingle_NEW", g_SphereTraceSingle },
    { "RemoveFromViewport", g_RemoveFromParent }, { "GetPlayerCharacter", g_GetPlayerPawn }, { "GetAnimAssetPlayerTimeFromEndFraction", g_GetInstanceAssetPlayerTimeFromEndFraction }, { "GetRelevantAnimTimeRemaining", g_GetInstanceAssetPlayerTimeFromEnd }, { "LineTraceSingle_NEW", g_LineTraceSingle }, { "K2_GetActorTransform", g_GetTransform } };
static Native game_native(const char *s) { for (unsigned i = 0; i < sizeof more / sizeof *more; i++) if (!strcmp(more[i].name, s)) return more[i].f; return NULL; }
