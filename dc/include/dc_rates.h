#pragma once
namespace dcRates {
// Authoritative simulation remains at 60 Hz. Spread work across entity IDs.
// A step can be several tics long (two players): then the frame number skips
// some, and what was due in one of those is due now.
inline unsigned &ticsPerStep() {
    static unsigned tics=1;
    return tics;
}
inline bool due(unsigned frame,unsigned divisor,unsigned id=0) {
    return (frame+id)%divisor<ticsPerStep();
}
inline unsigned aiPeriod(float distanceSquared) {
    return distanceSquared>1024.0f*1024.0f ? 12 : 4;
}
inline int rigidStep(unsigned frame,unsigned id,int elapsed,unsigned char &pending) {
    if (!due(frame,2,id) && elapsed>0 && elapsed<=32) {
        pending=static_cast<unsigned char>(elapsed);
        return 0;
    }
    int step=elapsed+pending;
    pending=0;
    return step;
}
// Every second tic, and while the game is behind only once per picture. No step
// is longer than three tics.
inline int lateStep(unsigned frame,unsigned id,int elapsed,unsigned char &pending,bool behind) {
    if ((behind || !due(frame,2,id)) && elapsed>0 && pending+elapsed<=34) {
        pending=static_cast<unsigned char>(pending+elapsed);
        return 0;
    }
    int step=elapsed+pending;
    pending=0;
    return step;
}
struct Clock {
    unsigned phase=0;
    unsigned advance(unsigned elapsedMs) {
        phase+=elapsedMs*60;
        unsigned ticks=phase/1000;
        phase%=1000;
        return ticks;
    }
};
}
