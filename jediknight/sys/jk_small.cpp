/* All small pieces of memory (up to 128 bytes) in a place of their own. Thousands of them stay for long,
 * and between them nothing large found room any more when a level was started again: 5 MB were free, but
 * no 900 KB in one piece. It begins at the end of the memory and grows downwards, the rest grows upwards.
 * The linker sends malloc() and the like here (--wrap). GPL-2.0-or-later. */
#include <kos.h>
#include <stdint.h>
#include <string.h>

extern "C" {
void *__real_malloc( size_t n );
void __real_free( void *p );
void *__real_realloc( void *p, size_t n );
void *__real_calloc( size_t a, size_t b );
void *__real_sbrk( ptrdiff_t n );

enum { LARGEST = 128, STEP = 8, PAGE = 1024, PAGES = 1024, FIRST = 640, KINDS = LARGEST / STEP, NONE = 0xffff };
typedef struct {
	uint16_t next, prev;            /* other pages of this size with something free, or free pages */
	uint16_t first;                 /* free piece: its place, in it the next one */
	uint8_t used, kind;
} page_t;
static page_t page[PAGES];
static uint16_t some[KINDS], empty;     /* lists of pages */
static uint8_t *base;                   /* where the lowest page would be */
static int lowest;                      /* the pages from this one on are ours */

static void add( uint16_t *list, int p ) {
	page[p].prev = NONE;
	page[p].next = *list;
	if ( *list != NONE ) { page[*list].prev = p; }
	*list = p;
}
static void take( uint16_t *list, int p ) {
	if ( page[p].prev != NONE ) { page[page[p].prev].next = page[p].next; } else { *list = page[p].next; }
	if ( page[p].next != NONE ) { page[page[p].next].prev = page[p].prev; }
}
static void start( void ) {
	int i;
	base = (uint8_t *)( ( _arch_mem_top - 65536 ) & ~( PAGE - 1 ) ) - PAGES * PAGE;
	for ( i = 0; i < KINDS; i++ ) { some[i] = NONE; }
	empty = NONE;
	lowest = PAGES - FIRST;
	for ( i = lowest; i < PAGES; i++ ) { add( &empty, i ); }
}
static void grow( void ) {
	if ( lowest && base + ( lowest - 1 ) * PAGE >= (uint8_t *)__real_sbrk( 0 ) ) {
		add( &empty, --lowest );
	}
}
static void *get( size_t n ) {
	const int kind = n ? ( n - 1 ) / STEP : 0, size = ( kind + 1 ) * STEP;
	const irq_mask_t old = irq_disable();
	uint8_t *r = NULL;
	int p, i;
	if ( !base ) {
		start();
	}
	p = some[kind];
	if ( p == NONE && empty == NONE ) {
		grow();
	}
	if ( p == NONE && empty != NONE ) {
		p = empty;
		take( &empty, p );
		add( &some[kind], p );
		page[p].kind = kind;
		page[p].used = 0;
		page[p].first = 0;
		for ( i = 0; i + size <= PAGE; i += size ) {
			*(uint16_t *)( base + p * PAGE + i ) = i + 2 * size <= PAGE ? i + size : NONE;
		}
	}
	if ( p != NONE ) {
		r = base + p * PAGE + page[p].first;
		page[p].first = *(uint16_t *)r;
		page[p].used++;
		if ( page[p].first == NONE ) {
			take( &some[kind], p );
		}
	}
	irq_restore( old );
	return r;
}
static int mine( const void *p ) { return base && (const uint8_t *)p >= base + lowest * PAGE && (const uint8_t *)p < base + PAGES * PAGE; }

void *__wrap_sbrk( ptrdiff_t n ) {
	if ( !base ) {
		start();
	}
	if ( n > 0 && (uint8_t *)__real_sbrk( 0 ) + n > base + lowest * PAGE ) {
		return (void *)-1;
	}
	return __real_sbrk( n );
}
void *__wrap_malloc( size_t n ) {
	void *p = n <= LARGEST ? get( n ) : NULL;
	return p ? p : __real_malloc( n );
}
void __wrap_free( void *v ) {
	if ( mine( v ) ) {
		const irq_mask_t old = irq_disable();
		const int at = (uint8_t *)v - base, p = at / PAGE;
		if ( page[p].first == NONE ) {
			add( &some[page[p].kind], p );
		}
		*(uint16_t *)v = page[p].first;
		page[p].first = at % PAGE;
		if ( !--page[p].used ) {
			take( &some[page[p].kind], p );
			add( &empty, p );
		}
		irq_restore( old );
	} else {
		__real_free( v );
	}
}
void *__wrap_calloc( size_t a, size_t b ) {
	void *p = a * b <= LARGEST ? get( a * b ) : NULL;
	return p ? memset( p, 0, a * b ) : __real_calloc( a, b );
}
void *__wrap_realloc( void *v, size_t n ) {
	if ( mine( v ) ) {
		const size_t had = ( page[( (uint8_t *)v - base ) / PAGE].kind + 1 ) * STEP;
		void *p;
		if ( n && n <= had ) {
			return v;
		}
		p = n ? __wrap_malloc( n ) : NULL;
		if ( p ) {
			memcpy( p, v, had );
		}
		if ( p || !n ) {
			__wrap_free( v );
		}
		return p;
	}
	return v ? __real_realloc( v, n ) : __wrap_malloc( n );
}
}
/* for JK_HeapLeft(): what the rest can still get */
int JK_HeapAbove( void ) { return base + lowest * PAGE - (uint8_t *)__real_sbrk( 0 ); }
