/*
 * Split screen for up to four players at one console (not in the original game).
 *
 * There is one connection only, that of client 0. The players 1 to 3 are clients of the server
 * without a connection: the server puts their playerStates next to the snapshot of client 0, which
 * holds what any of the players can see, and takes their commands straight from the client. The cgame
 * keeps one cg_t per player and draws one view after the other.
 * GPL-3.0-or-later, like the engine.
 */
#ifndef RT_SPLIT_H
#define RT_SPLIT_H

#define MAX_SPLIT 4

typedef struct {
	int players;                /* 1 .. MAX_SPLIT; player n is client n */
	int view;                   /* whose cg_t the cgame works with; 0 outside of the loop over the views */
	int menu[MAX_SPLIT];        /* set by the cgame: the controller moves in a menu, not in the world */
	float recoil[MAX_SPLIT];    /* set by the cgame, taken by the next command */
} rtSplit_t;
extern rtSplit_t rtSplit;

/* server */
struct playerState_s;
struct usercmd_s;
int SV_SplitJoin( void );                       /* number of the new player, -1 if there is no room */
void SV_SplitLeave( void );                     /* the last one goes */
int SV_SplitPlayerState( int player, int messageNum, struct playerState_s *ps );
const char *SV_SplitServerCommand( int player );        /* the next one for this player, NULL if none */
void SV_SplitThink( int player, struct usercmd_s *cmd );
void SV_SplitClientCommand( int player, const char *text );

/* client */
void CL_SplitCommands( void );                  /* after the command of client 0 */
int CL_SplitUserCmd( int player, int cmdNumber, struct usercmd_s *cmd );
void CL_SplitUserCmdValue( int player, int weapon, int flags, float sensitivity, int ident );
void CL_SplitSendCommand( int player, const char *text );
void CL_SplitFirst( int socket );               /* somebody presses a button in the menu before a level */
int CL_SplitSocket( void );                     /* where the controller of player 1 is, -1: not known yet */
void CL_SplitInit( void );

/* the state of a controller, from the platform layer; bits of RT_BTN_* */
enum { RT_BTN_A = 1, RT_BTN_B = 2, RT_BTN_X = 4, RT_BTN_Y = 8, RT_BTN_START = 16, RT_BTN_UP = 32, RT_BTN_DOWN = 64,
	RT_BTN_LEFT = 128, RT_BTN_RIGHT = 256, RT_BTN_L = 512, RT_BTN_R = 1024 };
typedef struct {
	int connected, buttons;
	float x, y;                 /* the stick, -1 .. 1, right and down are positive */
} rtPad_t;
extern rtPad_t rtPads[MAX_SPLIT];       /* by socket */
#endif
