/* The demo of Kingpin on the engine of Quake II: what the figures, things and weapons do. All of it is
 * written anew after what the demo's own data and its manual say; nothing is from the original
 * program. GPL-2.0-or-later. */
#ifndef K_LOCAL_H
#define K_LOCAL_H
#include "../../engine/quake2/game/g_local.h"

enum { K_NONE, K_THUG, K_PUNK, K_RUNT, K_BITCH, K_SITTER, K_DOG, K_KINDS };   /* 1 to 5: as in r_main.c */
enum { ARM_PISTOL, ARM_MELEE, ARM_SHOTGUN, ARM_TOMMY, ARM_BITE };
enum { DO_STAND, DO_WALK, DO_WARN, DO_FIGHT, DO_SEARCH, DO_FLEE, DO_FOLLOW, DO_HOLD, DO_SCRIPT, DO_SIT, DO_DEAD, DO_HOME };

/* movements by what they are for: k_cast.c knows how each kind calls them */
enum { A_NONE, A_STAND, A_TALK, A_YES, A_NO, A_INSULT, A_WALK, A_RUN, A_WALKSHOOT, A_RUNSHOOT, A_RUNMELEE, A_DRAW, A_SHOOT, A_RELOAD,
	A_READY, A_MELEE, A_SIT, A_JUMPUP, A_EVADE, A_SIDE_L, A_SIDE_R,
	A_PAIN_HEAD, A_PAIN_CHEST, A_PAIN_RARM, A_PAIN_LARM, A_PAIN_RLEG, A_PAIN_LLEG, A_DEATH, A_COUNT };

typedef struct { char name[20]; short first, last; } move_t;
typedef struct { int count; move_t *move; } moves_t;
const moves_t *K_Moves (const char *model);                 /* of a model, from its .anm */
const move_t *K_Move (const moves_t *m, const char *name);

extern vec3_t k_hit;                /* where the last damage came in: T_Damage() */
extern int k_hitPlace;

/* k_cast.c */
void K_CastSpawn (edict_t *self);
void K_CastPrecache (int kind, int arm, int skins);
qboolean K_See (edict_t *a, edict_t *b);
void K_Say (edict_t *self, const char *sound, float quiet);
void K_Act (edict_t *self, int act);
void K_Angry (edict_t *self, edict_t *enemy, qboolean friends);
qboolean K_Hostile (edict_t *self, edict_t *other);
void K_Noise (edict_t *who, float radius);
void K_TalkForget (void);
void K_Frame (void);                /* once per picture of the server */
void K_CastUse (edict_t *self, edict_t *other, edict_t *activator);
void K_GangSave (edict_t *player);
void K_GangLoad (edict_t *player);
qboolean K_Search (edict_t *player);
int K_DamagePlace (edict_t *targ, vec3_t point, int damage);
/* k_nav.c */
void K_NavLoad (void);
qboolean K_NavPath (edict_t *self, const vec3_t to);
qboolean K_NavAway (edict_t *self, const vec3_t from);
/* k_talk.c */
void K_TalkSpawn (edict_t *self);
void K_Talk (edict_t *player, qboolean friendly);
void K_TalkIdle (edict_t *self);
void K_Order (edict_t *player, int order);
edict_t *K_TalkTo (edict_t *player);
/* k_ents.c */
void K_Activate (edict_t *player);
void K_CutThink (edict_t *player);
qboolean K_CutStart (edict_t *camera);
void K_CutEnd (edict_t *player);
void K_Debris (edict_t *self, const char *type, int count);
/* k_weapon.c */
void K_Reload (edict_t *player);
void K_Bullet (edict_t *self, vec3_t start, vec3_t dir, int damage, int kick, float spread, int count, int mod);
void K_WeaponPrecache (void);
/* k_shop.c */
qboolean K_ShopKey (edict_t *player, int key);
void K_ShopOpen (edict_t *player, edict_t *keeper);
void K_ShopLayout (edict_t *player);
/* k_hud.c */
void K_SetStats (edict_t *ent);
qboolean K_Command (edict_t *ent, const char *cmd);

int Com_sprintf2 (char *s, int size, const char *format, ...);
void K_WeaponUp (edict_t *e);
void K_Pull (edict_t *p, float forward);
qboolean K_Spawn (edict_t *ent);
void K_WorldSpawn (void);
qboolean K_ChangeLevel (edict_t *self);
void K_DoorSounds (edict_t *e);
void K_DoorAway (edict_t *self, edict_t *who);
extern const char k_statusbar[];
#define KP(e) (&(e)->kp)
#define PLAYER (&g_edicts[1])
#define MODEL(k) (kinds[k])
/* k_multi.c */
edict_t *K_Near (edict_t *self);
void K_PlayerBody (edict_t *player);
void K_PlayerFrame (edict_t *player);
void K_MultiSpawn (void);
qboolean K_Begin (edict_t *player, vec3_t at);
const char *K_Body (int kind);
const char *K_WeaponModel (int kind, int arm);
int K_NavCount (void);
void K_NavPlace (int n, vec3_t at);
enum { S_READY, S_FIRE, S_RELOAD, S_DOWN, S_UP };       /* what a weapon does */
extern const char *const k_kinds[K_KINDS];
qboolean K_NoWeapons (void);        /* a bar or the shop */
void K_Text (edict_t *player, const char *text);
#endif
