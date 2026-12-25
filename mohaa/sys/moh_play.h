// The one player: joined to the server directly, without network and snapshots.
#pragma once
struct PlayInput { float forward, side, up, yaw, pitch; unsigned buttons; };   // -1..1, degrees
bool playJoin();
void playMove(const PlayInput &input, int time);        // time: server time in ms
// texts of the server for the player (print, stufftext, ...); nullptr when there are no more
const char *playCommand();
