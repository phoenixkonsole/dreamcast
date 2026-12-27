/* What racecars.cpp expects from the race manager of Speed Dreams; sys/race.cpp has the bodies. (c) 2026 Pascal Papara, GPL v3 */
#ifndef SD_STANDARDGAME_H
#define SD_STANDARDGAME_H
#include <string>
#include <tgf.h>
#include <raceman.h>
extern tRmInfo *ReInfo;
struct RePhysics { void reconfigureCar(tCarElt *car); };
struct ReUserItf { void onLapCompleted(int) {} };
struct ReSituation {
    static ReSituation &self();
    void setRaceMessage(const std::string &msg, double life = -1, bool big = false);
};
RePhysics &RePhysicsEngine();
ReUserItf &ReUI();
void ReSavePracticeLap(tCarElt *car);
inline void ReUpdatePracticeCurRes(tCarElt *) {}
inline void ReUpdateQualifCurRes(tCarElt *) {}
inline void ReUpdateRaceCurRes() {}
void ReCarsUpdateCarPitTime(tCarElt *car);
void ReCarsManageCar(tCarElt *car, bool &bestLapChanged);
void ReCarsSortCars();
#endif
