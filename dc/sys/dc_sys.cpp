/*
 * Doom 3 Dreamcast port - CPU and display layer.
 *
 * Replaces engine/neo/sys/cpu.cpp, glimp.cpp and events.cpp (SDL).
 *
 *  - CPU: the SH-4 has no x86 SIMD; idlib uses its generic SIMD path.
 *  - Display: milestone M1 runs headless. GLimp_* only reports a 640x480
 *    mode; the PowerVR2 backend (dc/renderer) takes over in milestone M2.
 *  - Input: see dc_input.cpp.
 *
 * Licensed under the GPL v3 like the engine it belongs to.
 */

#include "sys/platform.h"
#include "framework/Common.h"
#include "framework/KeyInput.h"
#include "sys/sys_public.h"
#include "renderer/tr_local.h"

/* ------------------------------------------------------------------ CPU */

int Sys_GetProcessorId( void ) {
	return CPUID_GENERIC;
}

void Sys_FPU_SetPrecision() {
	// the SH-4 runs in single precision mode (-m4-single) already
}

void Sys_FPU_SetFTZ( bool enable ) {
}

void Sys_FPU_SetDAZ( bool enable ) {
}

/* -------------------------------------------------------------- display */

static glimpParms_t dcCurState;

bool GLimp_Init( glimpParms_t parms ) {
	dcCurState = parms;
	dcCurState.width = 640;
	dcCurState.height = 480;
	dcCurState.fullScreen = true;
	dcCurState.fullScreenDesktop = false;
	dcCurState.stereo = false;
	dcCurState.displayHz = 60;
	dcCurState.multiSamples = 0;
	glConfig.vidWidth = 640;
	glConfig.vidHeight = 480;
	glConfig.isFullscreen = true;
	glConfig.displayFrequency = 60;
	common->Printf( "GLimp_Init: headless 640x480 (PowerVR2 backend not active yet)\n" );
	return true;
}

bool GLimp_SetScreenParms( glimpParms_t parms ) {
	return true;	// the Dreamcast has one video mode for us
}

void GLimp_Shutdown( void ) {
}

void GLimp_SwapBuffers( void ) {
}

void GLimp_SetGamma( unsigned short red[256], unsigned short green[256], unsigned short blue[256] ) {
}

void GLimp_ResetGamma() {
}

void GLimp_ActivateContext( void ) {
}

void GLimp_DeactivateContext( void ) {
}

void GLimp_GrabInput( int flags ) {
}

bool GLimp_SetSwapInterval( int swapInterval ) {
	return true;
}

int GLimp_GetSwapInterval() {
	return 1;
}

bool GLimp_SetWindowResizable( bool enableResizable ) {
	return false;
}

void GLimp_UpdateWindowSize() {
}

glimpParms_t GLimp_GetCurState() {
	return dcCurState;
}

float GLimp_GetDisplayRefresh() {
	return 60.0f;
}

static void DC_GLStubFunction( void ) {
}

// the headless renderer may call extension functions it believes exist:
// hand out a harmless no-op instead of NULL
GLExtension_t GLimp_ExtensionPointer( const char *name ) {
	return DC_GLStubFunction;
}

/* ------------------------------------------------- engine/POSIX glue */

// declared in sys/events.cpp upstream (replaced on the Dreamcast)
idCVar joy_gamepadLayout( "joy_gamepadLayout", "-1", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_NOCHEAT | CVAR_INTEGER,
	"Button labels: -1 = auto, 0 = Dreamcast controller (A/B/X/Y like Xbox)", -1, 3 );

// script debugger server: an editor tool, not part of the Dreamcast build
bool DebuggerServerInit( void ) {
	return false;
}

void DebuggerServerShutdown( void ) {
}

void DebuggerServerPrint( const char *text ) {
}

void DebuggerServerCheckBreakpoint( idInterpreter *interpreter, idProgram *program, int instructionPointer ) {
}

// PC map compilers (dmap, AAS, renderbump, RoQ encoder): the Dreamcast build
// uses maps compiled on the PC, see tools/d3dc
#include "tools/compilers/compiler_public.h"

static void DC_ToolNotAvailable( const idCmdArgs &args ) {
	common->Printf( "%s: PC-only tool, not available on the Dreamcast\n", args.Argv( 0 ) );
}

void Dmap_f( const idCmdArgs &args )			{ DC_ToolNotAvailable( args ); }
void RenderBump_f( const idCmdArgs &args )		{ DC_ToolNotAvailable( args ); }
void RenderBumpFlat_f( const idCmdArgs &args )	{ DC_ToolNotAvailable( args ); }
void RunAAS_f( const idCmdArgs &args )			{ DC_ToolNotAvailable( args ); }
void RunAASDir_f( const idCmdArgs &args )		{ DC_ToolNotAvailable( args ); }
void RunReach_f( const idCmdArgs &args )		{ DC_ToolNotAvailable( args ); }
void RoQFileEncode_f( const idCmdArgs &args )	{ DC_ToolNotAvailable( args ); }

// dmap's shadow optimiser (tools/compilers/dmap/shadowopt3.cpp); only used
// while compiling maps, never at run time
optimizedShadow_t SuperOptimizeOccluders( idVec4 *verts, glIndex_t *indexes, int numIndexes,
										 idPlane projectionPlane, idVec3 projectionOrigin ) {
	optimizedShadow_t ret;
	memset( &ret, 0, sizeof( ret ) );
	return ret;
}

void CleanupOptimizedShadowTris( srfTriangles_t *tri ) {
}

#include <errno.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#ifndef DC_HOST_ANALYSIS	// the analysis build links against glibc
extern "C" {

// newlib declares these, KallistiOS does not implement them. There are no
// POSIX signals or users on the Dreamcast.
int sigaction( int sig, const struct sigaction *act, struct sigaction *oact ) {
	(void)sig; (void)act;
	if ( oact ) {
		memset( oact, 0, sizeof( *oact ) );
	}
	return 0;
}

uid_t getuid( void ) {
	return 1000;	// anything but 0, linux/main.cpp refuses to run as root
}

// Sys_DoStartProcess (linux/main.cpp) can launch other programs on a PC;
// the Dreamcast cannot
int chmod( const char *path, mode_t mode ) {
	(void)path; (void)mode;
	errno = ENOSYS;
	return -1;
}

int execl( const char *path, const char *arg, ... ) {
	(void)path; (void)arg;
	errno = ENOSYS;
	return -1;
}

}

#endif // DC_HOST_ANALYSIS
