/*
 * Doom 3 Dreamcast port - networking stub.
 *
 * Single player only for now. The engine still runs its local client/server
 * over the loopback path, which needs no sockets. Broadband adapter / modem
 * support (KOS lwIP) can replace this file later.
 *
 * Licensed under the GPL v3 like the engine it belongs to.
 */

#include "sys/platform.h"
#include "framework/Common.h"
#include "sys/sys_public.h"

idPort clientPort, serverPort;

bool Sys_StringToNetAdr( const char *s, netadr_t *a, bool doDNSResolve ) {
	memset( a, 0, sizeof( *a ) );
	if ( !idStr::Icmp( s, "localhost" ) ) {
		a->type = NA_LOOPBACK;
		return true;
	}
	a->type = NA_BAD;
	return false;
}

const char *Sys_NetAdrToString( const netadr_t a ) {
	static char buf[32];
	if ( a.type == NA_LOOPBACK ) {
		idStr::snPrintf( buf, sizeof( buf ), "localhost" );
	} else {
		idStr::snPrintf( buf, sizeof( buf ), "%d.%d.%d.%d:%d", a.ip[0], a.ip[1], a.ip[2], a.ip[3], a.port );
	}
	return buf;
}

bool Sys_IsLANAddress( const netadr_t a ) {
	return a.type == NA_LOOPBACK;
}

bool Sys_CompareNetAdrBase( const netadr_t a, const netadr_t b ) {
	if ( a.type != b.type ) {
		return false;
	}
	if ( a.type == NA_LOOPBACK ) {
		return true;
	}
	return memcmp( a.ip, b.ip, 4 ) == 0;
}

void Sys_InitNetworking( void ) {
	common->Printf( "networking: not available on the Dreamcast build (single player)\n" );
}

void Sys_ShutdownNetworking( void ) {
}

idPort::idPort() {
	netSocket = 0;
	memset( &bound_to, 0, sizeof( bound_to ) );
	packetsRead = bytesRead = packetsWritten = bytesWritten = 0;
}

idPort::~idPort() {
}

bool idPort::InitForPort( int portNumber ) {
	return false;
}

void idPort::Close() {
}

bool idPort::GetPacket( netadr_t &from, void *data, int &size, int maxSize ) {
	return false;
}

bool idPort::GetPacketBlocking( netadr_t &from, void *data, int &size, int maxSize, int timeout ) {
	return false;
}

void idPort::SendPacket( const netadr_t to, const void *data, int size ) {
}

idTCP::idTCP() {
	fd = 0;
	memset( &address, 0, sizeof( address ) );
}

idTCP::~idTCP() {
}

bool idTCP::Init( const char *host, short port ) {
	return false;
}

void idTCP::Close() {
}

int idTCP::Read( void *data, int size ) {
	return -1;
}

int idTCP::Write( void *data, int size ) {
	return -1;
}
