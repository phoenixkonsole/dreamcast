// Two to four consoles in one race. Every console drives its own car with the whole physics and tells the others
// where it is; the one that invited also drives the computer's cars and passes everything on.
// (c) 2026 Pascal Papara. MIT licence, see ../LICENSE.
#ifndef NET_H
#define NET_H
#include "sim.h"
#ifdef __cplusplus
extern "C" {
#endif

#define NET_PORT 24305                  // UDP, of the console that invites
#define NET_CARS 4
#define NET_HOSTS 5

typedef struct { int track,laps,rivals,level,car[2]; } NetRace;         // what is driven; everyone takes one of two cars
typedef struct { uint8_t ip[4]; uint16_t port; int players,busy,other; NetRace race; int heard; } NetHost;     // other: another disc
enum { NET_OFF,NET_SEARCH,NET_LOBBY,NET_LOAD,NET_RACE,NET_LOST };

typedef struct
{
  int stage,host;                       // NET_...; host: this console invited
  int me,players;                       // number of the own car, and how many people there are
  int choice[NET_CARS];                 // which of the two cars
  int away[NET_CARS];                   // these are not ready for another race yet
  int gone[NET_CARS];                   // left during the race; the computer drives on
  int delay;                            // ms there and back
  NetRace race;
  NetHost hosts[NET_HOSTS]; int host_count;
} Net;
extern Net net;

typedef struct
{
  int flags,lap,last_lap,best_lap,finish;       // 1 brakes, 2 is through
} NetCar;

int net_now(void);                              // ms; the rest of the program has it
extern void (*net_wire)(const void *data,int size,const void *to,int to_size);         // for tests, in place of the network

int net_socket(void);

// disc: number of what is on the disc; tracks, cars: how many; slow: a modem
int net_open(int host,const NetRace *race,uint32_t disc,int tracks,int cars,int slow);
void net_close(void);                           // says goodbye
void net_look(const uint8_t *ip);               // this address as well, 0 = only the own network
void net_join(int n);                           // hosts[n]
void net_poll(void);                            // often
void net_choose(int which);
void net_offer(const NetRace *race);            // changes the race in the lobby
int net_start(void);                            // the host: everyone loads now; 0 = someone is not ready
void net_loaded(void);
void net_lobby(void);                           // back from the race

// in the race
int net_pace(int run,int *clock);               // how much to run so that all clocks agree
int net_follow(int car,int clock,int ms,SimInput *in);  // before sim_run, for cars of others; 0 = nothing was heard of it
void net_after(int car,int ms,NetCar *out);     // after sim_run, for cars of others
void net_tell(int car,int clock,const SimInput *in,const NetCar *own);  // after sim_run, for the own ones
void net_send(int clock);                       // when it is time
#ifdef __cplusplus
}
#endif
#endif
