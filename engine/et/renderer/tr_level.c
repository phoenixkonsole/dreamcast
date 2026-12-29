/*
(c) 2026 Pascal Papara. GPL-3.0-or-later like the engine.

Levels that et/tools/etdata/level.py has prepared: loading, finding what can be
seen, drawing, and marks on walls. Takes the place of tr_bsp.c and tr_marks.c
and of the last part of tr_world.c. The collision model has loaded the tree, the
shaders and the planes already (cm_level.c).
*/
#include "tr_local.h"

const rHead_t *CM_Head( void );
const rNode_t *CM_Nodes( int *count );
const rLeaf_t *CM_Leafs( int *count );
const unsigned short *CM_LeafSurfaces( void );
cplane_t *CM_Planes( void );
dshader_t *CM_Shaders( int *count );
const rModel_t *CM_Models( int *count );
byte *CM_ClusterPVS( int cluster );
char *CM_EntityString( void );
void *CM_ReadPart( const char *name, int part, int size, qboolean slow );
enum { PART_VERTS = 10, PART_INDEXES, PART_FOGS, PART_SURFACES, PART_GRID = 15 };

static world_t s_worldData;
float r_vertScale;

/* what level.py has done already */
float R_ProcessLightmap( byte **pic, int in_padding, int width, int height, byte **pic_out ) { return 0; }
void RE_SetWorldVisData( const byte *vis ) { }
/* no level here has flares */
void R_ClearFlares( void ) { }
void RB_RenderFlares( void ) { }

static void R_LoadSurfaces( const char *name, const rHead_t *head ) {
	msurface_t *s = CM_ReadPart( name, PART_SURFACES, head->size[PART_SURFACES], qfalse );
	const byte *verts = CM_ReadPart( name, PART_VERTS, head->size[PART_VERTS], qfalse );
	const byte *indexes = CM_ReadPart( name, PART_INDEXES, head->size[PART_INDEXES], qfalse );
	int i, number = -1, light = 0;
	shader_t *shader = NULL;

	s_worldData.surfaces = s;
	s_worldData.numsurfaces = head->size[PART_SURFACES] / sizeof( *s );
	for ( i = 0; i < s_worldData.numsurfaces; i++, s++ ) {
		int n = (int)s->shader;
		if ( n >= s_worldData.numShaders ) {
			ri.Error( ERR_DROP, "%s: bad shader", name );
		}
		/* in the file viewCount is the number of the light map */
		if ( n != number || s->viewCount != light ) {
			number = n;
			light = s->viewCount;
			shader = R_FindShader( s_worldData.shaders[n].shader, light, qtrue );
			if ( shader->defaultShader ) {
				shader = tr.defaultShader;
			}
		}
		s->viewCount = 0;
		s->surfaceType = SF_TRIANGLES;
		s->shader = shader;
		s->verts = verts + (int)s->verts;
		s->indexes = indexes + (int)s->indexes;
	}
}

static void R_LoadModels( void ) {
	const rModel_t *in = CM_Models( &s_worldData.numBModels );
	bmodel_t *out = ri.Hunk_Alloc( s_worldData.numBModels * sizeof( *out ), h_low );
	int i;

	s_worldData.bmodels = out;
	for ( i = 0; i < s_worldData.numBModels; i++, in++, out++ ) {
		int n = i ? MAX_ENTITY_DECALS : MAX_WORLD_DECALS;
		model_t *model = R_AllocModel();
		model->type = MOD_BRUSH;
		model->model.bmodel = out;
		Com_sprintf( model->name, sizeof( model->name ), "*%d", i );
		VectorCopy( in->mins, out->bounds[0] );
		VectorCopy( in->maxs, out->bounds[1] );
		out->firstSurface = s_worldData.surfaces + in->firstSurface;
		out->numSurfaces = in->numSurfaces;
		out->firstBrush = in->firstBrush;
		out->numBrushes = in->numBrushes;
		out->decals = ri.Hunk_Alloc( n * sizeof( *out->decals ), h_low );
	}
}

static void R_LoadTree( void ) {
	int nodes, leafs, i, k;
	s_worldData.nodes = CM_Nodes( &nodes );
	s_worldData.leafs = CM_Leafs( &leafs );
	s_worldData.leafSurfaces = CM_LeafSurfaces();
	s_worldData.planes = CM_Planes();
	s_worldData.numDecisionNodes = nodes;
	s_worldData.numnodes = nodes + leafs;
	s_worldData.parents = ri.Hunk_Alloc( ( nodes + leafs ) * 2, h_low );
	s_worldData.visframes = ri.Hunk_Alloc( ( nodes + leafs ) * 2, h_low );
	s_worldData.parents[0] = 0xffff;
	for ( i = 0; i < nodes; i++ ) {
		for ( k = 0; k < 2; k++ ) {
			int c = s_worldData.nodes[i].children[k];
			s_worldData.parents[c >= 0 ? c : nodes - 1 - c] = i;
		}
	}
	for ( i = 0; i < leafs; i++ ) {
		if ( s_worldData.leafs[i].cluster >= s_worldData.numClusters ) {
			s_worldData.numClusters = s_worldData.leafs[i].cluster + 1;
		}
	}
}

static void R_LoadFogs( const char *name, const rHead_t *head ) {
	typedef struct { char shader[64]; int brush, model, seen; float bounds[2][3], surface[4]; } packedFog_t;
	const packedFog_t *in = CM_ReadPart( name, PART_FOGS, head->size[PART_FOGS], qfalse );
	int count = head->size[PART_FOGS] / sizeof( *in ), i;
	fog_t *out = ri.Hunk_Alloc( ( count + 1 ) * sizeof( *out ), h_low );

	s_worldData.fogs = out++;
	s_worldData.numfogs = count + 1;
	s_worldData.globalFog = -1;
	for ( i = 0; i < count; i++, in++, out++ ) {
		shader_t *shader = R_FindShader( in->shader, LIGHTMAP_NONE, qtrue );
		out->originalBrushNumber = in->brush;
		out->modelNum = in->model;
		VectorCopy( in->bounds[0], out->bounds[0] );
		VectorCopy( in->bounds[1], out->bounds[1] );
		if ( !shader->hasFogParms ) {
			ri.Error( ERR_DROP, "%s: fog without a color", in->shader );
		}
		out->parms = shader->fogParms;
		out->shader = shader;
		if ( in->brush == -1 ) {        // sets clear color and the farthest distance
			s_worldData.globalFog = i + 1;
			VectorCopy( shader->fogParms.color, s_worldData.globalOriginalFog );
			s_worldData.globalOriginalFog[3] = shader->fogParms.depthForOpaque;
		}
		out->hasSurface = in->seen;
		VectorNegate( in->surface, out->surface );
		out->surface[3] = -in->surface[3];
	}
}

static void R_LoadEntities( void ) {
	char *p = CM_EntityString(), *token, *s;
	char keyname[MAX_TOKEN_CHARS], value[MAX_TOKEN_CHARS];
	world_t *w = &s_worldData;

	VectorSet( w->lightGridSize, 64, 64, 128 );
	w->entityString = w->entityParsePoint = p;
	token = COM_ParseExt( &p, qtrue );
	if ( *token != '{' ) {
		return;
	}
	while ( 1 ) {                       // only the first one, worldspawn
		token = COM_ParseExt( &p, qtrue );
		if ( !*token || *token == '}' ) {
			break;
		}
		Q_strncpyz( keyname, token, sizeof( keyname ) );
		token = COM_ParseExt( &p, qtrue );
		if ( !*token || *token == '}' ) {
			break;
		}
		Q_strncpyz( value, token, sizeof( value ) );
		if ( !Q_strncmp( keyname, "remapshader", 11 ) && ( s = strchr( value, ';' ) ) ) {
			*s++ = 0;
			R_RemapShader( value, s, "0" );
		} else if ( !Q_stricmp( keyname, "gridsize" ) ) {
			sscanf( value, "%f %f %f", &w->lightGridSize[0], &w->lightGridSize[1], &w->lightGridSize[2] );
		}
	}
}
qboolean R_GetEntityToken( char *buffer, int size ) {
	const char *s = COM_Parse( &s_worldData.entityParsePoint );
	Q_strncpyz( buffer, s, size );
	if ( !s_worldData.entityParsePoint || !s[0] ) {
		s_worldData.entityParsePoint = s_worldData.entityString;
		return qfalse;
	}
	return qtrue;
}

static void R_LoadLightGrid( const char *name, const rHead_t *head ) {
	world_t *w = &s_worldData;
	int i, places, *grid;
	for ( i = 0; i < 3; i++ ) {
		float size = w->lightGridSize[i];
		w->lightGridInverseSize[i] = 1.0f / size;
		w->lightGridOrigin[i] = size * ceil( w->bmodels[0].bounds[0][i] / size );
		w->lightGridBounds[i] = ( size * floor( w->bmodels[0].bounds[1][i] / size ) - w->lightGridOrigin[i] ) / size + 1;
	}
	places = w->lightGridBounds[0] * w->lightGridBounds[1] * w->lightGridBounds[2];
	grid = CM_ReadPart( name, PART_GRID, head->size[PART_GRID], qtrue );
	if ( !grid || ( ( head->size[PART_GRID] + 3 ) & ~3 ) != ( ( 8 + grid[1] * 8 + places * 2 + 3 ) & ~3 ) ) {
		ri.Printf( PRINT_WARNING, "WARNING: light grid mismatch\n" );
		return;
	}
	w->lightGridData = (byte *)( grid + 2 );
	w->lightGridIndex = (unsigned short *)( w->lightGridData + grid[1] * 8 );
}

/* half of the mean light of the level, the larger surfaces count for more */
vec3_t rt_farColor;
static void R_FarColor( void ) {
	float all = 0;
	int i, k;
	VectorClear( rt_farColor );
	for ( i = 0; i < s_worldData.numsurfaces; i++ ) {
		const srfGeneric_t *g = &s_worldData.surfaces[i];
		if ( g->flags & SURF_HAS_LIGHT ) {
			for ( k = 0; k < 3; k++ ) {
				rt_farColor[k] += g->radius * g->farLight[k] / 255.0f;
			}
			all += g->radius;
		}
	}
	VectorScale( rt_farColor, all > 0 ? 0.5f / all : 0, rt_farColor );
}

void RE_LoadWorldMap( const char *name ) {
	char dir[MAX_QPATH];
	const rHead_t *head = CM_Head();
	int i;

	skyboxportal = 0;
	if ( tr.worldMapLoaded ) {
		ri.Error( ERR_DROP, "ERROR: attempted to redundantly load world map\n" );
	}
	VectorSet( tr.sunDirection, 0.45f, 0.3f, 0.9f );    // if no shader has another one
	VectorNormalize( tr.sunDirection );
	tr.sunShader = 0;
	for ( i = FOG_NONE + 1; i < NUM_FOGS; i++ ) {
		R_SetFog( i, 0, 0, 0, 0, 0, 0 );
	}
	tr.worldMapLoaded = qtrue;
	COM_StripExtension( name, dir );
	tr.worldDir = CopyString( dir );
	tr.world = NULL;        // if something goes wrong nobody looks at it
	tr.numLightmaps = 0;

	memset( &s_worldData, 0, sizeof( s_worldData ) );
	Q_strncpyz( s_worldData.name, name, sizeof( s_worldData.name ) );
	Q_strncpyz( s_worldData.baseName, COM_SkipPath( dir ), sizeof( s_worldData.baseName ) );
	r_vertScale = head->vertScale;
	s_worldData.shaders = CM_Shaders( &s_worldData.numShaders );
	ri.Cmd_ExecuteText( EXEC_NOW, "updatescreen\n" );
	R_LoadSurfaces( name, head );
	ri.Cmd_ExecuteText( EXEC_NOW, "updatescreen\n" );
	R_LoadTree();
	R_LoadModels();
	R_FarColor();
	R_LoadFogs( name, head );
	R_LoadEntities();
	R_LoadLightGrid( name, head );
	tr.world = &s_worldData;
	R_SetFog( FOG_CMD_SWITCHFOG, FOG_MAP, 20, 0, 0, 0, 0 );
	if ( tr.sunShaderName ) {
		tr.sunShader = R_FindShader( tr.sunShaderName, LIGHTMAP_NONE, qtrue );
	}
}

/* ----------------------------------------------------- what can be seen */
static int R_LeafAt( const vec3_t p ) {
	int n = 0;
	if ( !tr.world ) {
		ri.Error( ERR_DROP, "R_LeafAt: no level" );
	}
	do {
		const rNode_t *node = &tr.world->nodes[n];
		const cplane_t *plane = &tr.world->planes[node->planeNum];
		n = node->children[DotProduct( p, plane->normal ) - plane->dist <= 0];
	} while ( n >= 0 );
	return -1 - n;
}

qboolean R_inPVS( const vec3_t p1, const vec3_t p2 ) {
	const byte *vis = CM_ClusterPVS( tr.world->leafs[R_LeafAt( p1 )].cluster );
	int c = tr.world->leafs[R_LeafAt( p2 )].cluster;
	return c >= 0 && vis[c >> 3] & ( 1 << ( c & 7 ) ) ? qtrue : qfalse;
}

void R_AddWorldSurface( msurface_t *surf, shader_t *shader, int dlightMap, int decalBits );

static void R_AddLeafSurfaces( int n, int dlightBits, int decalBits ) {
	const rLeaf_t *leaf = &tr.world->leafs[n];
	const unsigned short *mark = tr.world->leafSurfaces + leaf->firstLeafSurface;
	int c = leaf->numLeafSurfaces;
	tr.pc.c_leafs++;
	while ( c-- ) {
		msurface_t *surf = &tr.world->surfaces[*mark++];
		if ( surf->viewCount != tr.viewCount ) {
			R_AddWorldSurface( surf, surf->shader, dlightBits, decalBits );
		}
	}
}

/* Each view of the split screen has another place: its marks are its own number in visframes. */
static void R_MarkLeaves( void ) {
	world_t *w = tr.world;
	const byte *vis;
	int cluster, i, nodes = w->numDecisionNodes;

	if ( r_lockpvs->integer ) {
		return;
	}
	cluster = w->leafs[R_LeafAt( tr.viewParms.pvsOrigin )].cluster;
	if ( tr.viewCluster == cluster && !tr.refdef.areamaskModified && !r_showcluster->modified ) {
		return;
	}
	r_showcluster->modified = qfalse;
	tr.viewCluster = cluster;
	if ( ++tr.visCount > 65535 ) {
		memset( w->visframes, 0, w->numnodes * 2 );
		tr.visCount = 1;
	}
	if ( r_novis->integer || cluster == -1 ) {
		for ( i = 0; i < w->numnodes; i++ ) {
			w->visframes[i] = tr.visCount;
		}
		return;
	}
	vis = CM_ClusterPVS( cluster );
	for ( i = 0; i < w->numnodes - nodes; i++ ) {
		const rLeaf_t *leaf = &w->leafs[i];
		int n = nodes + i;
		if ( leaf->cluster < 0 || !( vis[leaf->cluster >> 3] & ( 1 << ( leaf->cluster & 7 ) ) ) ) {
			continue;
		}
		if ( tr.refdef.areamask[leaf->area >> 3] & ( 1 << ( leaf->area & 7 ) ) ) {
			continue;       // behind a door
		}
		if ( tr.refdef.rdflags & RDF_SKYBOXPORTAL ) {       // it never moves: once is enough
			if ( w->numSkyNodes < WORLD_MAX_SKY_NODES ) {
				w->skyLeafs[w->numSkyNodes++] = i;
			}
			R_AddLeafSurfaces( i, 0, 0 );
			continue;
		}
		while ( n != 0xffff && w->visframes[n] != (unsigned short)tr.visCount ) {
			w->visframes[n] = tr.visCount;
			n = w->parents[n];
		}
	}
}

static void R_RecursiveWorldNode( int n, int planeBits ) {
	const world_t *w = tr.world;
	while ( n >= 0 ) {
		const rNode_t *node = &w->nodes[n];
		if ( w->visframes[n] != (unsigned short)tr.visCount ) {
			return;
		}
		if ( planeBits ) {
			vec3_t mins, maxs;
			int i;
			VectorCopy( node->mins, mins );
			VectorCopy( node->maxs, maxs );
			for ( i = 0; i < 5; i++ ) {
				if ( planeBits & 1 << i ) {
					int r = BoxOnPlaneSide( mins, maxs, &tr.viewParms.frustum[i] );
					if ( r == 2 ) {
						return;
					}
					if ( r == 1 ) {
						planeBits &= ~( 1 << i );
					}
				}
			}
			for ( i = 0; i < 3; i++ ) {
				if ( mins[i] < tr.viewParms.visBounds[0][i] ) {
					tr.viewParms.visBounds[0][i] = mins[i];
				}
				if ( maxs[i] > tr.viewParms.visBounds[1][i] ) {
					tr.viewParms.visBounds[1][i] = maxs[i];
				}
			}
		}
		R_RecursiveWorldNode( node->children[0], planeBits );
		n = node->children[1];
	}
	n = -1 - n;
	if ( w->visframes[w->numDecisionNodes + n] == (unsigned short)tr.visCount && w->leafs[n].numLeafSurfaces ) {
		/* a mesh is in several leafs and counts for the first: which lights reach it is a question for the mesh */
		R_AddLeafSurfaces( n, tr.refdef.dlightBits, tr.refdef.decalBits );
	}
}

/* The chip has memory for 28000 corners a picture; half of it takes half of the time. */
#ifndef RT_CORNERS
#define RT_CORNERS 24000
#endif
rtDetail_t rt_detail = { 2, 30, 0, 2 };
void R_SetDetail( int corners ) {
	float much = corners / (float)RT_CORNERS;
	if ( much > 1 ) {
		rt_detail.least *= much < 2 ? 1 + ( much - 1 ) * 0.4f : 1.4f;
	} else if ( much < 0.85f ) {
		rt_detail.least *= much < 0.5f ? 0.8f : much < 0.7f ? 0.93f : 0.985f;
	}
	rt_detail.least = Com_Clamp( 2, 60, rt_detail.least );
	rt_detail.flat = 15 * rt_detail.least;
	rt_detail.part = rt_detail.least < 7 ? rt_detail.least : 7;     // more would be holes in walls
}

/* which version of a model is enough */
int R_Simple( const vec3_t origin, float radius ) {
	vec3_t way;
	float pixels, much = rt_detail.least * 0.5f;
	VectorSubtract( origin, tr.refdef.vieworg, way );
	pixels = radius * rt_detail.perUnit / ( VectorLength( way ) + 1 );
	return pixels < 1.5f ? 3 : pixels < 20 * much ? 2 : pixels < 60 * much ? 1 : 0;
}

void R_AddWorldSurfaces( void ) {
	int i;
	if ( !r_drawworld->integer || tr.refdef.rdflags & RDF_NOWORLDMODEL ) {
		return;
	}
	rt_detail.perUnit = tr.viewParms.viewportWidth * 0.5f / tan( DEG2RAD( tr.viewParms.fovX * 0.5f ) );
	tr.currentEntityNum = ENTITYNUM_WORLD;
	tr.shiftedEntityNum = tr.currentEntityNum << QSORT_ENTITYNUM_SHIFT;
	tr.currentBModel = &tr.world->bmodels[0];
	ClearBounds( tr.viewParms.visBounds[0], tr.viewParms.visBounds[1] );
	if ( tr.refdef.rdflags & RDF_SKYBOXPORTAL && tr.world->numSkyNodes > 0 ) {
		for ( i = 0; i < tr.world->numSkyNodes; i++ ) {
			R_AddLeafSurfaces( tr.world->skyLeafs[i], tr.refdef.dlightBits, 0 );
		}
	} else {
		R_MarkLeaves();
		R_RecursiveWorldNode( 0, r_nocull->integer ? 0 : 31 );
		R_AddDecalSurfaces( tr.world->bmodels );
	}
	tr.currentBModel = NULL;
}

/* --------------------------------------------------------------- drawing */
/* where the steps of the positions of a mesh begin */
static float R_Steps( const srfTriangles_t *srf, vec3_t from ) {
	int log = srf->step;
	float step = log < 0 ? 1.0f / ( 1 << -log ) : 1.0f, per = log < 0 ? 1 << -log : 1.0f;
	from[0] = ( floor( srf->origin[0] * per ) - 1024 ) * step;
	from[1] = ( floor( srf->origin[1] * per ) - 1024 ) * step;
	from[2] = ( floor( srf->origin[2] * per ) - 512 ) * step;
	return step;
}

void R_SurfVert( const srfTriangles_t *srf, int i, vec3_t to ) {
	const byte *in = srf->verts + i * SURF_STRIDE( srf );
	if ( srf->flags & SURF_WIDE ) {
		VectorScale( (const short *)in, r_vertScale, to );
	} else {
		unsigned v = *(const unsigned *)in;
		float step = R_Steps( srf, to );
		to[0] += ( v & 2047 ) * step;
		to[1] += ( v >> 11 & 2047 ) * step;
		to[2] += ( v >> 22 ) * step;
	}
}

/* No level has normals: few shaders ask for them. */
static void R_Normals( const srfTriangles_t *srf, int base, const glIndex_t *index ) {
	int i, k;
	if ( srf->flags & SURF_HAS_PLANE ) {
		for ( i = 0; i < srf->numVerts; i++ ) {
			VectorScale( srf->planeNormal, 1.0f / 32767, tess.normal[base + i].v );
		}
		return;
	}
	memset( tess.normal[base].v, 0, srf->numVerts * sizeof( tess.normal[0] ) );
	for ( i = 0; i < srf->numIndexes; i += 3 ) {
		const float *a = tess.xyz[index[i]].v, *b = tess.xyz[index[i + 1]].v, *c = tess.xyz[index[i + 2]].v;
		vec3_t ab, ac, n;
		VectorSubtract( b, a, ab );
		VectorSubtract( c, a, ac );
		CrossProduct( ac, ab, n );
		for ( k = 0; k < 3; k++ ) {
			float *to = tess.normal[index[i + k]].v;
			VectorAdd( to, n, to );
		}
	}
	for ( i = 0; i < srf->numVerts; i++ ) {
		VectorNormalizeFast( tess.normal[base + i].v );
	}
}

void RB_SurfaceTriangles( srfTriangles_t *srf ) {
	const float scale = r_vertScale, bs = srf->stBase[0], bt = srf->stBase[1], ss = srf->stStep[0], st = srf->stStep[1];
	const byte *in = srf->verts;
	const int stride = SURF_STRIDE( srf ), count = srf->numVerts;
	int i, base;
	glIndex_t *index;

	RB_CHECKOVERFLOW( count, srf->numIndexes );
	base = tess.numVertexes;
	tess.dlightBits |= srf->dlightBits[backEnd.smpFrame];
	index = tess.indexes + tess.numIndexes;
	for ( i = 0; i < srf->numIndexes; i++ ) {
		index[i] = base + srf->indexes[i];
	}
	tess.numIndexes += srf->numIndexes;
	if ( srf->flags & SURF_WIDE ) {
		for ( i = 0; i < count; i++, in += stride ) {
			const short *v = (const short *)in;
			float *xyz = tess.xyz[base + i].v;
			xyz[0] = v[0] * scale;
			xyz[1] = v[1] * scale;
			xyz[2] = v[2] * scale;
		}
		in = srf->verts + 8;
	} else {
		vec3_t from;
		const float step = R_Steps( srf, from );
		for ( i = 0; i < count; i++, in += stride ) {
			unsigned v = *(const unsigned *)in;
			float *xyz = tess.xyz[base + i].v;
			xyz[0] = from[0] + (int)( v & 2047 ) * step;
			xyz[1] = from[1] + (int)( v >> 11 & 2047 ) * step;
			xyz[2] = from[2] + (int)( v >> 22 ) * step;
		}
		in = srf->verts + 4;
	}
	for ( i = 0; i < count; i++, in += stride ) {
		const unsigned short *v = (const unsigned short *)in;
		float *t = tess.texCoords0[base + i].v;
		t[0] = bs + v[0] * ss;
		t[1] = bt + v[1] * st;
	}
	if ( srf->flags & SURF_HAS_LIGHT ) {
		in = srf->verts + ( srf->flags & SURF_WIDE ? 12 : 8 );
		for ( i = 0; i < count; i++, in += stride ) {
			const unsigned short *l = (const unsigned short *)in;
			tess.texCoords1[base + i].v[0] = l[0] * ( 1.0f / 65535 );
			tess.texCoords1[base + i].v[1] = l[1] * ( 1.0f / 65535 );
		}
	}
	if ( tess.isFar ) {         // alpha says where which ground is
		const unsigned light = *(const unsigned *)srf->farLight & 0xffffff;
		in = srf->verts + stride - 1;
		for ( i = 0; i < count; i++, in += stride ) {
			*(unsigned *)tess.vertexColors[base + i].v = light | ( srf->flags & SURF_HAS_COLOR ? (unsigned)*in << 24 : 0xff000000u );
		}
	} else if ( srf->flags & SURF_HAS_COLOR ) {
		in = srf->verts + stride - 4;
		for ( i = 0; i < count; i++, in += stride ) {
			*(int *)tess.vertexColors[base + i].v = *(const int *)in;
		}
	} else {
		memset( tess.vertexColors[base].v, 255, count * 4 );
	}
	if ( tess.shader->needsNormal || tess.dlightBits ) {
		R_Normals( srf, base, index );
	}
	tess.numVertexes += count;
}

/* ----------------------------------------------------------- marks on walls */
#define MAX_VERTS_ON_POLY 32
typedef struct { vec3_t normal; float dist; } side_t;

/* cuts away what is behind; returns how many points stay */
static int R_Chop( int count, vec3_t *in, vec3_t *out, const side_t *s ) {
	float d[MAX_VERTS_ON_POLY];
	int i, n = 0, front = 0, back = 0;
	if ( count > MAX_VERTS_ON_POLY - 2 ) {
		return 0;
	}
	for ( i = 0; i < count; i++ ) {
		d[i] = DotProduct( in[i], s->normal ) - s->dist;
		front += d[i] > 0.5f;
		back += d[i] < -0.5f;
	}
	if ( !front ) {
		return 0;
	}
	for ( i = 0; i < count; i++ ) {
		int next = i + 1 == count ? 0 : i + 1;
		if ( d[i] >= -0.5f || !back ) {
			VectorCopy( in[i], out[n] );
			n++;
		}
		if ( back && ( ( d[i] > 0.5f && d[next] < -0.5f ) || ( d[i] < -0.5f && d[next] > 0.5f ) ) ) {
			float f = d[i] / ( d[i] - d[next] );
			out[n][0] = in[i][0] + f * ( in[next][0] - in[i][0] );
			out[n][1] = in[i][1] + f * ( in[next][1] - in[i][1] );
			out[n][2] = in[i][2] + f * ( in[next][2] - in[i][2] );
			n++;
		}
	}
	return n;
}

static int R_BoxSurfaces( int n, const vec3_t mins, const vec3_t maxs, const vec3_t dir, msurface_t **list, int most, int count ) {
	const rLeaf_t *leaf;
	int i;
	while ( n >= 0 ) {
		const rNode_t *node = &tr.world->nodes[n];
		int s = BoxOnPlaneSide( (float *)mins, (float *)maxs, &tr.world->planes[node->planeNum] );
		if ( s == 3 ) {
			count = R_BoxSurfaces( node->children[0], mins, maxs, dir, list, most, count );
		}
		n = node->children[s != 1];
	}
	leaf = &tr.world->leafs[-1 - n];
	for ( i = 0; i < leaf->numLeafSurfaces && count < most; i++ ) {
		msurface_t *s = &tr.world->surfaces[tr.world->leafSurfaces[leaf->firstLeafSurface + i]];
		int k;
		if ( s->viewCount == tr.viewCount ) {
			continue;
		}
		s->viewCount = tr.viewCount;
		if ( s->shader->surfaceFlags & ( SURF_NOIMPACT | SURF_NOMARKS ) || s->shader->contentFlags & CONTENTS_FOG ) {
			continue;
		}
		for ( k = 0; k < 3 && s->origin[k] - s->radius <= maxs[k] && s->origin[k] + s->radius >= mins[k]; k++ ) { }
		if ( k == 3 ) {
			list[count++] = s;
		}
	}
	return count;
}

/* Fragments of a square mark of which points has the corners. maxFragments < 0: it is projected along the direction,
 * otherwise it lies on every wall without distortion. */
int R_MarkFragments( int orientation, const vec3_t *points, const vec3_t projection,
					 int maxPoints, vec3_t pointBuffer, int maxFragments, markFragment_t *fragmentBuffer ) {
	msurface_t *list[64];
	vec3_t mins, maxs, dir, center, axis[3], middle, clip[2][MAX_VERTS_ON_POLY];
	vec4_t last = { 0, 0, 0, 0 };
	side_t sides[6], walls[4];
	float radius;
	int i, k, j, surfaces, usedPoints = 0, used = 0;
	qboolean along = maxFragments < 0;
	qboolean lastGood = qfalse;

	if ( !tr.world ) {
		return 0;
	}
	maxFragments = abs( maxFragments );
	tr.viewCount++;         // so that no mesh comes twice
	radius = VectorNormalize2( projection, dir ) / 2;
	if ( radius <= 0 ) {
		return 0;
	}
	VectorClear( center );
	ClearBounds( mins, maxs );
	for ( i = 0; i < 4; i++ ) {
		vec3_t p, v1, v2;
		VectorMA( center, 0.25f, points[i], center );
		AddPointToBounds( points[i], mins, maxs );
		VectorMA( points[i], 1 + along * radius * 4, projection, p );
		AddPointToBounds( p, mins, maxs );
		VectorMA( points[i], -20 - along * radius * 4, dir, p );
		AddPointToBounds( p, mins, maxs );
		VectorSubtract( points[( i + 1 ) & 3], points[i], v1 );
		VectorNegate( projection, v2 );
		CrossProduct( v1, v2, sides[i].normal );
		VectorNormalize( sides[i].normal );
		sides[i].dist = DotProduct( sides[i].normal, points[i] );
	}
	VectorCopy( dir, sides[4].normal );
	sides[4].dist = DotProduct( dir, points[0] ) - radius * ( 1 + along * 10 );
	VectorNegate( dir, sides[5].normal );
	sides[5].dist = -DotProduct( dir, points[0] ) - radius * ( 1 + along * 10 );

	surfaces = R_BoxSurfaces( 0, mins, maxs, dir, list, 64, 0 );
	for ( i = 0; i < surfaces; i++ ) {
		const msurface_t *s = list[i];
		for ( k = 0; k < s->numIndexes; k += 3 ) {
			vec4_t plane;
			int n = 3, in = 0;
			markFragment_t *f;
			vec3_t low, high;
			ClearBounds( low, high );
			for ( j = 0; j < 3; j++ ) {
				R_SurfVert( s, s->indexes[k + j], clip[0][j] );
				AddPointToBounds( clip[0][j], low, high );
			}
			if ( low[0] > maxs[0] || low[1] > maxs[1] || low[2] > maxs[2] || high[0] < mins[0] || high[1] < mins[1] || high[2] < mins[2]
				 || !PlaneFromPoints( plane, clip[0][0], clip[0][1], clip[0][2] ) ) {
				continue;
			}
			if ( DotProduct( plane, dir ) > ( along ? -0.1f : -0.01f ) ) {
				continue;       // seen from behind
			}
			if ( !along ) {
				if ( DotProduct( plane, last ) < 0.9999f || fabs( plane[3] - last[3] ) > 0.1f ) {
					float d = DotProduct( center, plane ) - plane[3];
					lastGood = fabs( d ) <= radius;
					Vector4Copy( plane, last );
					VectorMA( center, d, dir, middle );
					VectorMA( middle, plane[3] - DotProduct( middle, plane ), plane, middle );
					VectorCopy( plane, axis[0] );
					PerpendicularVector( axis[1], axis[0] );
					RotatePointAroundVector( axis[2], axis[0], axis[1], (float)orientation );
					CrossProduct( axis[0], axis[2], axis[1] );
					for ( j = 0; j < 4; j++ ) {
						VectorScale( axis[1 + ( j >> 1 )], j & 1 ? -1 : 1, walls[j].normal );
						walls[j].dist = DotProduct( walls[j].normal, middle ) - radius;
					}
				}
				if ( !lastGood ) {
					continue;
				}
			}
			for ( j = 0; j < ( along ? 6 : 4 ) && n; j++ ) {
				n = R_Chop( n, clip[in], clip[!in], along ? &sides[j] : &walls[j] );
				in = !in;
			}
			if ( n < 3 ) {
				continue;
			}
			if ( usedPoints + n > maxPoints ) {
				return used;
			}
			f = &fragmentBuffer[used++];
			f->firstPoint = usedPoints;
			f->numPoints = along ? n : -n;      // < 0: with texture coordinates
			for ( j = 0; j < n; j++, usedPoints++ ) {
				float *p = (float *)pointBuffer + 5 * usedPoints;
				VectorCopy( clip[in][j], p );
				if ( !along ) {
					vec3_t delta;
					VectorSubtract( p, middle, delta );
					p[3] = 0.5f + DotProduct( delta, axis[1] ) * 0.5f / radius;
					p[4] = 0.5f + DotProduct( delta, axis[2] ) * 0.5f / radius;
				}
			}
			if ( used == maxFragments ) {
				return used;
			}
		}
	}
	return used;
}
