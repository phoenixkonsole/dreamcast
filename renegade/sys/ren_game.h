// The match: soldiers, weapons, buildings, credits. Knows nothing of picture and sound.
#pragma once
#include "ren_data.h"
#include "ren_world.h"

constexpr int kActors = 24, kBuildings = 10, kShots = 48, kEvents = 64;
enum { GDI, NOD };
// tools/rules.py, WEAPONS
enum { AUTO_RIFLE, SHOTGUN, GRENADES, FLAMES, REPAIR_GUN, CHAINGUN, ROCKETS, SNIPER, PISTOL, TIMED_C4, AGT_GUN, AGT_MISSILE, OBELISK };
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
    int kills, deaths, score;
    bool active, crouched, bot;
    int death;                              // number of the animation
    // bots
    int goal, enemy, place, plan;
    float think, hold, strafe, strafeTime, stuck, aimYaw, aimPitch, burst, seen, planTime;
    Vec stuckAt, aimError;
    const Weapon &weapon() const { return game.weapons[weapons[hand]]; }
    const Soldier &kind() const { return game.soldiers[soldier]; }
    Vec eye() const { return {body.at.x, body.at.y, body.at.z + (crouched ? 1.1f : 1.65f)}; }
};

struct BuildingState { float health; bool alive, power; float warned, ready, charge; int target, shots; Vec muzzle; };
struct Shot { int weapon, owner; Vec at, speed; float left; bool used, stuck; int on; };      // stuck: C4 on a wall

enum EventKind { EV_SOUND, EV_SHOT, EV_BLAST, EV_IMPACT, EV_LASER, EV_TEXT, EV_FLAME, EV_HIT, EV_SPEECH };
struct Event { int kind, number, who; Vec from, to; };          // number: sound, weapon, text

struct Match {
    Actor actors[kActors];
    BuildingState buildings[kBuildings];
    Shot shots[kShots];
    Event events[kEvents];
    char text[8][64];
    int texts, eventCount, count, player, skill;
    float time, limit, over;
    int winner;                             // -1: none yet
    float score[2];
};
extern Match match;

void gameStart(int team, int perTeam, int skill, float minutes);
void gameTick(const Input &input, float seconds);          // events: since the last call
bool gameBuy(Actor &a, int soldier);                       // at once near an own building, else after the next start
bool gameAtHome(const Actor &a);                           // near a terminal of an own building
Actor *gameAim(const Actor &a, float far, int &building); // what the player looks at
void botThink(Actor &a, Input &in, float seconds);
void event(int kind, int number, int who, Vec from, Vec to = {0, 0, 0});
void say(const char *text, ...);
float random01();
bool sees(const Actor &a, const Actor &b);
