/* What g_local.h needs of it. GPL-2.0-or-later. */
#define K_PATH 24
enum { M_ROF = 1, M_RELOAD = 2, M_MAGNUM = 4, M_COOL = 8 };           /* additions to the pistol */
enum { W_NONE, W_PIPE, W_CROWBAR, W_PISTOL, W_SILENCED, W_SHOTGUN, W_FLAME };
typedef struct {
	/* keys of the levels */
	char *name, *localteam, *scriptname, *artskins, *type, *target2, *guard_target, *leader_target, *item;
	int group, moral, cash, aiflags, option, key, skin, lightit, fxdensity;
	float reactdelay, duration, alphalevel, firetype, deadticks, guard_radius, scale, noisedelay;
	vec3_t cameraorigin, cameraangle, cameravel, cameravelrel;
	/* state */
	int kind, arm, clothes, state, act, first, last, frame, once, next, clip, burst, script, talked, hurt, searched, shown, hired;
	float until, angry, lastSeen, talkUntil, shootAt, stuck, turn, idleAt, pathAt, born, fireUntil, noticed;
	vec3_t home, seenAt, goal, last_origin;
	float homeYaw;
	edict_t *leader, *with, *fear;
	short path[K_PATH][3];
	int paths, at;
} kp_t;

typedef struct { edict_t *keeper; int at, held; } kshop_t;
typedef struct {        /* what goes along from level to level */
	int cash, clip, clipShotgun, mods, silencer, used, light, flags;
	struct { int kind, arm, clothes, health, max_health, script; char name[16]; } gang[2];
	int story;          /* bits: k_talk.c */
	int deaths;
} kpers_t;
