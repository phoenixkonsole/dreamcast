/* Up to two players at one console. GPL-2.0-or-later. */
#ifndef JK_SPLIT_H
#define JK_SPLIT_H
#define JK_PLAYERS 2                    /* four were possible, but far too slow */
/* ---- jediknight/sys/jk_pad.cpp */
enum { JK_ACT_WEAPON = 1, JK_ACT_STYLE = 2, JK_ACT_BACTA = 4, JK_ACT_PUSH = 8, JK_ACT_USEITEM = 16, JK_ACT_NEXTITEM = 32,
	JK_ACT_PREVFORCE = 64, JK_ACT_NEXTFORCE = 128, JK_ACT_JOIN = 256 };
extern float jk_view[JK_PLAYERS][3];    /* where player 2 looks */
int JK_Players( void );                 /* 1 or 2: what the menu says */
int JK_Versus( void );
void JK_PadCmd( int n, usercmd_t *cmd );
extern "C" int jk_scene;               /* 1: a scene is shown, every controller may skip it */
int JK_PadActions( int n );             /* JK_ACT_* since the last call */

/* ---- jediknight/sys/jk_sound.cpp */
void JK_Ears( int player, int players, int ent, const vec3_t origin, vec3_t axis[3] );

/* ---- jk_split.cpp, in the game */
struct gentity_s;
struct gentity_s *JK_Local( int n );    /* player 2 is 1, NULL: not there */
int JK_LocalPower( int n );             /* the chosen force power: index of showPowers */
int JK_LocalItem( int n );
int JK_Score( int n );
qboolean JK_Split( void );              /* several pictures now */
qboolean JK_SkyWanted( void );          /* somebody saw the sky just now; if not, what lies behind the level is left out */
void JK_DrawSkies( void );              /* what lies behind the level, for each picture */
void JK_SkyChecked( int n );            /* after the picture of the level */
void JK_SplitFrame( void );
/* saved games: player 2 is not among the figures there, only what it owns */
int JK_SaveSkip( struct gentity_s *ent );   /* 1: player 2, 2: its saber */
qboolean JK_SaveBusy( void );
void JK_SaveLocals( void );
void JK_LoadLocals( void );
void JK_SaveAnims( void );
void JK_LoadAnims( int *now );
qboolean JK_LocalThink( struct gentity_s *self );
qboolean JK_PlayerDead( struct gentity_s *self );       /* player 1: qtrue if it goes on */
void JK_LocalDied( struct gentity_s *self, struct gentity_s *attacker );
qboolean JK_NoHarm( struct gentity_s *targ, struct gentity_s *attacker );
extern struct gentity_s *jk_cmdSelf;    /* who gives a command that is made for player 1 */
#endif
