/* make ALIGN=1 OUT=../build/q2align: reports every access to an address that does not fit its type, once per place in
 * the source. The SH-4 stops there with an address error; Flycast and PCs just go on. "ALIGN" of the line about this
 * file itself is the proof that the check works. The program is larger: Flycast needs Dreamcast.RamMod32MB=yes.
 * After sam/sys/sam_align.cpp. GPL-2.0-or-later. */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef struct { const char *file; uint32_t line, column; } place_t;
typedef struct { uint16_t kind, info; char name[1]; } type_t;
typedef struct { place_t where; const type_t *type; unsigned char logAlign, kind; } mismatch_t;

void __ubsan_handle_type_mismatch_v1( void *data, void *address )
{
	mismatch_t *m = data;
	unsigned column = m->where.column;
	if ( column == ~0u )
		return;
	m->where.column = ~0u;
	printf( "[ALIGN] %s:%u:%u %s kind %u at %p, needs %u, from %p\n", m->where.file, (unsigned)m->where.line, column,
			m->type->name, m->kind, address, 1u << m->logAlign, __builtin_return_address( 0 ) );
}
void __ubsan_handle_type_mismatch_v1_abort( void *data, void *address ) { __ubsan_handle_type_mismatch_v1( data, address ); }

__attribute__( ( constructor ) ) static void proof( void )
{
	static char bytes[8] __attribute__( ( aligned( 4 ) ) );
	static volatile int seen;
	int *volatile p = (int *)( bytes + 1 );
	seen = *p;
}

#ifdef __DREAMCAST__
/* what KallistiOS does with 4 or 8 bytes at once; the linker sends the calls here (--wrap) */
static void check( const char *what, uintptr_t address, unsigned need, void *from )
{
	static void *seen[64];
	static int n;
	int i;
	if ( !( address & ( need - 1 ) ) )
		return;
	for ( i = 0; i < n; i++ )
		if ( seen[i] == from )
			return;
	if ( n < 64 )
		seen[n++] = from;
	printf( "[ALIGN] %s: %08x, needs %u, from %p\n", what, (unsigned)address, need, from );
}
#define FROM __builtin_return_address( 0 )
#define A( x ) ( (uintptr_t)( x ) )
void __real_mat_load( const void *m );
void __wrap_mat_load( const void *m ) { check( "mat_load", A( m ), 8, FROM ); __real_mat_load( m ); }
void __real_pvr_txr_load( const void *from, void *to, uint32_t size );
void __wrap_pvr_txr_load( const void *from, void *to, uint32_t size )
{
	check( "pvr_txr_load from", A( from ), 4, FROM );
	check( "pvr_txr_load to", A( to ), 32, FROM );
	__real_pvr_txr_load( from, to, size );
}
void __real_spu_memload( uintptr_t to, const void *from, size_t n );
void __wrap_spu_memload( uintptr_t to, const void *from, size_t n )
{
	check( "spu_memload to", to, 4, FROM );
	check( "spu_memload from", A( from ), 4, FROM );
	__real_spu_memload( to, from, n );
}
void __real_spu_memread( void *to, uintptr_t from, size_t n );
void __wrap_spu_memread( void *to, uintptr_t from, size_t n )
{
	check( "spu_memread to", A( to ), 4, FROM );
	check( "spu_memread from", from, 4, FROM );
	__real_spu_memread( to, from, n );
}
int __real_cdrom_read_sectors_ex( void *to, uint32_t sector, size_t n, int dma );
int __wrap_cdrom_read_sectors_ex( void *to, uint32_t sector, size_t n, int dma )
{
	check( "cdrom_read_sectors_ex", A( to ), dma ? 32 : 2, FROM );
	return __real_cdrom_read_sectors_ex( to, sector, n, dma );
}
#endif
