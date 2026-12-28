// The match: soldiers, weapons, buildings, credits. Knows nothing of picture and sound.
#pragma once
#include "ren_data.h"
#include "ren_world.h"

constexpr int kActors = 24, kBuildings = 10, kShots = 64, kEvents = 64, kRides = 20, kSoldiers = 14;
enum { GDI, NOD };
// tools/rules.py, WEAPONS
enum { AUTO_RIFLE, SHOTGUN, GRENADES, FLAMES, REPAIR_GUN, CHAINGUN, ROCKETS, SNIPER, PISTOL, TIMED_C4, AGT_GUN, AGT_MISSILE, OBELISK, FIRST_GUN, FLAME_TANK = FIRST_GUN + 9, WRECK = FIRST_GUN + 12 };
// tools/rules.py, VEHICLES
enum { HUMVEE, GDI_APC, MRLS, MEDIUM_TANK, MAMMOTH, BUGGY, NOD_APC, ARTILLERY, LIGHT_TANK, FLAMER, STEALTH, GDI_HARVESTER, NOD_HARVESTER };
inline bool burns(int weapon) { return weapon == FLAMES || weapon == FLAME_TANK; }
// tools/rules.py, SOUNDS
enum { SND_EXPLOSION, SND_EXPLOSION2, SND_DEATH1, SND_DEATH2, SND_DEATH3, SND_STEP1, SND_STEP2, SND_STEP3, SND_METAL1, SND_METAL2, SND_DIRT, SND_CLANG, SND_FLESH,
       SND_CLICK, SND_PLANT, SND_BEEP, SND_AMMO, SND_DOOR, SND_CHARGE, SND_POWERDOWN, SND_MENU, SND_BACK, SND_START, SND_OVER, SND_SPAWN, SND_DAMAGE, SND_WIND };
enum { DO_FIRE, DO_FIRE_AGAIN, DO_RELOAD, DO_ENTER };

struct Input { float forward, side, yaw, pitch; bool fire, jump, crouch, use, reload, next; };

struct Actor {
    Body body;
    float yaw, pitch;
    int team, soldier, wanted;              // wanted: soldier after the next start
    float health, armour;
    int hand, weapons[3];                   // which of the three is in the hand
    int clip[3], stock[3];
    float ready, reloading, entering, sinceFire, sinceHurt, dead, walked, repaired;
    float credits;
    int ride, prey, wish;                   // drives this one; the bot shoots at this one; -1: none; wants to buy this one + 1
    int kills, deaths, score;
    bool active, crouched, bot, guest;      // guest: sits in "ride", but another one drives
    int death;                              // number of the animation
    // bots
    int goal, enemy, place, plan;
    float think, hold, strafe, strafeTime, stuck, aimYaw, aimPitch, burst, seen, planTime;
    Vec stuckAt, aimError;
    const Weapon &weapon() const { return game.weapons[weapons[hand]]; }
    const Soldier &kind() const { return game.soldiers[soldier]; }
    Vec eye() const { return {body.at.x, body.at.y, body.at.z + (crouched ? 1.1f : 1.65f)}; }
};

// A vehicle. Who sits in it drives and shoots; everybody may take one that is empty.
struct Ride {
    Hull hull;
    bool used;
    int kind, team, driver, buyer;
    float health, armour, turret, barrel;   // turret and barrel: angles
    int clip[2], side;
    float ready[2], reloading[2], sinceFire[2];
    float roll, steer, awake, leaving, sinceHurt, lost;
    float stuck, back_, wait;               // wait: seconds a bot at the wheel still waits for others
    bool bus;                               // brings soldiers to a building
    Vec stuckAt, aim;
    int state;                              // of a harvester
    float timer;
    const Vehicle &data() const { return game.vehicles[kind]; }
    bool harvester() const { return kind >= GDI_HARVESTER; }
    Vec middle() const { return {hull.at.x, hull.at.y, hull.at.z + hull.tall * .6f}; }
};
struct Factory { int kind, buyer; float left; };            // kind -1: nothing to do

struct BuildingState { float health; bool alive, power; float warned, ready, charge; int target, shots; Vec muzzle; };
struct Shot { int weapon, owner; Vec at, speed; float left; bool used, stuck; int on; Vec aim; int prey; };      // stuck: C4 on a wall

enum EventKind { EV_SOUND, EV_SHOT, EV_BLAST, EV_IMPACT, EV_LASER, EV_TEXT, EV_FLAME, EV_HIT, EV_SPEECH };
struct Event { int kind, number, who; Vec from, to; };          // number: sound, weapon, text

constexpr float kBack = 8;                                  // seconds until the next start
struct Match {
    Actor actors[kActors];
    BuildingState buildings[kBuildings];
    Shot shots[kShots];
    Ride rides[kRides];
    Factory factories[2];
    Event events[kEvents];
    char text[8][64];
    int texts, eventCount, count, player, skill;
    float time, limit, over;
    int winner;                             // -1: none yet
    int first;                              // this team storms first
    float score[2];
};
extern Match match;

void gameStart(int team, int perTeam, int skill, float minutes);
void gameTick(const Input &input, float seconds);          // events: since the last call
bool gameBuy(Actor &a, int soldier);                       // at once near an own building, else after the next start
bool gameHome(Vec at, int team);                           // among the own buildings
bool gameAtHome(const Actor &a);                           // near a terminal of an own building
Actor *gameAim(const Actor &a, float far, int &building, int &ride); // what the player looks at
void botThink(Actor &a, Input &in, float seconds);
void event(int kind, int number, int who, Vec from, Vec to = {0, 0, 0});
void say(const char *text, ...);
float random01();
void randomStart(unsigned from);
bool sees(const Actor &a, const Actor &b);
Vec aimAt(const Actor &a);                                 // where to hit somebody, also in a vehicle

// between the parts of the rules
float scale(int armour, int warhead);
void hurt(Actor &a, float damage, int warhead, int by);
void damageBuilding(int number, float damage, int warhead, Vec at, int by);
void blast(const Weapon &w, int number, Vec at, int by, int direct);
Vec spread(Vec d, float angle);
Shot *launch(int weapon, int by, Vec from, Vec direction);
void ray(int weapon, int by, Vec from, Vec direction, int ignore);

// ren_ride.cpp
void rideStart();
void rideTick(float seconds);
void rideControl(Actor &a, const Input &in, float seconds);
void rideThink(Actor &a, Input &in, float seconds);
int rideFree(const Ride &r);                               // seats, that of the driver too
bool rideWaits(const Ride &r);                             // for soldiers who come along
bool rideThere(const Ride &r);                             // stands at a building of the others: get out
void ridePose(const Ride &r, Mat *bones);
bool rideBuy(Actor &a, int kind);
int rideNear(const Actor &a);                              // that can be entered from here, or -1
void rideEnter(Actor &a, int ride);
void rideLeave(Actor &a);
int rideHit(Vec from, Vec to, int except, float &part);
void rideHurt(int ride, float damage, int warhead, int by);
void rideBlast(const Weapon &w, Vec at, int by, int except);
void ridePush(Actor &a);
bool rideHidden(const Ride &r, const Actor &from);         // a stealth tank
int botGoal(Actor &a);                                     // ren_bots.cpp
float botPhase(int team);
void botLook(Actor &a, Input &in, Vec to, float seconds, float speed);
bool botLined(const Actor &a, Vec to, float within);
