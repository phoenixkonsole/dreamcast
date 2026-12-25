// What the game does without on the Dreamcast: movies and mission downloads. The functions exist because menus and the multiplayer code refer
// to them.
#include <cstring>

#include "networking.h"
#include "pstypes.h"
#include "crossplat.h"
#include "d3movie.h"
#include "mission_download.h"
#include "networking.h"

int mve_Init() { return MVELIB_INIT_ERROR; }
int mve_PlayMovie(const std::filesystem::path &, oeApplication *) { return MVELIB_FILE_ERROR; }
intptr_t mve_SequenceStart(const char *, void *, oeApplication *, bool) { return 0; }
intptr_t mve_SequenceFrame(intptr_t, void *, bool, int *) { return -1; }
bool mve_SequenceClose(intptr_t, void *) { return false; }
void mve_SetRenderProperties(int16_t, int16_t, int16_t, int16_t, renderer_type, bool) {}
void mve_SetCallback(MovieFrameCallback_fp) {}
void mve_Puts(int16_t, int16_t, ddgr_color, const char *) {}
void mve_ClearRect(int16_t, int16_t, int16_t, int16_t) {}

int Got_url = 0;
void msn_DoAskForURL(uint8_t *, network_address *) {}
void msn_DoCurrMsnURLs(uint8_t *, network_address *) {}
int msn_CheckGetMission(network_address *, const char *) { return 1; }
int msn_ShowDownloadChoices(msn_urls *) { return 0; }
bool msn_DownloadWithStatus(const char *, const std::filesystem::path &) { return false; }
int CheckGetD3M(char *) { return 0; }

msn_urls Net_msn_URLs;

#include "AppConsole.h"
void con_Printf(const char *, ...) {}
bool con_Input(char *buf, int) { *buf = 0; return false; }

// Recording audio taunts is a PC feature.
bool aenc_Compress(const char *, const char *, const int *, const int *, const int *, const int *, const float *,
                   const float *) { return false; }

// Surfaces of the old software renderer; only the screen surface is made.
#include "Ddgr.h"
float ddgr_GetAspectRatio() { return 1.0f; }
bool ddgr_surf_Create(ddgr_surface *) { return false; }
void ddgr_surf_Destroy(ddgr_surface *) {}
bool ddgr_surf_Lock(ddgr_surface *, void **, int *) { return false; }
bool ddgr_surf_Unlock(ddgr_surface *, void *) { return false; }
void ddgr_surf_AttachHandle(ddgr_surface *, unsigned) {}
bool ddgr_surf_InitVideo(ddgr_surface *) { return true; }
void ddgr_surf_CloseVideo(ddgr_surface *) {}
bool ddgr_surf_FlipVideo(ddgr_surface *) { return true; }
void ddgr_surf_Clear(ddgr_surface *, ddgr_color, int, int, int, int) {}
bool ddgr_surf_Blt(ddgr_surface *, int, int, ddgr_surface *, int, int, int, int) { return false; }

// Sound geometry (Aureal 3D) has no hardware here.
#include "ddsndgeometry.h"
void llsGeometry::StartFrame() {}
void llsGeometry::EndFrame() {}
void llsGeometry::StartPolygonGroup(int) {}
void llsGeometry::EndPolygonGroup(int) {}
void llsGeometry::RenderGroup(int) {}
void llsGeometry::Clear() {}
void llsGeometry::AddPoly(int, vector **, unsigned, tSoundMaterial) {}
