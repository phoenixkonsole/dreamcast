// The players at this console: joined to the server directly, without network and
// snapshots. Player n is client n and entity n of the server.
#pragma once
constexpr int kPlayers = 4;
struct PlayInput { float forward, side, up, yaw, pitch; unsigned buttons; };   // -1..1, degrees
extern int playCount;                    // how many have joined
extern float playKick[kPlayers][2];      // pitch and yaw that the shots add to the view
bool playJoin();                         // one more
void playMove(int player, const PlayInput &input, int time);        // time: server time in ms
void playSay(int player, const char *command);          // a command of the player: "reload", "join_team allies"
// texts of the server for the player (print, stufftext, ...); nullptr when there are no more
const char *playCommand(int player);
