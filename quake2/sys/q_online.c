/* Games in the internet. A meeting point (quake2/online/meet.py) knows the games that are open; it also tells a
 * game who wants to join, so that its router lets them in. The address of the meeting point and of further games
 * are in online.txt on the disc: lines "meet HOST[:PORT]" and "server HOST[:PORT]". GPL-2.0-or-later. */
#include "../../engine/quake2/server/server.h"
#undef fopen       /* not the memory card, see q_port.h */
#ifdef __DREAMCAST__
#include <kos/thread.h>
#include "q_local.h"
#define ONLINE_FILE Q_BASE "/online.txt"
#else
#include <stdlib.h>
#define ONLINE_FILE ( getenv( "Q_ONLINE" ) ? getenv( "Q_ONLINE" ) : "online.txt" )
#endif

qboolean NET_Ready( void );
int Sys_Milliseconds( void );
char *SV_StatusString( void );
#define MEET_PORT 27900
#define KNOWN 64                    /* games */
#define FIXED 8                     /* of them from the file */
#define ALIVE 20000                 /* ms; routers forget who talked to whom after half a minute */

static netadr_t meet, known[KNOWN];
static char meetName[64], fixedName[FIXED][64];
static int nknown, nfixed, answered, asked, told;
static volatile int looked;         /* 0 no, 1 on it, 2 found, 3 no such host */

static void *look( void *none )
{
	int i;
	for ( i = 0; i < nfixed; i++ )
		if ( NET_StringToAdr( fixedName[i], &known[i] ) && !known[i].port )
			known[i].port = BigShort( PORT_SERVER );
	i = meetName[0] && NET_StringToAdr( meetName, &meet );
	if ( i && !meet.port )
		meet.port = BigShort( MEET_PORT );
	looked = i ? 2 : 3;
	return NULL;
}
/* true once the address of the meeting point is known; asking for it may take seconds */
static qboolean ready( void )
{
	static qboolean read;
	static int last;
	if ( !NET_Ready() )
		return false;
	if ( !read )
	{
		char line[128], host[64];
		FILE *f = fopen( ONLINE_FILE, "r" );
		read = true;
		while ( f && fgets( line, sizeof( line ), f ) )
		{
			if ( sscanf( line, " meet %63s", host ) == 1 )
				strcpy( meetName, host );
			else if ( sscanf( line, " server %63s", host ) == 1 && nfixed < FIXED )
				strcpy( fixedName[nfixed++], host );
		}
		if ( f )
			fclose( f );
		nknown = nfixed;
		if ( Cvar_VariableString( "meet" )[0] )
			Com_sprintf( meetName, sizeof( meetName ), "%s", Cvar_VariableString( "meet" ) );
	}
	if ( !looked || ( looked == 3 && meetName[0] && Sys_Milliseconds() - last > 15000 ) )
	{
		last = Sys_Milliseconds();
		looked = 1;
#ifdef __DREAMCAST__
		if ( !thd_create( 1, look, NULL ) )
			looked = 3;
#else
		look( NULL );
#endif
	}
	return looked == 2;
}
static qboolean from_meet( void ) { return looked == 2 && NET_CompareAdr( net_from, meet ); }

const char *Online_Line( void )
{
	if ( !NET_Ready() )
		return "";
	ready();
	if ( looked == 1 )
		return "Internet: looking for its list ...";
	if ( !meetName[0] )
		return "Internet: no list on this disc";
	if ( looked == 3 )
		return "Internet: the list is not found";
	if ( !answered || Sys_Milliseconds() - answered > 60000 )
		return "Internet: waiting for the list ...";
	return "Internet: ready";
}

/* ---- the one who looks for a game */
static void knock( netadr_t to )
{
	Netchan_OutOfBandPrint( NS_CLIENT, meet, "punch %s\n", NET_AdrToString( to ) );
}
void Online_Ask( void )
{
	static int last;
	int i;
	if ( Sys_Milliseconds() - last > 10000 )
		nknown = nfixed;            /* those of last time may be gone */
	last = Sys_Milliseconds();
	if ( !ready() && looked != 3 )
		return;
	if ( looked == 2 && ( !asked || Sys_Milliseconds() - asked > 5000 ) )
	{
		asked = Sys_Milliseconds();
		Netchan_OutOfBandPrint( NS_CLIENT, meet, "query %d\n", PROTOCOL_VERSION );
	}
	for ( i = 0; i < nknown; i++ )
	{
		if ( !known[i].port )
			continue;
		if ( looked == 2 && i >= nfixed )
			knock( known[i] );
		Netchan_OutOfBandPrint( NS_CLIENT, known[i], "info %d\n", PROTOCOL_VERSION );
	}
}
void Online_Knock( char *address )
{
	netadr_t to;
	if ( looked == 2 && NET_StringToAdr( address, &to ) && to.type == NA_IP )
	{
		if ( !to.port )
			to.port = BigShort( PORT_SERVER );
		knock( to );
	}
}
qboolean Online_Answer( char *what )
{
	byte *p = net_message.data + 12, *end = net_message.data + net_message.cursize;
	int i;
	if ( !strcmp( what, "ack" ) )
		return true;                /* the router of the server is open now */
	if ( net_message.cursize < 12 || memcmp( net_message.data + 4, "servers ", 8 ) )
		return false;
	if ( !from_meet() )
		return true;
	answered = Sys_Milliseconds();
	for ( ; p + 6 <= end && nknown < KNOWN; p += 6 )
	{
		netadr_t a;
		memset( &a, 0, sizeof( a ) );
		a.type = NA_IP;
		memcpy( a.ip, p, 4 );
		memcpy( &a.port, p + 4, 2 );
		for ( i = 0; i < nknown && !NET_CompareAdr( a, known[i] ); i++ ) {}
		if ( i == nknown && a.port )
		{
			known[nknown++] = a;
			knock( a );
			Netchan_OutOfBandPrint( NS_CLIENT, a, "info %d\n", PROTOCOL_VERSION );
		}
	}
	return true;
}

/* ---- the one who has opened a game */
static qboolean open_to_all( void ) { return Cvar_VariableValue( "public" ) && Cvar_VariableValue( "maxclients" ) > 1; }
void Online_Announce( void )
{
	int now = Sys_Milliseconds();
	if ( !open_to_all() || !ready() || ( told && now - told < ALIVE ) )
		return;
	told = now ? now : 1;
	Netchan_OutOfBandPrint( NS_SERVER, meet, "heartbeat\n%s", SV_StatusString() );
}
void Online_Over( void )
{
	if ( told && looked == 2 )
		Netchan_OutOfBandPrint( NS_SERVER, meet, "shutdown\n" );
	told = 0;
}
qboolean Online_Called( char *what )
{
	netadr_t to;
	if ( strcmp( what, "punch" ) && strcmp( what, "known" ) )
		return false;
	if ( !from_meet() )
		return true;
	answered = Sys_Milliseconds();
	if ( what[0] == 'p' && open_to_all() && NET_StringToAdr( Cmd_Argv( 1 ), &to ) && to.type == NA_IP && to.port )
		Netchan_OutOfBandPrint( NS_SERVER, to, "ack" );
	return true;
}
