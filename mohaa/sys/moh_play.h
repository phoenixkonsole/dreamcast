// The one player: joined to the server directly, without network and snapshots.
#pragma once
struct PlayInput { float forward, side, up, yaw, pitch; unsigned buttons; };   // -1..1, degrees
extern float playKick[2];                // pitch and yaw that the shots add to the view
bool playJoin();
void playMove(const PlayInput &input, int time);        // time: server time in ms
// texts of the server for the player (print, stufftext, ...); nullptr when there are no more
const char *playCommand();
