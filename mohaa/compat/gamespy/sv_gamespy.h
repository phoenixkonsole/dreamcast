// The server list of GameSpy is not part of the port: calls without effect.
#pragma once
static inline void SV_CreateGamespyChallenge(char *challenge) { challenge[0] = 0; }
static inline void SV_GamespyAuthorize(netadr_t from, const char *response) {}
static inline void SV_GamespyHeartbeat(void) {}
static inline void SV_ProcessGamespyQueries(void) {}
static inline qboolean SV_InitGamespy(void) { return qtrue; }
static inline void SV_ShutdownGamespy(void) {}
static inline void SV_GamespyClientDisconnect(int id) {}
