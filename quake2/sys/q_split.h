/* More players at one console. Player 1 is the client of the original; the others are clients that only
 * the server has: q_split.c. What they see is drawn by q_view.c, their controllers are read in q_pad.c.
 * GPL-2.0-or-later. */
#ifndef Q_SPLIT_H
#define Q_SPLIT_H
#define SPLITS 4
typedef struct {
	player_state_t ps, old;         /* the last two pictures of the server */
	pmove_state_t now;              /* where he is this moment */
	vec3_t angles;                  /* what his stick has turned so far */
	int act;                        /* SPLIT_* that are held down */
	float lookX, lookY;
	char layout[1024], center[256], note[64];
	int centerTime, noteTime;       /* until when, Sys_Milliseconds() */
	int inventory[MAX_ITEMS];
} split_t;
extern split_t splits[SPLITS];
enum { SPLIT_FORWARD = 1, SPLIT_BACK = 2, SPLIT_LEFT = 4, SPLIT_RIGHT = 8, SPLIT_UP = 16, SPLIT_DOWN = 32, SPLIT_ATTACK = 64, SPLIT_USE = 128 };

/* q_split.c */
void Split_Init (void);
int Split_Count (void);             /* how many play here now, at least 1 */
qboolean Split_Alone (void);        /* several, and nobody from outside: the game may stop */
void Split_Reserve (void);          /* SV_InitGame() */
void Split_Think (int msec);        /* SV_Frame() */
void Split_Sent (int n);
void Split_Message (int n, byte *data, int size);
void Split_Note (int n, const char *text);
void Split_Command (int n, const char *text);
void Split_Areas (const vec3_t at, byte *bits);
int Split_Score (int n, char *name, int size);
int Split_Rules (void);             /* 1 deathmatch, 2 together */
/* q_view.c */
extern int split_view;              /* whose view is made: 1 to 4, 0 = there is only one */
extern int split_shown;             /* how many pictures there are now */
qboolean Split_Render (void);
int Split_Ears (float at[][3]);
/* r_main.c: pictures and views go there; points of the screen, and how many of them one of viddef takes */
void R_Window (int x, int y, int w, int h, float scale);
#endif
