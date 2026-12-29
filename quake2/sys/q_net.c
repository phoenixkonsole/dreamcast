/* The network: packets inside of the console, and UDP to others. What the modem dials and how the adapters
 * start is the same as in racer/src/line.c. GPL-2.0-or-later. */
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#define close closesocket
static void silent( int s ) { u_long yes = 1; ioctlsocket( s, FIONBIO, &yes ); }
static void begin( void ) { WSADATA d; WSAStartup( MAKEWORD( 2, 2 ), &d ); }
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <netdb.h>
#include <unistd.h>
static void silent( int s ) { fcntl( s, F_SETFL, O_NONBLOCK ); }
static void begin( void ) { }
#endif
#include <stdint.h>
#include "../../engine/quake2/client/client.h"
#include "q_split.h"
#ifdef __DREAMCAST__
#include "../../racer/src/line.h"
#else
#include <stdlib.h>
enum { LINE_OFF, LINE_BUSY, LINE_UP, LINE_NOTHING, LINE_FAILED };
static int line_open( void ) { return 1; }
static int line_state( void ) { return LINE_UP; }
static int line_modem( void ) { return 0; }
static void line_ip( uint8_t *ip ) { memset( ip, 0, 4 ); }
#endif

#define QUEUE 4
static struct { struct { byte data[MAX_MSGLEN]; int size; } m[QUEUE]; int get, send; } loop[2];
netadr_t net_local_adr;
static int wire[2] = { -1, -1 };        /* NS_CLIENT, NS_SERVER */
static qboolean wanted, slow;

static int open_wire( int port, qboolean any )
{
	struct sockaddr_in a;
	int s = socket( AF_INET, SOCK_DGRAM, IPPROTO_UDP ), yes = 1, i;
	if ( s < 0 )
		return -1;
#ifdef SO_BROADCAST
	setsockopt( s, SOL_SOCKET, SO_BROADCAST, (const char *)&yes, sizeof( yes ) );
#endif
	memset( &a, 0, sizeof( a ) );
	a.sin_family = AF_INET;
	for ( i = 0; i < ( any ? 8 : 1 ); i++ )
	{
		a.sin_port = htons( port + i * 10 );
		if ( bind( s, (struct sockaddr *)&a, sizeof( a ) ) >= 0 )
		{
			silent( s );
			return s;
		}
	}
	close( s );
	return -1;
}
static int port_of( void )
{
#ifndef __DREAMCAST__
	if ( getenv( "RT_PORT" ) )
		return atoi( getenv( "RT_PORT" ) );
	if ( Cvar_VariableValue( "port" ) > 0 )
		return Cvar_VariableValue( "port" );
#endif
	return PORT_SERVER;
}
/* opens the line once somebody wants it; it takes up to a minute with a modem */
qboolean NET_Ready( void )
{
	if ( !wanted || line_state() != LINE_UP )
		return false;
	if ( wire[0] < 0 )
		wire[0] = open_wire( PORT_CLIENT + 100, true );
	if ( wire[1] < 0 )
		wire[1] = open_wire( port_of(), !dedicated->value );
	if ( wire[1] < 0 && dedicated->value )
		Sys_Error( "UDP port %d is not free: +set port NUMBER takes another one", port_of() );
	if ( line_modem() && !slow )
	{
		slow = true;
		Cvar_Set( "rate", "3400" );     /* bytes in a second */
	}
	return wire[0] >= 0 && wire[1] >= 0;
}
void NET_Init( void ) { begin(); Cvar_Get( "net_game", "0", 0 ); Cvar_Get( "port", "0", CVAR_NOSET ); }
void NET_Shutdown( void ) { }
void NET_Config( qboolean multiplayer )
{
	int i;
	if ( multiplayer && ( Cvar_VariableValue( "net_game" ) || dedicated->value ) )
	{
		wanted = true;
		line_open();
	}
	else if ( wanted )
	{
		for ( i = 0; i < 2; i++ )
			if ( wire[i] >= 0 )
			{
				close( wire[i] );
				wire[i] = -1;
			}
		wanted = false;
	}
}
void NET_Sleep( int ms ) { }
/* for the menu: what is there to say about the line */
const char *NET_Line( void )
{
	static char text[64];
	uint8_t ip[4];
	switch ( wanted ? line_state() : LINE_OFF )
	{
	case LINE_BUSY: return line_modem() ? "The modem is dialling ..." : "Opening the line ...";
	case LINE_NOTHING: return "No network adapter and no modem";
	case LINE_FAILED: return "The line could not be opened";
	case LINE_UP:
		if ( !NET_Ready() )
			return "The line does not work";
		line_ip( ip );
		if ( !ip[0] )
			return "";
		sprintf( text, "Your address: %d.%d.%d.%d", ip[0], ip[1], ip[2], ip[3] );
		return text;
	}
	return "";
}
qboolean NET_GetPacket( netsrc_t sock, netadr_t *from, sizebuf_t *m )
{
	int i;
	struct sockaddr_in a;
	socklen_t n = sizeof( a );
	memset( from, 0, sizeof( *from ) );
	if ( loop[sock].send - loop[sock].get > QUEUE )
		loop[sock].get = loop[sock].send - QUEUE;
	if ( loop[sock].get < loop[sock].send )
	{
		i = loop[sock].get++ & ( QUEUE - 1 );
		memcpy( m->data, loop[sock].m[i].data, loop[sock].m[i].size );
		m->cursize = loop[sock].m[i].size;
		from->type = NA_LOOPBACK;
		return true;
	}
	if ( !NET_Ready() )
		return false;
	i = recvfrom( wire[sock], (char *)m->data, m->maxsize, 0, (struct sockaddr *)&a, &n );
	if ( i <= 0 || i >= m->maxsize )
		return false;
	m->cursize = i;
	from->type = NA_IP;
	memcpy( from->ip, &a.sin_addr, 4 );
	from->port = a.sin_port;
	return true;
}
void NET_SendPacket( netsrc_t sock, int length, void *data, netadr_t to )
{
	int i;
	struct sockaddr_in a;
	if ( to.type == NA_LOOPBACK )
	{
		i = loop[sock ^ 1].send++ & ( QUEUE - 1 );
		memcpy( loop[sock ^ 1].m[i].data, data, length );
		loop[sock ^ 1].m[i].size = length;
		return;
	}
	if ( ( to.type != NA_IP && to.type != NA_BROADCAST ) || length > MAX_NETMSG || !NET_Ready() )
		return;
	memset( &a, 0, sizeof( a ) );
	a.sin_family = AF_INET;
	a.sin_port = to.port;
	if ( to.type == NA_BROADCAST )
		a.sin_addr.s_addr = htonl( INADDR_BROADCAST );
	else
		memcpy( &a.sin_addr, to.ip, 4 );
	sendto( wire[sock], data, length, 0, (struct sockaddr *)&a, sizeof( a ) );
}
qboolean NET_CompareBaseAdr( netadr_t a, netadr_t b ) { return a.type == b.type && ( a.type == NA_LOOPBACK || !memcmp( a.ip, b.ip, 4 ) ); }
qboolean NET_CompareAdr( netadr_t a, netadr_t b ) { return NET_CompareBaseAdr( a, b ) && ( a.type == NA_LOOPBACK || a.port == b.port ); }
qboolean NET_IsLocalAddress( netadr_t a ) { return a.type == NA_LOOPBACK; }
char *NET_AdrToString( netadr_t a )
{
	static char s[2][32];
	static int n;
	n ^= 1;
	if ( a.type == NA_LOOPBACK )
		return "loopback";
	sprintf( s[n], "%d.%d.%d.%d:%d", a.ip[0], a.ip[1], a.ip[2], a.ip[3], ntohs( a.port ) );
	return s[n];
}
qboolean NET_StringToAdr( char *s, netadr_t *a )
{
	/* the last names that were asked for */
	static struct { char name[64]; byte ip[4]; } was[8];
	static int next;
	struct addrinfo want, *found = NULL;
	char name[64], *colon;
	int ip[4], port = 0, i;
	memset( a, 0, sizeof( *a ) );
	a->type = NA_LOOPBACK;
	if ( !strcmp( s, "localhost" ) )
		return true;
	if ( sscanf( s, "%d.%d.%d.%d:%d", &ip[0], &ip[1], &ip[2], &ip[3], &port ) < 4 )
	{
		snprintf( name, sizeof( name ), "%s", s );
		if ( ( colon = strchr( name, ':' ) ) )
		{
			*colon = 0;
			port = atoi( colon + 1 );
		}
		if ( !name[0] || !wanted || line_state() != LINE_UP )
			return false;
		for ( i = 0; i < 8 && strcmp( was[i].name, name ); i++ ) {}
		if ( i == 8 )
		{
			memset( &want, 0, sizeof( want ) );
			want.ai_family = AF_INET;
			want.ai_socktype = SOCK_DGRAM;
			if ( getaddrinfo( name, NULL, &want, &found ) || !found )
				return false;
			i = next++ & 7;
			memcpy( was[i].ip, &( (struct sockaddr_in *)found->ai_addr )->sin_addr, 4 );
			strcpy( was[i].name, name );
			freeaddrinfo( found );
		}
		memcpy( a->ip, was[i].ip, 4 );
		a->type = NA_IP;
		a->port = htons( port );
		return true;
	}
	for ( i = 0; i < 4; i++ )
	{
		if ( ip[i] < 0 || ip[i] > 255 )
			return false;
		a->ip[i] = ip[i];
	}
	a->type = NA_IP;
	a->port = htons( port );
	return true;
}
