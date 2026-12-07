/*
===========================================================================
OpenHazard2 -- Zero-FBO Direct-FX Atmosphere, Bloom, Beam & Shadow Passes

Single-pass, zero-FBO Vulkan visual enhancements ported from OpenHazard 1
for Raspberry Pi 5 (VideoCore VII TBDR) and desktop GPUs:
  - r_fakeBloom + r_dlightFlares + r_lightMotes (unified *bloomHalo batch)
  - r_beamGlow (Phaser / Borg / energy beam Gaussian sheath + cap halos)
  - r_lightShafts (volumetric BSP-clipped lamp light cones, 1 batch)
  - r_atmosphere (room-lit depth-sliced air haze, Early-Z rejected)
  - r_contactShadows (grounded radial floor contact shadows, 1 batch)
  - r_vignette + r_dlightGlow (cinematic edge vignette + peripheral glow,
    rendered strictly after 3D world/sprites and before 2D HUD)

All effects obey live F8 toggle (r_directFx 0/1) with zero vid_restart.
===========================================================================
*/
// SPDX-License-Identifier: GPL-2.0-or-later

#include "tr_local.h"
#include "tr_vbo_imm.h"
#include "vk_local.h"

#include <math.h>
#include <string.h>

#define MAX_BEAM_SHEATHS    64
#define MAX_BEAM_CAP_HALOS  64
#define MAX_CONTACT_SHADOWS 64

typedef struct {
	vec3_t	start;
	vec3_t	end;
	vec3_t	color;
	float	w0;
	float	w1;
	float	alpha;
} beamSheath_t;

typedef struct {
	vec3_t	origin;
	vec3_t	color;
	float	size;
	float	intensity;
} beamCapHalo_t;

typedef struct {
	vec3_t	pos;
	float	radius;
	float	alpha;
} contactShadow_t;

static vec3_t   rb_beamEdgeGlow   = { 0.0f, 0.0f, 0.0f };
static vec3_t   s_dfxSmoothCol    = { 0.14f, 0.17f, 0.21f };
static qboolean s_dfxColInited    = qfalse;
static float    s_dfxLastAtmoTime = -1.0f;
static vec3_t   s_dfxSmoothGlow   = { 0.0f, 0.0f, 0.0f };
static float    s_dfxLastGlowTime = -1.0f;

void RB_DirectFx_Reset( void )
{
	VectorClear( rb_beamEdgeGlow );
	s_dfxSmoothCol[0] = 0.14f;
	s_dfxSmoothCol[1] = 0.17f;
	s_dfxSmoothCol[2] = 0.21f;
	s_dfxColInited = qfalse;
	s_dfxLastAtmoTime = -1.0f;
	VectorClear( s_dfxSmoothGlow );
	s_dfxLastGlowTime = -1.0f;
}

static float DFx_Clamp( float lo, float hi, float v ) {
	if ( v < lo ) return lo;
	if ( v > hi ) return hi;
	return v;
}

static float DFx_Min( float a, float b ) {
	return ( a < b ) ? a : b;
}

static float DFx_Max( float a, float b ) {
	return ( a > b ) ? a : b;
}

static void DFx_AddBeamCapHalo( beamCapHalo_t *caps, int *numCaps,
								const vec3_t pos, const vec3_t col,
								float size, float intensity )
{
	int j;
	for ( j = 0; j < *numCaps; j++ ) {
		if ( DistanceSquared( caps[j].origin, pos ) < 16.0f * 16.0f ) {
			if ( size > caps[j].size ) caps[j].size = size;
			if ( intensity > caps[j].intensity ) {
				caps[j].intensity = intensity;
				VectorCopy( col, caps[j].color );
			}
			return;
		}
	}
	if ( *numCaps >= MAX_BEAM_CAP_HALOS ) {
		return;
	}
	VectorCopy( pos, caps[*numCaps].origin );
	VectorCopy( col, caps[*numCaps].color );
	caps[*numCaps].size = size;
	caps[*numCaps].intensity = intensity;
	( *numCaps )++;
}

static qboolean DFx_AnalyzeBeamShader( qhandle_t hShader, qboolean forceEmissive, const image_t **outImg )
{
	const shader_t *sh = hShader ? R_GetShaderByHandle( hShader ) : NULL;
	if ( !sh || sh->defaultShader ) {
		*outImg = NULL;
		return forceEmissive;
	}
	*outImg = sh->beamGlowImg;
	if ( sh->beamGlowMode == 2 ) {
		return qfalse;
	}
	return ( sh->beamGlowMode == 1 || forceEmissive ) ? qtrue : qfalse;
}

static void DFx_QueueBeamSheath( beamSheath_t *sheaths, int *numSheaths,
								 const vec3_t start, const vec3_t end,
								 float w0, float w1,
								 const vec3_t rawCol, float alpha,
								 const image_t *img )
{
	vec3_t col;
	float len, maxC, luma;
	int j;

	len = Distance( start, end );
	if ( len < 22.0f || len > 4096.0f ) {
		return;
	}

	VectorCopy( rawCol, col );
	if ( img && img->hasBloomColor ) {
		col[0] *= img->bloomColor[0];
		col[1] *= img->bloomColor[1];
		col[2] *= img->bloomColor[2];
	}

	maxC = DFx_Max( col[0], DFx_Max( col[1], col[2] ) );
	if ( maxC < 0.08f || alpha < 0.08f ) {
		return;
	}

	luma = col[0] * 0.299f + col[1] * 0.587f + col[2] * 0.114f;
	col[0] = DFx_Clamp( 0.0f, 1.0f, ( luma + ( col[0] - luma ) * 1.32f ) / maxC );
	col[1] = DFx_Clamp( 0.0f, 1.0f, ( luma + ( col[1] - luma ) * 1.32f ) / maxC );
	col[2] = DFx_Clamp( 0.0f, 1.0f, ( luma + ( col[2] - luma ) * 1.32f ) / maxC );

	/* Deduplicate stacked multi-layer beams to keep TBDR fillrate lean */
	for ( j = 0; j < *numSheaths; j++ ) {
		if ( DistanceSquared( sheaths[j].start, start ) < 18.0f * 18.0f &&
			DistanceSquared( sheaths[j].end, end ) < 24.0f * 24.0f ) {
			if ( w0 > sheaths[j].w0 ) sheaths[j].w0 = w0;
			if ( w1 > sheaths[j].w1 ) sheaths[j].w1 = w1;
			if ( alpha > sheaths[j].alpha ) {
				sheaths[j].alpha = alpha;
				VectorCopy( col, sheaths[j].color );
			}
			return;
		}
	}

	if ( *numSheaths >= MAX_BEAM_SHEATHS ) {
		return;
	}

	VectorCopy( start, sheaths[*numSheaths].start );
	VectorCopy( end, sheaths[*numSheaths].end );
	VectorCopy( col, sheaths[*numSheaths].color );
	sheaths[*numSheaths].w0 = w0;
	sheaths[*numSheaths].w1 = w1;
	sheaths[*numSheaths].alpha = alpha;
	( *numSheaths )++;
}

static void DFx_AppendQuad4( const vec3_t p0, const vec3_t p1, const vec3_t p2, const vec3_t p3,
							 const byte c[4] )
{
	int ndx;

	RB_CHECKOVERFLOW( 4, 6 );

	ndx = tess.numVertexes;
	VectorCopy( p0, tess.xyz[ndx + 0] );
	VectorCopy( p1, tess.xyz[ndx + 1] );
	VectorCopy( p2, tess.xyz[ndx + 2] );
	VectorCopy( p3, tess.xyz[ndx + 3] );

	tess.normal[ndx + 0][0] = tess.normal[ndx + 1][0] = tess.normal[ndx + 2][0] = tess.normal[ndx + 3][0] = 0.0f;
	tess.normal[ndx + 0][1] = tess.normal[ndx + 1][1] = tess.normal[ndx + 2][1] = tess.normal[ndx + 3][1] = 0.0f;
	tess.normal[ndx + 0][2] = tess.normal[ndx + 1][2] = tess.normal[ndx + 2][2] = tess.normal[ndx + 3][2] = 1.0f;

	tess.texCoords[ndx + 0][0][0] = 0.0f; tess.texCoords[ndx + 0][0][1] = 0.0f;
	tess.texCoords[ndx + 1][0][0] = 1.0f; tess.texCoords[ndx + 1][0][1] = 0.0f;
	tess.texCoords[ndx + 2][0][0] = 1.0f; tess.texCoords[ndx + 2][0][1] = 1.0f;
	tess.texCoords[ndx + 3][0][0] = 0.0f; tess.texCoords[ndx + 3][0][1] = 1.0f;

	memcpy( tess.vertexColors[ndx + 0], c, 4 );
	memcpy( tess.vertexColors[ndx + 1], c, 4 );
	memcpy( tess.vertexColors[ndx + 2], c, 4 );
	memcpy( tess.vertexColors[ndx + 3], c, 4 );
	tess.vertexColorValid = qtrue;

	tess.indexes[tess.numIndexes + 0] = ndx + 0;
	tess.indexes[tess.numIndexes + 1] = ndx + 1;
	tess.indexes[tess.numIndexes + 2] = ndx + 2;
	tess.indexes[tess.numIndexes + 3] = ndx + 0;
	tess.indexes[tess.numIndexes + 4] = ndx + 2;
	tess.indexes[tess.numIndexes + 5] = ndx + 3;

	tess.numVertexes += 4;
	tess.numIndexes += 6;
}

static void RB_DirectFx_BeamGlow( beamCapHalo_t *caps, int *outNumCaps )
{
	beamSheath_t sheaths[ MAX_BEAM_SHEATHS ];
	int numSheaths = 0, numCaps = 0;
	int i, drawn = 0;

	*outNumCaps = 0;
	VectorClear( rb_beamEdgeGlow );

	if ( !r_beamGlow || !r_beamGlow->integer || !tr.beamGlowShader ) {
		return;
	}
	if ( backEnd.refdef.num_entities <= 0 && backEnd.refdef.numPolys <= 0 ) {
		return;
	}

	/* 1. Engine RT_BEAM entities (origin -> attachOrigin in EF2) */
	for ( i = 0; i < backEnd.refdef.num_entities; i++ ) {
		const refEntity_t *e = &backEnd.refdef.entities[i].e;
		const image_t *img = NULL;
		float alpha;
		vec3_t rawCol;

		if ( e->reType != RT_BEAM ) {
			continue;
		}
		if ( !DFx_AnalyzeBeamShader( e->customShader, qtrue, &img ) ) {
			continue;
		}
		if ( !e->customShader ) {
			rawCol[0] = 1.0f; rawCol[1] = 0.22f; rawCol[2] = 0.12f;
			alpha = 0.85f;
		} else if ( e->shaderRGBA[0] == 0 && e->shaderRGBA[1] == 0 && e->shaderRGBA[2] == 0 ) {
			rawCol[0] = 1.0f; rawCol[1] = 1.0f; rawCol[2] = 1.0f;
			alpha = ( e->shaderRGBA[3] > 0 ) ? ( e->shaderRGBA[3] * ( 1.0f / 255.0f ) ) : 1.0f;
		} else {
			rawCol[0] = e->shaderRGBA[0] * ( 1.0f / 255.0f );
			rawCol[1] = e->shaderRGBA[1] * ( 1.0f / 255.0f );
			rawCol[2] = e->shaderRGBA[2] * ( 1.0f / 255.0f );
			alpha = ( e->shaderRGBA[3] > 0 ) ? ( e->shaderRGBA[3] * ( 1.0f / 255.0f ) ) : 1.0f;
		}
		DFx_QueueBeamSheath( sheaths, &numSheaths, e->origin, e->attachOrigin, 3.0f, 3.0f, rawCol, alpha, img );
	}

	/* 2. EF2 cg_beam.cpp beams submitted as elongated 4-vertex srfPoly_t quads */
	for ( i = 0; i < backEnd.refdef.numPolys; i++ ) {
		const srfPoly_t *poly = &backEnd.refdef.polys[i];
		const image_t *img = NULL;
		const polyVert_t *v;
		float d01, d12, d23, d30, w0, w1, alpha;
		vec3_t start, end, rawCol;

		if ( poly->numVerts != 4 || !poly->verts || !poly->hShader ) {
			continue;
		}
		if ( !DFx_AnalyzeBeamShader( poly->hShader, qfalse, &img ) ) {
			continue;
		}

		v = poly->verts;
		d01 = Distance( v[0].xyz, v[1].xyz );
		d12 = Distance( v[1].xyz, v[2].xyz );
		d23 = Distance( v[2].xyz, v[3].xyz );
		d30 = Distance( v[3].xyz, v[0].xyz );

		if ( d12 > DFx_Max( d01, d23 ) * 2.5f && d12 >= 22.0f ) {
			VectorAdd( v[0].xyz, v[1].xyz, start ); VectorScale( start, 0.5f, start );
			VectorAdd( v[2].xyz, v[3].xyz, end );   VectorScale( end, 0.5f, end );
			w0 = d01;
			w1 = d23;
		} else if ( d01 > DFx_Max( d12, d30 ) * 2.5f && d01 >= 22.0f ) {
			VectorAdd( v[0].xyz, v[3].xyz, start ); VectorScale( start, 0.5f, start );
			VectorAdd( v[1].xyz, v[2].xyz, end );   VectorScale( end, 0.5f, end );
			w0 = d30;
			w1 = d12;
		} else {
			continue;
		}

		rawCol[0] = v[0].modulate[0] * ( 1.0f / 255.0f );
		rawCol[1] = v[0].modulate[1] * ( 1.0f / 255.0f );
		rawCol[2] = v[0].modulate[2] * ( 1.0f / 255.0f );
		alpha     = ( v[0].modulate[3] > 0 ) ? ( v[0].modulate[3] * ( 1.0f / 255.0f ) ) : 1.0f;

		DFx_QueueBeamSheath( sheaths, &numSheaths, start, end, w0, w1, rawCol, alpha, img );
	}

	if ( numSheaths <= 0 ) {
		return;
	}

	for ( i = 0; i < numSheaths; i++ ) {
		const beamSheath_t *bs = &sheaths[i];
		vec3_t dir, mid, toCam, side, q0, q1, q2, q3;
		float distMid, distStart, distEnd, w0, w1, sw0, sw1, maxSw0, maxSw1, scale;
		int r, g, b;
		byte c[4];

		VectorSubtract( bs->end, bs->start, dir );
		VectorAdd( bs->start, bs->end, mid );
		VectorScale( mid, 0.5f, mid );
		VectorSubtract( backEnd.viewParms.ori.origin, mid, toCam );
		distMid = VectorLength( toCam );
		if ( distMid > 2400.0f ) {
			continue;
		}

		CrossProduct( toCam, dir, side );
		if ( VectorNormalize( side ) < 0.001f ) {
			continue;
		}

		distStart = Distance( backEnd.viewParms.ori.origin, bs->start );
		distEnd   = Distance( backEnd.viewParms.ori.origin, bs->end );
		w0 = ( bs->w0 < 0.5f ) ? 1.5f : bs->w0;
		w1 = ( bs->w1 < 0.5f ) ? w0   : bs->w1;
		sw0 = DFx_Clamp( 4.0f, 22.0f, w0 * 2.8f + 2.5f );
		sw1 = DFx_Clamp( 5.0f, 26.0f, w1 * 3.0f + 3.0f );
		maxSw0 = DFx_Max( 2.8f, distStart * 0.14f );
		maxSw1 = DFx_Max( 3.5f, distEnd   * 0.16f );
		if ( sw0 > maxSw0 ) sw0 = maxSw0;
		if ( sw1 > maxSw1 ) sw1 = maxSw1;

		if ( distStart < 48.0f ) {
			float ew = ( 1.0f - distStart * ( 1.0f / 48.0f ) ) * 0.14f * bs->alpha;
			rb_beamEdgeGlow[0] += bs->color[0] * ew;
			rb_beamEdgeGlow[1] += bs->color[1] * ew;
			rb_beamEdgeGlow[2] += bs->color[2] * ew;
		}

		scale = 0.56f * DFx_Clamp( 0.25f, 1.0f, bs->alpha );
		r = (int)( bs->color[0] * scale * 255.0f );
		g = (int)( bs->color[1] * scale * 255.0f );
		b = (int)( bs->color[2] * scale * 255.0f );
		if ( r > 175 ) r = 175;
		if ( g > 175 ) g = 175;
		if ( b > 175 ) b = 175;
		if ( r + g + b < 8 ) {
			continue;
		}

		if ( !drawn ) {
			RB_BeginSurface( tr.beamGlowShader, 0 );
			drawn = 1;
		}

		VectorMA( bs->start, -sw0, side, q0 );
		VectorMA( bs->start,  sw0, side, q1 );
		VectorMA( bs->end,    sw1, side, q2 );
		VectorMA( bs->end,   -sw1, side, q3 );

		c[0] = (byte)r; c[1] = (byte)g; c[2] = (byte)b; c[3] = 255;
		DFx_AppendQuad4( q0, q1, q2, q3, c );

		DFx_AddBeamCapHalo( caps, &numCaps, bs->start, bs->color,
			DFx_Min( maxSw0 * 1.4f, DFx_Clamp( 5.0f, 13.0f, w0 * 2.2f + 4.0f ) ), 0.50f * bs->alpha );
		DFx_AddBeamCapHalo( caps, &numCaps, bs->end, bs->color,
			DFx_Min( maxSw1 * 1.6f, DFx_Clamp( 10.0f, 24.0f, w1 * 3.2f + 8.0f ) ), 0.70f * bs->alpha );
	}

	if ( drawn ) {
		RB_EndSurface();
	}

	*outNumCaps = numCaps;
}

static void RB_DirectFx_AppendLightMotes( const byte *pvs, int *drawn )
{
	const worldBloomHalo_t *halos;
	int numHalos, i, m, emitted = 0;
	float t;

	if ( !r_lightMotes || !r_lightMotes->integer ) {
		return;
	}
	if ( !tr.world || !tr.world->bloomHalos || tr.world->numBloomHalos <= 0 ) {
		return;
	}

	halos = tr.world->bloomHalos;
	numHalos = tr.world->numBloomHalos;
	t = backEnd.refdef.floatTime;

	for ( i = 0; i < numHalos && emitted < 96; i++ ) {
		const worldBloomHalo_t *h = &halos[i];
		vec3_t mid, toCam, tang1, tang2;
		float dist, distFade;

		if ( h->shaftLength < 36.0f ) {
			continue;
		}
		if ( pvs && h->cluster >= 0 && !( pvs[ h->cluster >> 3 ] & ( 1 << ( h->cluster & 7 ) ) ) ) {
			continue;
		}

		VectorMA( h->origin, h->shaftLength * 0.5f, h->normal, mid );
		VectorSubtract( backEnd.viewParms.ori.origin, mid, toCam );
		dist = VectorLength( toCam );
		if ( dist < 24.0f || dist > 520.0f ) {
			continue;
		}
		if ( -DotProduct( toCam, backEnd.viewParms.ori.axis[0] ) / dist < 0.20f ) {
			continue;
		}

		distFade = ( dist > 300.0f ) ? ( ( 520.0f - dist ) * ( 1.0f / 220.0f ) ) : 1.0f;
		PerpendicularVector( tang1, h->normal );
		CrossProduct( h->normal, tang1, tang2 );

		for ( m = 0; m < 6 && emitted < 96; m++ ) {
			unsigned int seed = (unsigned int)( i * 73856093u ^ m * 19349663u ^ 0x5bd1e995u );
			float h0 = ( ( seed & 0xFFu ) * ( 1.0f / 255.0f ) );
			float h1 = ( ( ( seed >> 8 ) & 0xFFu ) * ( 1.0f / 255.0f ) );
			float h2 = ( ( ( seed >> 16 ) & 0xFFu ) * ( 1.0f / 255.0f ) );
			float h3 = ( ( ( seed >> 24 ) & 0xFFu ) * ( 1.0f / 255.0f ) );
			float speed = 0.055f + h0 * 0.055f;
			float frac = fmodf( h1 + t * speed, 1.0f );
			float phase = h2 * 6.2831853f;
			float angle = phase + t * ( 0.25f + h3 * 0.20f );
			float coneRad = h->radius * ( 0.35f + 0.65f * frac ) * ( 0.25f + 0.75f * h3 );
			float lifeFade = sinf( frac * (float)M_PI );
			float twinkle = 0.50f + 0.50f * sinf( t * 2.2f + phase * 1.9f );
			float alpha = 0.32f * h->intensity * distFade * lifeFade * twinkle;
			float mSize = 1.5f + h0 * 1.4f;
			vec3_t pos, left, up;
			byte c[4];
			int r, g, b;

			r = (int)( h->color[0] * alpha * 255.0f );
			g = (int)( h->color[1] * alpha * 255.0f );
			b = (int)( h->color[2] * alpha * 255.0f );
			if ( r > 90 ) r = 90;
			if ( g > 90 ) g = 90;
			if ( b > 90 ) b = 90;
			if ( r + g + b < 4 ) {
				continue;
			}

			if ( !*drawn ) {
				RB_BeginSurface( tr.bloomHaloShader, 0 );
				*drawn = 1;
			}

			VectorMA( h->origin, frac * h->shaftLength, h->normal, pos );
			VectorMA( pos, cosf( angle ) * coneRad, tang1, pos );
			VectorMA( pos, sinf( angle ) * coneRad, tang2, pos );

			VectorScale( backEnd.viewParms.ori.axis[1], mSize, left );
			VectorScale( backEnd.viewParms.ori.axis[2], mSize, up );

			c[0] = (byte)r; c[1] = (byte)g; c[2] = (byte)b; c[3] = 255;
			RB_AddQuadStamp( pos, left, up, c );
			emitted++;
		}
	}
}

static void RB_DirectFx_BloomHalos( const byte *pvs, const beamCapHalo_t *caps, int numCaps )
{
	const dlight_t *l;
	int i, drawn = 0;
	qboolean doStatic, doDynamic, doMotes;
	float fakeIntensity;

	if ( !tr.bloomHaloShader ) {
		return;
	}

	fakeIntensity = r_fakeBloomIntensity ? DFx_Clamp( 0.0f, 1.5f, r_fakeBloomIntensity->value ) : 0.60f;
	doStatic = ( r_fakeBloom && r_fakeBloom->integer && fakeIntensity > 0.01f &&
		tr.world && tr.world->bloomHalos && tr.world->numBloomHalos > 0 ) ? qtrue : qfalse;
	doDynamic = ( r_dlightFlares && r_dlightFlares->integer &&
		backEnd.refdef.num_dlights > 0 ) ? qtrue : qfalse;
	doMotes = ( r_lightMotes && r_lightMotes->integer &&
		tr.world && tr.world->bloomHalos && tr.world->numBloomHalos > 0 ) ? qtrue : qfalse;

	if ( !doStatic && !doDynamic && !doMotes && numCaps <= 0 ) {
		return;
	}

	/* 1. Static map light fixture soft Gaussian Fake-Bloom halos */
	if ( doStatic ) {
		const worldBloomHalo_t *halos = tr.world->bloomHalos;
		int numHalos = tr.world->numBloomHalos;

		for ( i = 0; i < numHalos; i++ ) {
			const worldBloomHalo_t *h = &halos[i];
			vec3_t toCam, center, left, up;
			float dist, invDist, fwdDot, facing, distFade, scale, nudge, size;
			byte c[4];
			int r, g, b;

			if ( pvs && h->cluster >= 0 && !( pvs[ h->cluster >> 3 ] & ( 1 << ( h->cluster & 7 ) ) ) ) {
				continue;
			}

			VectorSubtract( backEnd.viewParms.ori.origin, h->origin, toCam );
			dist = VectorLength( toCam );
			if ( dist < 18.0f || dist > 1350.0f ) {
				continue;
			}
			invDist = 1.0f / dist;

			fwdDot = -DotProduct( toCam, backEnd.viewParms.ori.axis[0] ) * invDist;
			if ( fwdDot < 0.25f ) {
				continue;
			}

			if ( h->normal[0] || h->normal[1] || h->normal[2] ) {
				float ndot = DotProduct( h->normal, toCam ) * invDist;
				if ( ndot <= -0.25f ) {
					continue;
				}
				facing = DFx_Clamp( 0.0f, 1.0f, ndot * 1.25f + 0.35f );
			} else {
				facing = 1.0f;
			}

			distFade = 1.0f;
			if ( dist < 56.0f ) {
				distFade = ( dist - 18.0f ) * ( 1.0f / 38.0f );
			} else if ( dist > 750.0f ) {
				distFade = ( 1350.0f - dist ) * ( 1.0f / 600.0f );
			}

			scale = 0.68f * fakeIntensity * h->intensity * facing * distFade;
			r = (int)( h->color[0] * scale * 255.0f );
			g = (int)( h->color[1] * scale * 255.0f );
			b = (int)( h->color[2] * scale * 255.0f );
			if ( r > 195 ) r = 195;
			if ( g > 195 ) g = 195;
			if ( b > 195 ) b = 195;
			if ( r + g + b < 10 ) {
				continue;
			}

			if ( !drawn ) {
				RB_BeginSurface( tr.bloomHaloShader, 0 );
				drawn = 1;
			}

			size = DFx_Min( h->radius, dist * 0.32f );
			nudge = DFx_Min( size * 0.38f, dist * 0.22f );
			center[0] = h->origin[0] + toCam[0] * ( invDist * nudge );
			center[1] = h->origin[1] + toCam[1] * ( invDist * nudge );
			center[2] = h->origin[2] + toCam[2] * ( invDist * nudge );

			VectorScale( backEnd.viewParms.ori.axis[1], size, left );
			VectorScale( backEnd.viewParms.ori.axis[2], size, up );

			c[0] = (byte)r; c[1] = (byte)g; c[2] = (byte)b; c[3] = 255;
			RB_AddQuadStamp( center, left, up, c );
		}
	}

	/* 2. Dynamic light soft Gaussian bloom halos (phasers, explosions, Borg energy) */
	if ( doDynamic ) {
		l = backEnd.refdef.dlights;
		for ( i = 0; i < backEnd.refdef.num_dlights; i++, l++ ) {
			vec3_t toCam, center, left, up;
			float dist, invDist, camFade, radScale, size, scale, nudge;
			byte c[4];
			int r, g, b;

			if ( l->radius < 24.0f ) {
				continue;
			}

			VectorSubtract( backEnd.viewParms.ori.origin, l->origin, toCam );
			dist = VectorLength( toCam );
			if ( dist < 36.0f ) {
				continue;
			}
			if ( DotProduct( toCam, backEnd.viewParms.ori.axis[0] ) >= 0.0f ) {
				continue;
			}

			camFade = ( dist < 84.0f ) ? ( ( dist - 36.0f ) * ( 1.0f / 48.0f ) ) : 1.0f;
			radScale = DFx_Clamp( 0.28f, 1.0f, l->radius * ( 1.0f / 260.0f ) );
			scale = 0.36f * radScale * camFade;
			r = (int)( l->color[0] * scale * 255.0f );
			g = (int)( l->color[1] * scale * 255.0f );
			b = (int)( l->color[2] * scale * 255.0f );
			if ( r > 170 ) r = 170;
			if ( g > 170 ) g = 170;
			if ( b > 170 ) b = 170;
			if ( r + g + b < 10 ) {
				continue;
			}

			if ( !drawn ) {
				RB_BeginSurface( tr.bloomHaloShader, 0 );
				drawn = 1;
			}

			invDist = 1.0f / dist;
			nudge = DFx_Min( dist * 0.22f, 14.0f );
			center[0] = l->origin[0] + toCam[0] * ( invDist * nudge );
			center[1] = l->origin[1] + toCam[1] * ( invDist * nudge );
			center[2] = l->origin[2] + toCam[2] * ( invDist * nudge );

			size = DFx_Clamp( 14.0f, 42.0f, l->radius * 0.16f );
			VectorScale( backEnd.viewParms.ori.axis[1], size, left );
			VectorScale( backEnd.viewParms.ori.axis[2], size, up );

			c[0] = (byte)r; c[1] = (byte)g; c[2] = (byte)b; c[3] = 255;
			RB_AddQuadStamp( center, left, up, c );
		}
	}

	/* 3. Beam muzzle & impact cap halos (merged into the same *bloomHalo draw!) */
	for ( i = 0; i < numCaps; i++ ) {
		const beamCapHalo_t *h = &caps[i];
		vec3_t toCam, center, left, up;
		float dist, invDist, camFade, nudge;
		byte c[4];
		int r, g, b;

		VectorSubtract( backEnd.viewParms.ori.origin, h->origin, toCam );
		dist = VectorLength( toCam );
		if ( dist < 8.0f || dist > 2400.0f ) {
			continue;
		}
		invDist = 1.0f / dist;
		if ( -DotProduct( toCam, backEnd.viewParms.ori.axis[0] ) * invDist < 0.15f ) {
			continue;
		}

		camFade = ( dist < 26.0f ) ? ( ( dist - 8.0f ) * ( 1.0f / 18.0f ) ) : 1.0f;
		r = (int)( h->color[0] * h->intensity * camFade * 255.0f );
		g = (int)( h->color[1] * h->intensity * camFade * 255.0f );
		b = (int)( h->color[2] * h->intensity * camFade * 255.0f );
		if ( r > 195 ) r = 195;
		if ( g > 195 ) g = 195;
		if ( b > 195 ) b = 195;
		if ( r + g + b < 8 ) {
			continue;
		}

		if ( !drawn ) {
			RB_BeginSurface( tr.bloomHaloShader, 0 );
			drawn = 1;
		}

		nudge = DFx_Min( dist * 0.25f, 10.0f );
		center[0] = h->origin[0] + toCam[0] * ( invDist * nudge );
		center[1] = h->origin[1] + toCam[1] * ( invDist * nudge );
		center[2] = h->origin[2] + toCam[2] * ( invDist * nudge );

		VectorScale( backEnd.viewParms.ori.axis[1], h->size, left );
		VectorScale( backEnd.viewParms.ori.axis[2], h->size, up );

		c[0] = (byte)r; c[1] = (byte)g; c[2] = (byte)b; c[3] = 255;
		RB_AddQuadStamp( center, left, up, c );
	}

	/* 4. Floating dust & energy motes inside nearby light shafts (same batch!) */
	if ( doMotes ) {
		RB_DirectFx_AppendLightMotes( pvs, &drawn );
	}

	if ( drawn ) {
		RB_EndSurface();
	}
}

static void RB_DirectFx_LightShafts( const byte *pvs )
{
	int i, drawn = 0;
	float shaftIntensity;
	const worldBloomHalo_t *halos;
	int numHalos;

	if ( !r_lightShafts || !r_lightShafts->integer || !tr.lightShaftShader ) {
		return;
	}
	if ( !tr.world || !tr.world->bloomHalos || tr.world->numBloomHalos <= 0 ) {
		return;
	}

	shaftIntensity = r_lightShaftsIntensity ? DFx_Clamp( 0.0f, 1.5f, r_lightShaftsIntensity->value ) : 0.50f;
	if ( shaftIntensity < 0.01f ) {
		return;
	}

	halos = tr.world->bloomHalos;
	numHalos = tr.world->numBloomHalos;

	for ( i = 0; i < numHalos && drawn < 12; i++ ) {
		const worldBloomHalo_t *h = &halos[i];
		vec3_t mid, toCam, side, p0, p1, q0, q1, q2, q3;
		float dist, invDist, fwdDot, axisDot, angleFade, distFade, scale, w0, w1;
		int r, g, b;
		byte c[4];

		if ( h->shaftLength < 34.0f ) {
			continue;
		}
		if ( pvs && h->cluster >= 0 && !( pvs[ h->cluster >> 3 ] & ( 1 << ( h->cluster & 7 ) ) ) ) {
			continue;
		}

		VectorMA( h->origin, h->shaftLength * 0.5f, h->normal, mid );
		VectorSubtract( backEnd.viewParms.ori.origin, mid, toCam );
		dist = VectorLength( toCam );
		if ( dist < 44.0f || dist > 780.0f ) {
			continue;
		}
		invDist = 1.0f / dist;

		fwdDot = -DotProduct( toCam, backEnd.viewParms.ori.axis[0] ) * invDist;
		if ( fwdDot < 0.15f ) {
			continue;
		}

		CrossProduct( h->normal, toCam, side );
		if ( VectorNormalize( side ) < 0.001f ) {
			continue;
		}

		axisDot = fabsf( DotProduct( h->normal, toCam ) * invDist );
		angleFade = sqrtf( DFx_Max( 0.0f, 1.0f - axisDot * axisDot ) );
		if ( angleFade < 0.16f ) {
			continue;
		}

		distFade = 1.0f;
		if ( dist < 96.0f ) {
			distFade = ( dist - 44.0f ) * ( 1.0f / 52.0f );
		} else if ( dist > 480.0f ) {
			distFade = ( 780.0f - dist ) * ( 1.0f / 300.0f );
		}

		scale = 0.22f * shaftIntensity * h->intensity * angleFade * distFade;
		r = (int)( h->color[0] * scale * 255.0f );
		g = (int)( h->color[1] * scale * 255.0f );
		b = (int)( h->color[2] * scale * 255.0f );
		if ( r > 70 ) r = 70;
		if ( g > 70 ) g = 70;
		if ( b > 70 ) b = 70;
		if ( r + g + b < 4 ) {
			continue;
		}

		if ( !drawn ) {
			RB_BeginSurface( tr.lightShaftShader, 0 );
		}
		drawn++;

		VectorCopy( h->origin, p0 );
		VectorMA( h->origin, h->shaftLength, h->normal, p1 );
		w0 = h->radius * 0.36f;
		w1 = h->radius * 0.78f;

		VectorMA( p0, -w0, side, q0 );
		VectorMA( p0,  w0, side, q1 );
		VectorMA( p1,  w1, side, q2 );
		VectorMA( p1, -w1, side, q3 );

		c[0] = (byte)r; c[1] = (byte)g; c[2] = (byte)b; c[3] = 255;
		DFx_AppendQuad4( q0, q1, q2, q3, c );
	}

	if ( drawn ) {
		RB_EndSurface();
	}
}

static void RB_DirectFx_ContactShadows( void )
{
	contactShadow_t shadows[ MAX_CONTACT_SHADOWS ];
	int numShadows = 0;
	int i, j;

	if ( !r_contactShadows || !r_contactShadows->integer || !tr.contactShadowShader ) {
		return;
	}
	if ( r_shadows && r_shadows->integer >= 2 ) {
		return; /* stencil shadow volumes already active */
	}
	if ( !tr.world || !tr.world->nodes || backEnd.refdef.num_entities <= 0 ) {
		return;
	}

	for ( i = 0; i < backEnd.refdef.num_entities; i++ ) {
		const trRefEntity_t *ent = &backEnd.refdef.entities[i];
		const model_t *mod;
		vec3_t mins, maxs, toEnt;
		float dist2, dist, sc, rx, ry, rad, floorZ, feetZ, height, shRad, heightFade, distFade, shAlpha;
		qboolean foundFloor = qfalse;

		if ( ent->e.reType != RT_MODEL || !ent->e.hModel ) {
			continue;
		}
		if ( ent->e.renderfx & ( RF_FIRST_PERSON | RF_DEPTHHACK | RF_WEAPONMODEL | RF_DONTDRAW | RF_INVISIBLE | RF_SKYENTITY ) ) {
			continue;
		}
		if ( ( ent->e.renderfx & RF_THIRD_PERSON ) && !backEnd.viewParms.isPortal && !backEnd.viewParms.isMirror ) {
			continue;
		}

		mod = R_GetModelByHandle( ent->e.hModel );
		if ( !mod || mod->type != MOD_TIKI || !mod->d.tiki || !mod->d.tiki->a ) {
			continue;
		}

		dist2 = DistanceSquared( backEnd.viewParms.ori.origin, ent->e.origin );
		if ( dist2 > 920.0f * 920.0f ) {
			continue;
		}

		VectorSubtract( ent->e.origin, backEnd.viewParms.ori.origin, toEnt );
		if ( DotProduct( toEnt, backEnd.viewParms.ori.axis[0] ) < -48.0f ) {
			continue;
		}

		R_ModelBounds( ent->e.hModel, mins, maxs );
		sc = ( ent->e.scale > 0.01f ) ? ent->e.scale : 1.0f;
		rx = ( maxs[0] - mins[0] ) * 0.5f * sc;
		ry = ( maxs[1] - mins[1] ) * 0.5f * sc;
		rad = DFx_Max( rx, ry );
		if ( rad < 7.0f || rad > 56.0f ) {
			continue;
		}

		if ( ( ent->e.renderfx & RF_SHADOW_PLANE ) &&
			ent->e.shadowPlane < ent->e.origin[2] + 8.0f &&
			( ent->e.origin[2] - ent->e.shadowPlane ) < 72.0f ) {
			floorZ = ent->e.shadowPlane;
			foundFloor = qtrue;
		} else {
			vec3_t probe;
			float dz;
			probe[0] = ent->e.origin[0];
			probe[1] = ent->e.origin[1];
			probe[2] = ent->e.origin[2] + 4.0f;
			if ( R_WorldPointCluster( probe ) < 0 ) {
				continue;
			}
			for ( dz = 18.0f; dz <= 72.0f; dz += 18.0f ) {
				probe[2] = ent->e.origin[2] + 4.0f - dz;
				if ( R_WorldPointCluster( probe ) < 0 ) {
					float lo = probe[2];
					float hi = probe[2] + 18.0f;
					int b;
					for ( b = 0; b < 4; b++ ) {
						float midZ = 0.5f * ( lo + hi );
						probe[2] = midZ;
						if ( R_WorldPointCluster( probe ) < 0 ) {
							lo = midZ;
						} else {
							hi = midZ;
						}
					}
					floorZ = hi;
					foundFloor = qtrue;
					break;
				}
			}
		}

		if ( !foundFloor ) {
			continue;
		}

		feetZ = ent->e.origin[2] + mins[2] * sc;
		height = feetZ - floorZ;
		if ( height < 0.0f ) height = 0.0f;
		if ( height > 44.0f ) {
			continue;
		}

		dist = sqrtf( dist2 );
		heightFade = 1.0f - height * ( 1.0f / 46.0f );
		distFade = ( dist > 620.0f ) ? ( ( 920.0f - dist ) * ( 1.0f / 300.0f ) ) : 1.0f;
		shRad = DFx_Clamp( 15.0f, 34.0f, rad * 1.15f + 5.0f ) * ( 1.0f + height * 0.008f );
		shAlpha = 0.50f * heightFade * distFade;
		if ( shAlpha < 0.04f ) {
			continue;
		}

		for ( j = 0; j < numShadows; j++ ) {
			float dx = shadows[j].pos[0] - ent->e.origin[0];
			float dy = shadows[j].pos[1] - ent->e.origin[1];
			float dz = fabsf( shadows[j].pos[2] - floorZ );
			if ( ( dx * dx + dy * dy ) < 18.0f * 18.0f && dz < 14.0f ) {
				if ( shRad > shadows[j].radius ) shadows[j].radius = shRad;
				if ( shAlpha > shadows[j].alpha ) shadows[j].alpha = shAlpha;
				break;
			}
		}
		if ( j < numShadows ) {
			continue;
		}
		if ( numShadows >= MAX_CONTACT_SHADOWS ) {
			break;
		}

		shadows[numShadows].pos[0] = ent->e.origin[0];
		shadows[numShadows].pos[1] = ent->e.origin[1];
		shadows[numShadows].pos[2] = floorZ;
		shadows[numShadows].radius = shRad;
		shadows[numShadows].alpha = shAlpha;
		numShadows++;
	}

	if ( numShadows <= 0 ) {
		return;
	}

	RB_BeginSurface( tr.contactShadowShader, 0 );
	for ( i = 0; i < numShadows; i++ ) {
		vec3_t center, left, up;
		byte c[4];
		int a = (int)( shadows[i].alpha * 255.0f + 0.5f );
		if ( a > 145 ) a = 145;
		center[0] = shadows[i].pos[0];
		center[1] = shadows[i].pos[1];
		center[2] = shadows[i].pos[2] + 1.25f;
		left[0] = shadows[i].radius; left[1] = 0.0f; left[2] = 0.0f;
		up[0]   = 0.0f; up[1] = shadows[i].radius; up[2] = 0.0f;
		c[0] = 0; c[1] = 0; c[2] = 0; c[3] = (byte)a;
		RB_AddQuadStamp( center, left, up, c );
	}
	RB_EndSurface();
}

static void DFx_SampleRoomAmbient( const vec3_t camPos, vec3_t outCol )
{
	float sumR = 0.0f, sumG = 0.0f, sumB = 0.0f, sumW = 0.0f;

	if ( tr.world && tr.world->nodes ) {
		mnode_t *leaf = R_WorldPointLeaf( camPos );
		if ( leaf && leaf->lights && leaf->numlights > 0 ) {
			int i;
			for ( i = 0; i < leaf->numlights; i++ ) {
				const spherel_t *sl = leaf->lights[i];
				float d, w;
				if ( !sl ) continue;
				d = Distance( camPos, sl->origin );
				w = sl->brightness / ( 120.0f + d );
				if ( w < 0.001f ) continue;
				sumR += sl->color[0] * w;
				sumG += sl->color[1] * w;
				sumB += sl->color[2] * w;
				sumW += w;
			}
		}
	}

	if ( sumW > 0.001f ) {
		float scale = 1.0f / sumW;
		/* EF2 sphere light colors may be in [0..1] or [0..255]; normalize cleanly */
		float r = sumR * scale;
		float g = sumG * scale;
		float b = sumB * scale;
		float peak = DFx_Max( r, DFx_Max( g, b ) );
		if ( peak > 2.0f ) {
			r *= ( 1.0f / 255.0f );
			g *= ( 1.0f / 255.0f );
			b *= ( 1.0f / 255.0f );
		}
		outCol[0] = DFx_Clamp( 0.05f, 0.36f, r * 0.34f ) * 0.70f + 0.13f * 0.30f;
		outCol[1] = DFx_Clamp( 0.05f, 0.36f, g * 0.34f ) * 0.70f + 0.16f * 0.30f;
		outCol[2] = DFx_Clamp( 0.05f, 0.36f, b * 0.34f ) * 0.70f + 0.20f * 0.30f;
	} else {
		outCol[0] = 0.13f;
		outCol[1] = 0.16f;
		outCol[2] = 0.20f;
	}
}

static void RB_DirectFx_Atmosphere( void )
{
	static const float sliceDist[2]  = { 620.0f, 1250.0f };
	static const float sliceAlpha[2] = { 0.036f, 0.044f  };
	vec3_t targetCol, camPos;
	float intensity, tanX, tanY, maxZ, now, dt, blend;
	int i, drawn = 0;

	if ( !r_atmosphere || !r_atmosphere->integer || !tr.atmosphereShader ) {
		return;
	}
	if ( backEnd.viewParms.isPortal || backEnd.viewParms.isMirror ) {
		return;
	}

	intensity = r_atmosphereIntensity ? DFx_Clamp( 0.0f, 1.5f, r_atmosphereIntensity->value ) : 0.50f;
	if ( intensity < 0.01f ) {
		return;
	}

	VectorCopy( backEnd.viewParms.ori.origin, camPos );
	DFx_SampleRoomAmbient( camPos, targetCol );

	now = backEnd.refdef.floatTime;
	if ( !s_dfxColInited || s_dfxLastAtmoTime < 0.0f || now < s_dfxLastAtmoTime ) {
		VectorCopy( targetCol, s_dfxSmoothCol );
		s_dfxColInited = qtrue;
	} else {
		dt = DFx_Clamp( 0.0f, 0.25f, now - s_dfxLastAtmoTime );
		blend = 1.0f - expf( -3.6f * dt );
		s_dfxSmoothCol[0] += ( targetCol[0] - s_dfxSmoothCol[0] ) * blend;
		s_dfxSmoothCol[1] += ( targetCol[1] - s_dfxSmoothCol[1] ) * blend;
		s_dfxSmoothCol[2] += ( targetCol[2] - s_dfxSmoothCol[2] ) * blend;
	}
	s_dfxLastAtmoTime = now;

	tanX = tanf( DEG2RAD( backEnd.viewParms.fovX * 0.5f ) ) * 1.06f;
	tanY = tanf( DEG2RAD( backEnd.viewParms.fovY * 0.5f ) ) * 1.06f;
	maxZ = ( backEnd.viewParms.zFar > 64.0f ) ? ( backEnd.viewParms.zFar * 0.94f ) : 4096.0f;

	for ( i = 0; i < 2; i++ ) {
		vec3_t center, left, up;
		byte c[4];
		float d = sliceDist[i];
		int a;

		if ( d >= maxZ ) {
			break;
		}
		a = (int)( sliceAlpha[i] * intensity * 255.0f + 0.5f );
		if ( a < 1 ) {
			continue;
		}
		if ( a > 18 ) {
			a = 18;
		}

		if ( !drawn ) {
			RB_BeginSurface( tr.atmosphereShader, 0 );
			drawn = 1;
		}

		VectorMA( camPos, d, backEnd.viewParms.ori.axis[0], center );
		VectorScale( backEnd.viewParms.ori.axis[1], d * tanX, left );
		VectorScale( backEnd.viewParms.ori.axis[2], d * tanY, up );

		c[0] = (byte)( s_dfxSmoothCol[0] * 255.0f );
		c[1] = (byte)( s_dfxSmoothCol[1] * 255.0f );
		c[2] = (byte)( s_dfxSmoothCol[2] * 255.0f );
		c[3] = (byte)a;

		RB_AddQuadStamp( center, left, up, c );
	}

	if ( drawn ) {
		RB_EndSurface();
	}
}

void RB_DirectFx_RenderWorld3D( void )
{
	beamCapHalo_t beamCaps[ MAX_BEAM_CAP_HALOS ];
	int numBeamCaps = 0;
	const byte *pvs = NULL;
	int camCluster;

	if ( !r_directFx || !r_directFx->integer ) {
		VectorClear( rb_beamEdgeGlow );
		return;
	}
	if ( backEnd.isHyperspace || backEnd.viewParms.isPortal || backEnd.viewParms.isMirror ||
		backEnd.viewParms.isPortalSky || ( backEnd.refdef.rdflags & RDF_NOWORLDMODEL ) ) {
		if ( !backEnd.viewParms.isPortal && !backEnd.viewParms.isMirror ) {
			VectorClear( rb_beamEdgeGlow );
		}
		return;
	}

	if ( tr.world && tr.world->vis && tr.world->nodes ) {
		camCluster = R_WorldPointCluster( backEnd.viewParms.ori.origin );
		if ( camCluster >= 0 && camCluster < tr.world->numClusters ) {
			pvs = tr.world->vis + camCluster * tr.world->clusterBytes;
		}
	}

	backEnd.currentEntity = &tr.worldEntity;
	backEnd.ori = backEnd.viewParms.world;
	RB_LoadModelViewMatrix( backEnd.viewParms.world.modelMatrix );
	vkDepthRange( 0.0, 1.0 );
	tess.no_global_fog = qtrue;

	RB_DirectFx_ContactShadows();
	RB_DirectFx_Atmosphere();
	RB_DirectFx_BeamGlow( beamCaps, &numBeamCaps );
	RB_DirectFx_LightShafts( pvs );
	RB_DirectFx_BloomHalos( pvs, beamCaps, numBeamCaps );

	tess.no_global_fog = qfalse;
}

void RB_DirectFx_RenderOverlay( void )
{
	float strength = 0.0f;
	int vigAlpha = 0;
	qboolean doVig = qfalse;
	qboolean doGlow = qfalse;
	vec3_t targetGlow = { 0.0f, 0.0f, 0.0f };
	int modelViewMark, projectionMark;
	vec3_t q0 = { -1.0f, -1.0f, 0.0f };
	vec3_t q1 = {  1.0f, -1.0f, 0.0f };
	vec3_t q2 = {  1.0f,  1.0f, 0.0f };
	vec3_t q3 = { -1.0f,  1.0f, 0.0f };
	byte c[4];

	if ( !r_directFx || !r_directFx->integer ) {
		VectorClear( s_dfxSmoothGlow );
		s_dfxLastGlowTime = -1.0f;
		return;
	}
	if ( backEnd.isHyperspace || backEnd.viewParms.isPortal || backEnd.viewParms.isMirror ||
		backEnd.viewParms.isPortalSky || ( backEnd.refdef.rdflags & RDF_NOWORLDMODEL ) ) {
		return;
	}

	if ( r_vignette && tr.vignetteShader ) {
		strength = DFx_Clamp( 0.0f, 0.5f, r_vignette->value );
		if ( strength >= 0.005f ) {
			vigAlpha = (int)( strength * 255.0f + 0.5f );
			if ( vigAlpha > 255 ) vigAlpha = 255;
			if ( vigAlpha > 0 ) {
				doVig = qtrue;
			}
		}
	}

	if ( r_dlightGlow && r_dlightGlow->integer && tr.edgeGlowShader ) {
		int i;
		float now = backEnd.refdef.floatTime;
		float dt = ( s_dfxLastGlowTime >= 0.0f && now >= s_dfxLastGlowTime )
				   ? DFx_Clamp( 0.0f, 0.25f, now - s_dfxLastGlowTime ) : 0.016f;
		s_dfxLastGlowTime = now;

		for ( i = 0; i < backEnd.refdef.num_dlights; i++ ) {
			const dlight_t *l = &backEnd.refdef.dlights[i];
			float range = l->radius * 1.45f + 110.0f;
			float dist = Distance( backEnd.viewParms.ori.origin, l->origin );
			if ( dist < range && range > 1.0f ) {
				float fall = 1.0f - ( dist / range );
				float w = fall * fall * 0.24f;
				targetGlow[0] += l->color[0] * w;
				targetGlow[1] += l->color[1] * w;
				targetGlow[2] += l->color[2] * w;
			}
		}
		targetGlow[0] = DFx_Clamp( 0.0f, 0.26f, targetGlow[0] + rb_beamEdgeGlow[0] );
		targetGlow[1] = DFx_Clamp( 0.0f, 0.26f, targetGlow[1] + rb_beamEdgeGlow[1] );
		targetGlow[2] = DFx_Clamp( 0.0f, 0.26f, targetGlow[2] + rb_beamEdgeGlow[2] );

		for ( i = 0; i < 3; i++ ) {
			float rate = ( targetGlow[i] > s_dfxSmoothGlow[i] ) ? 36.0f : 12.0f;
			float blend = 1.0f - expf( -rate * dt );
			s_dfxSmoothGlow[i] += ( targetGlow[i] - s_dfxSmoothGlow[i] ) * blend;
		}
		if ( s_dfxSmoothGlow[0] + s_dfxSmoothGlow[1] + s_dfxSmoothGlow[2] > 0.012f ) {
			doGlow = qtrue;
		}
	} else {
		VectorClear( s_dfxSmoothGlow );
		s_dfxLastGlowTime = -1.0f;
	}

	if ( !doVig && !doGlow ) {
		return;
	}

	backEnd.currentEntity = &tr.worldEntity;
	backEnd.ori = backEnd.viewParms.world;

	modelViewMark = RB_ModelViewDepth();
	projectionMark = RB_ProjectionDepth();
	RB_PushModelView();
	RB_LoadIdentityModelView();
	RB_PushProjection();
	RB_LoadIdentityProjection();
	RB_OrthoProjection( -1.0, 1.0, -1.0, 1.0, -1.0, 1.0 );

	tess.no_global_fog = qtrue;

	if ( doVig ) {
		c[0] = 0; c[1] = 0; c[2] = 0; c[3] = (byte)vigAlpha;
		RB_BeginSurface( tr.vignetteShader, 0 );
		DFx_AppendQuad4( q0, q1, q2, q3, c );
		RB_EndSurface();
	}

	if ( doGlow ) {
		c[0] = (byte)( DFx_Clamp( 0.0f, 1.0f, s_dfxSmoothGlow[0] ) * 255.0f );
		c[1] = (byte)( DFx_Clamp( 0.0f, 1.0f, s_dfxSmoothGlow[1] ) * 255.0f );
		c[2] = (byte)( DFx_Clamp( 0.0f, 1.0f, s_dfxSmoothGlow[2] ) * 255.0f );
		c[3] = 255;
		RB_BeginSurface( tr.edgeGlowShader, 0 );
		DFx_AppendQuad4( q0, q1, q2, q3, c );
		RB_EndSurface();
	}

	tess.no_global_fog = qfalse;

	RB_PopProjectionTo( projectionMark );
	RB_PopModelViewTo( modelViewMark );
}
