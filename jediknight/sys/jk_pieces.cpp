/* The movements of the figures, read from the disc piece by piece. GPL-2.0-or-later.
 * jediknight/tools/jkdata/models.py writes them: 16 pictures are a block, the blocks of a model are the file
 * .mdp. A block has for every bone where its data begins (in 16 bit units), then a code for every bone:
 *   bits 0-2, rotation:  0 stays, 1-5 every 16th, 8th, 4th, 2nd, every picture; 6 all as the bone before it
 *   bits 3-5, way of the joint: the same, 6 it stays where it is
 * A rotation is 32 bit: which of the four numbers is the largest, and 10 bit for each of the others. */
#include "client/client.h"
#include "rd-common/mdx_format.h"
#include "jk_local.h"

#define FILES 32
#define BLOCKS 96
#define MEMORY ( 128 * 1024 )
#define SLOW_BLOCKS 512
#define AHEAD ( 32 * 1024 )
static struct { char name[MAX_QPATH]; const mdxaHeader_t *header; void *archive; int offset; } files[FILES];
typedef struct { int file, offset, at, size; } block_t;
/* What was needed lately: a ring, the new ones overwrite the oldest. Behind it is a larger ring in the memory
 * of the graphics chip. */
typedef struct { block_t *blocks; int most, memory, count, next; } ring_t;
static block_t fastBlocks[BLOCKS], slowBlocks[SLOW_BLOCKS];
static ring_t fast = { fastBlocks, BLOCKS, MEMORY }, slow = { slowBlocks, SLOW_BLOCKS, 0 };
static byte *fastData, *slowData;
static int fileCount;
static struct { const mdxaHeader_t *header; int num; const byte *block; } last[8];
int jk_piecesRead, jk_piecesMs;		/* for the log */

qboolean FS_StoredFile( const char *name, void **archive, int *offset );
qboolean FS_ReadStored( void *archive, int offset, void *buffer, int len );

void JK_OpenPieces( const mdxaHeader_t *header, const char *name ) {
	char part[MAX_QPATH];
	int i, size;
	COM_StripExtension( name, part, sizeof( part ) );
	Q_strcat( part, sizeof( part ), ".mdp" );
	memset( last, 0, sizeof( last ) );
	for ( i = 0; i < fileCount && strcmp( files[i].name, part ); i++ ) {
		if ( files[i].header == header ) {
			files[i].header = NULL;
		}
	}
	if ( i == FILES || ( i == fileCount && !FS_StoredFile( part, &files[i].archive, &files[i].offset ) ) ) {
		Com_Error( ERR_DROP, "%s is missing or packed, use convert.py", part );
	}
	if ( i == fileCount ) {
		strcpy( files[i].name, part );
		fileCount++;
	}
	files[i].header = header;
	if ( !fastData ) {
		fastData = (byte *)Z_Malloc( MEMORY, TAG_STATIC, qfalse );
	}
	for ( size = 1024 * 1024; !slowData && size >= 256 * 1024; size -= 128 * 1024 ) {
		slowData = (byte *)JK_SlowAlloc( JK_SLOW_PIECES, size );
		slow.memory = size;
	}
}
static block_t *find( ring_t *r, int file, int offset ) {
	int i;
	for ( i = r->count - 1; i >= 0; i-- ) {
		if ( r->blocks[i].offset == offset && r->blocks[i].file == file ) {
			return &r->blocks[i];
		}
	}
	return NULL;
}
static int add( ring_t *r, int file, int offset, int size ) {
	int k, n = 0, at, end;
	block_t *b = r->blocks;
	if ( r->next + size > r->memory ) {
		r->next = 0;
	}
	at = r->next;
	end = at + size;
	for ( k = 0; k < r->count; k++ ) {		// forget what it overwrites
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
static const byte *blockOf( const mdxaHeader_t *header, int num ) {
	const int *table = (const int *)( (const byte *)header + header->ofsFrames );
	const int offset = table[num], size = table[num + 1] - offset, blocks = ( header->numFrames + 15 ) >> 4;
	static int turn;
	block_t *b;
	int i, k, at, end, start;
	for ( i = 0; i < 8; i++ ) {
		if ( last[i].header == header && last[i].num == num ) {
			return last[i].block;
		}
	}
	for ( i = 0; i < fileCount && files[i].header != header; i++ ) { }
	if ( i == fileCount || size > AHEAD ) {
		Com_Error( ERR_DROP, "movements of an unknown model" );
	}
	if ( ( b = find( &fast, i, offset ) ) != NULL ) {
		at = b->at;
	} else {
		memset( last, 0, sizeof( last ) );		// the place may change
		if ( slowData && ( b = find( &slow, i, offset ) ) != NULL ) {
			at = add( &fast, i, offset, size );
			JK_SlowRead( fastData + at, slowData + b->at, size );
		} else {
			/* From the disc comes what follows in the movement, too: the way there takes longer than to read it. */
			for ( end = num + 1; slowData && end < blocks && end < num + 6 && table[end + 1] - offset <= AHEAD
				  && !find( &slow, i, table[end] ); end++ ) { }
			start = Sys_Milliseconds();
			at = add( &fast, i, offset, table[end] - offset );
			if ( !FS_ReadStored( files[i].archive, files[i].offset + offset, fastData + at, table[end] - offset ) ) {
				Com_Error( ERR_DROP, "%s: read error", files[i].name );
			}
			jk_piecesRead++;
			jk_piecesMs += Sys_Milliseconds() - start;
			for ( k = end - 1; slowData && k >= num; k-- ) {
				JK_SlowWrite( slowData + add( &slow, i, table[k], table[k + 1] - table[k] ), fastData + at + table[k] - offset, table[k + 1] - table[k] );
			}
			fast.blocks[fast.count - 1].size = size;	// only the first one stays here
			fast.next = at + size;
		}
	}
	turn = ( turn + 1 ) & 7;
	last[turn].header = header;
	last[turn].num = num;
	return last[turn].block = fastData + at;
}

static void rotation( const byte *p, float *q ) {
	const unsigned v = p[0] | p[1] << 8 | p[2] << 16 | (unsigned)p[3] << 24;
	const int big = v >> 30;
	const float x = (int)( ( v >> 20 & 1023 ) - 512 ) * ( 0.70710678f / 511 ), y = (int)( ( v >> 10 & 1023 ) - 512 ) * ( 0.70710678f / 511 ),
				z = (int)( ( v & 1023 ) - 512 ) * ( 0.70710678f / 511 ), w = 1 - x * x - y * y - z * z;
	q[( big + 1 ) & 3] = x;
	q[( big + 2 ) & 3] = y;
	q[( big + 3 ) & 3] = z;
	q[big] = w > 0 ? sqrtf( w ) : 0;
}

void JK_Bone( float mat[3][4], int bone, const mdxaHeader_t *header, int frame ) {
	const byte *block = blockOf( header, frame >> 4 );
	const unsigned short *offsets = (const unsigned short *)block;
	const byte *code = block + header->numBones * 2, *data;
	const mdxaSkelOffsets_t *skel = (const mdxaSkelOffsets_t *)( header + 1 );
	const mdxaSkel_t *info;
	const int t = frame & 15;
	float q[4], r[4], way[3], j[3], f, x, y, z, xx, yy, zz;
	int kind, i, bits;

	while ( ( code[bone] & 7 ) == 6 && bone > 0 ) {
		bone--;
	}
	data = block + offsets[bone] * 2;
	kind = code[bone] & 7;
	if ( !kind ) {
		rotation( data, q );
		data += 4;
	} else {
		bits = 5 - kind;
		i = t >> bits;
		f = ( t & ( ( 1 << bits ) - 1 ) ) * ( 1.0f / ( 1 << bits ) );
		rotation( data + i * 4, q );
		if ( f ) {
			rotation( data + i * 4 + 4, r );
			if ( q[0] * r[0] + q[1] * r[1] + q[2] * r[2] + q[3] * r[3] < 0 ) {
				r[0] = -r[0]; r[1] = -r[1]; r[2] = -r[2]; r[3] = -r[3];
			}
			for ( i = 0; i < 4; i++ ) {
				q[i] += ( r[i] - q[i] ) * f;
			}
			f = 1.0f / sqrtf( q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3] );
			q[0] *= f; q[1] *= f; q[2] *= f; q[3] *= f;
		}
		data += ( ( 16 >> bits ) + 1 ) * 4;
	}
	way[0] = way[1] = way[2] = 0;
	kind = code[bone] >> 3 & 7;
	if ( kind < 6 ) {
		const short *s = (const short *)data;
		if ( kind ) {
			bits = 5 - kind;
			s += ( t >> bits ) * 3;
			f = ( t & ( ( 1 << bits ) - 1 ) ) * ( 1.0f / ( 1 << bits ) );
			for ( i = 0; i < 3; i++ ) {
				way[i] = ( s[i] + ( s[i + 3] - s[i] ) * f ) * ( 1.0f / 64 );
			}
		} else {
			for ( i = 0; i < 3; i++ ) {
				way[i] = s[i] * ( 1.0f / 64 );
			}
		}
	}
	x = q[1] * 2; y = q[2] * 2; z = q[3] * 2;
	xx = x * q[1]; yy = y * q[2]; zz = z * q[3];
	mat[0][0] = 1 - ( yy + zz );
	mat[0][1] = x * q[2] - z * q[0];
	mat[0][2] = x * q[3] + y * q[0];
	mat[1][0] = x * q[2] + z * q[0];
	mat[1][1] = 1 - ( xx + zz );
	mat[1][2] = y * q[3] - x * q[0];
	mat[2][0] = x * q[3] - y * q[0];
	mat[2][1] = y * q[3] + x * q[0];
	mat[2][2] = 1 - ( xx + yy );
	info = (const mdxaSkel_t *)( (const byte *)skel + skel->offsets[bone] );
	for ( i = 0; i < 3; i++ ) {
		j[i] = info->BasePoseMat.matrix[i][3];
	}
	for ( i = 0; i < 3; i++ ) {
		mat[i][3] = way[i] + j[i] - ( mat[i][0] * j[0] + mat[i][1] * j[1] + mat[i][2] * j[2] );
	}
}
