/* Movements of figures and of models with moving points, read from the disc when they are needed.
 * As in the port of Return to Castle Wolfenstein. GPL-3.0-or-later like the engine. */
#include "tr_local.h"

/* The movements as et/tools/convert.py packs them: blocks of 16 pictures. In a block every
 * channel (13 bit fixed point sizes, then five angles per bone) has a byte with its step (bits 0-2:
 * 0 constant, 1-5 every 16th ... every value) and shift, a 16 bit base and 8 bit values.
 * R_CalcBones needs four pictures of a figure at the same time: the one not used for longest makes room. */
#define MDX_PLACES 9
typedef struct {
	const mdxHeader_t *header;
	int num, used;
	mdxFrame_t frame;
	mdxBoneFrameCompressed_t more[64];
} frameSlot_t;
#define MDX_SLOTS 24        // the surfaces of several figures take turns
static frameSlot_t frameSlots[MDX_SLOTS];
#define MDX_FILES 384
#define MDX_BLOCKS 160
#define MDX_MEMORY ( 160 * 1024 )
#define SLOW_BLOCKS 512
#define SLOW_MEMORY ( 832 * 1024 )
#define MDX_AHEAD ( 32 * 1024 )
#define CHUNK ( 16 * 1024 )
#define CHUNK_MORE 4096      // the largest piece that may begin at the end of a chunk
static struct { const void *header; void *archive; int offset; } pieceFiles[MDX_FILES];
typedef struct { int file, offset, at, size; } pieceBlock_t;
typedef struct { pieceBlock_t *blocks; int most, memory, count, next; } ring_t;
static pieceBlock_t pieceBlocks[MDX_BLOCKS], slowBlocks[SLOW_BLOCKS];
static ring_t ring = { pieceBlocks, MDX_BLOCKS, MDX_MEMORY }, slowRing = { slowBlocks, SLOW_BLOCKS, SLOW_MEMORY };
static byte pieces[MDX_MEMORY] __attribute__( ( aligned( 4 ) ) );
static byte *slowPieces;
static int pieceFileCount;
/* a new level may put another model at the same place */
void R_ForgetPieces( void ) {
	if ( !slowPieces ) {
		slowPieces = RT_SlowAlloc( SLOW_PIECES, SLOW_MEMORY );
	}
	memset( frameSlots, 0, sizeof( frameSlots ) );
	pieceFileCount = ring.count = ring.next = slowRing.count = slowRing.next = 0;
}
/* The blocks of a model are in a file .mdp. This memory has those that were needed lately: a ring, the
 * new ones overwrite the oldest. Behind it is a larger ring in the memory of the graphics chip. */
/* returns the number of the file or -1 */
int R_OpenPieces( const void *header, const char *name ) {
	char part[MAX_QPATH];
	COM_StripExtension( name, part );
	Q_strcat( part, sizeof( part ), ".mdp" );
	if ( pieceFileCount == MDX_FILES || !FS_StoredFile( part, &pieceFiles[pieceFileCount].archive, &pieceFiles[pieceFileCount].offset ) ) {
		ri.Printf( PRINT_WARNING, "R_OpenPieces: no %s\n", part );
		return -1;
	}
	pieceFiles[pieceFileCount].header = header;
	return pieceFileCount++;
}
static pieceBlock_t *R_RingFind( ring_t *r, int file, int offset ) {
	int i;
	for ( i = 0; i < r->count; i++ ) {
		if ( r->blocks[i].file == file && r->blocks[i].offset == offset ) {
			return &r->blocks[i];
		}
	}
	return NULL;
}
static int R_RingAdd( ring_t *r, int file, int offset, int size ) {
	int k, n = 0, at, end;
	pieceBlock_t *b = r->blocks;
	size = ( size + 3 ) & ~3;
	if ( r->next + size > r->memory ) {
		r->next = 0;
	}
	at = r->next;
	end = at + size;
	for ( k = 0; k < r->count; k++ ) {          // forget what it overwrites
		if ( b[k].at >= end || b[k].at + b[k].size <= at ) {
			b[n++] = b[k];
		}
	}
	if ( n == r->most ) {
		memmove( b, b + 1, --n * sizeof( *b ) );
	}
	b[n].file = file;
	b[n].offset = offset;
	b[n].at = at;
	b[n].size = size;
	r->count = n + 1;
	r->next = end;
	return at;
}
int rt_piecesRead, rt_piecesMs;      /* for the log: read from the disc in the game */
/* Models with moving points have thousands of small pieces: they come in chunks from the disc to the
 * memory of the graphics chip, and one by one from there. The key of a chunk is a negative offset. */
static const void *R_ChunkPiece( int file, int offset, int size ) {
	int number = offset / CHUNK, in = offset % CHUNK, at;
	pieceBlock_t *b = R_RingFind( &slowRing, file, -1 - number );
	byte *to;
	if ( !b ) {
		to = pieces + R_RingAdd( &ring, -1, 0, CHUNK + CHUNK_MORE );
		ring.count--;        // only on the way
		ring.next = to - pieces;
		if ( !FS_ReadStored( pieceFiles[file].archive, pieceFiles[file].offset + number * CHUNK, to, CHUNK + CHUNK_MORE ) ) {
			return NULL;        // the end of the archive
		}
		rt_piecesRead++;
		at = R_RingAdd( &slowRing, file, -1 - number, CHUNK + CHUNK_MORE );
		RT_SlowWrite( slowPieces + at, to, CHUNK + CHUNK_MORE );
	} else {
		at = b->at;
	}
	to = pieces + R_RingAdd( &ring, file, offset, size );
	RT_SlowRead( to, slowPieces + at + in, size );
	return to;
}
/* It stays there until as many others as fit have been read. */
static const void *R_ReadPiece( int file, int offset, int size ) {
	pieceBlock_t *b = R_RingFind( &ring, file, offset );
	byte *to;
	int start;
	if ( b ) {
		return pieces + b->at;
	}
	if ( file < 0 || file >= pieceFileCount || size > MDX_MEMORY / 4 ) {
		ri.Error( ERR_DROP, "R_Piece: unknown model" );
	}
	to = pieces + R_RingAdd( &ring, file, offset, size );
	if ( slowPieces && ( b = R_RingFind( &slowRing, file, offset ) ) ) {
		RT_SlowRead( to, slowPieces + b->at, size );
		return to;
	}
	start = ri.Milliseconds();
	if ( !FS_ReadStored( pieceFiles[file].archive, pieceFiles[file].offset + offset, to, size ) ) {
		ri.Error( ERR_DROP, "R_Piece: read error" );
	}
	start = ri.Milliseconds() - start;
	rt_piecesRead++;
	rt_piecesMs += start;
	if ( slowPieces ) {
		RT_SlowWrite( slowPieces + R_RingAdd( &slowRing, file, offset, size ), to, size );
	}
	return to;
}
/* for the models with moving points */
const void *R_Piece( int file, int offset, int size ) {
	const void *p;
	if ( slowPieces && file >= 0 && file < pieceFileCount && offset >= 0 && !( offset & 3 ) && size <= CHUNK_MORE
		 && !R_RingFind( &ring, file, offset ) && ( p = R_ChunkPiece( file, offset, size ) ) ) {
		return p;
	}
	return R_ReadPiece( file, offset, size );
}
static const byte *R_MDXBlock( const mdxHeader_t *header, int num ) {
	const int *table = (const int *)( (const byte *)header + header->ofsFrames );
	int i;
	for ( i = 0; i < pieceFileCount && pieceFiles[i].header != header; i++ ) { }
	/* From the disc comes what follows in the movement, too: the way there takes longer than to read it. */
	if ( i < pieceFileCount && slowPieces && !R_RingFind( &ring, i, table[num] ) && !R_RingFind( &slowRing, i, table[num] ) ) {
		int last = num + 1, blocks = ( header->numFrames + 15 ) >> 4, at, k;
		while ( last < blocks && last < num + 6 && table[last + 1] - table[num] <= MDX_AHEAD && !R_RingFind( &slowRing, i, table[last] ) ) {
			last++;
		}
		if ( last > num + 1 ) {
			at = R_RingAdd( &ring, i, table[num], table[last] - table[num] );
			if ( !FS_ReadStored( pieceFiles[i].archive, pieceFiles[i].offset + table[num], pieces + at, table[last] - table[num] ) ) {
				ri.Error( ERR_DROP, "R_MDXBlock: read error" );
			}
			rt_piecesRead++;
			for ( k = last - 1; k >= num; k-- ) {
				int size = table[k + 1] - table[k];
				RT_SlowWrite( slowPieces + R_RingAdd( &slowRing, i, table[k], size ), pieces + at + table[k] - table[num], size );
			}
			/* only the first stays here */
			ring.blocks[ring.count - 1].size = ( table[num + 1] - table[num] + 3 ) & ~3;
			ring.next = at + ring.blocks[ring.count - 1].size;
			return pieces + at;
		}
	}
	return R_ReadPiece( i, table[num], table[num + 1] - table[num] );
}
mdxFrame_t *R_MDXFrame( const mdxHeader_t *header, int num ) {
	static int now;
	const byte *code, *value;
	const short *base;
	frameSlot_t *s = frameSlots;
	short *out;
	int i, count, t;
	float place[MDX_PLACES];

	if ( num < 0 || num >= header->numFrames ) {
		num = 0;
	}
	if ( header->version == MDX_VERSION ) {     // not packed
		return ( mdxFrame_t * )( (byte *)header + header->ofsFrames +
								 num * ( sizeof( mdxFrame_t ) + header->numBones * sizeof( mdxBoneFrameCompressed_t ) ) );
	}
	now++;
	for ( i = 0; i < MDX_SLOTS; i++ ) {
		if ( frameSlots[i].header == header && frameSlots[i].num == num ) {
			frameSlots[i].used = now;
			return &frameSlots[i].frame;
		}
		if ( frameSlots[i].used < s->used ) {
			s = &frameSlots[i];
		}
	}
	s->used = now;
	s->header = header;
	s->num = num;

	count = MDX_PLACES + header->numBones * 5;
	code = R_MDXBlock( header, num >> 4 );
	base = (const short *)( code + ( ( count + 1 ) & ~1 ) );
	value = (const byte *)( base + count );
	t = num & 15;
	out = (short *)s->more;
	for ( i = 0; i < count; i++, code++ ) {
		int kind = *code & 7, v = base[i];
		if ( kind ) {
			int bits = 5 - kind;                // the step is 1 << bits
			int a = t >> bits, w = t & ( ( 1 << bits ) - 1 );
			v += ( ( ( value[a] << bits ) + ( value[a + 1] - value[a] ) * w ) << ( *code >> 3 ) ) >> bits;
			value += ( 16 >> bits ) + 1;
		}
		if ( i < MDX_PLACES ) {
			place[i] = (short)v * ( 1.0f / 64 );
		} else {
			*out++ = v;
			if ( ( i - MDX_PLACES ) % 5 == 2 ) {
				*out++ = 0;
			}
		}
	}
	VectorCopy( place, s->frame.bounds[0] );
	VectorCopy( place + 3, s->frame.bounds[1] );
	VectorCopy( place + 6, s->frame.parentOffset );
	VectorAdd( s->frame.bounds[0], s->frame.bounds[1], s->frame.localOrigin );
	VectorScale( s->frame.localOrigin, 0.5f, s->frame.localOrigin );
	s->frame.radius = Distance( s->frame.bounds[1], s->frame.localOrigin );
	return &s->frame;
}
