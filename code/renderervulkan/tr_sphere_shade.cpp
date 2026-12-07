/*
===========================================================================
This file is part of the port of Star Trek: Voyager -- Elite Force II, whose
engine descends from id Tech 3 through OpenMoHAA.

It is free software; you can redistribute it and/or modify it under the terms of
the GNU General Public License as published by the Free Software Foundation;
either version 2 of the License, or (at your option) any later version.

It is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY;
without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR
PURPOSE.  See the GNU General Public License, COPYING.txt at the repository
root, for more details.
===========================================================================
*/
// SPDX-License-Identifier: GPL-2.0-or-later
// Modified 2026-10-04 for this port; the changes are listed in PROVENANCE.tsv.
/*
===========================================================================
Copyright (C) 2024 the OpenMoHAA team

This file is part of OpenMoHAA source code.

OpenMoHAA source code is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation; either version 2 of the License,
or (at your option) any later version.

OpenMoHAA source code is distributed in the hope that it will be
useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with OpenMoHAA source code; if not, write to the Free Software
Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
===========================================================================
*/
// SPDX-License-Identifier: GPL-2.0-or-later


#include "tr_local.h"
#include "tr_program.h"
#include "../qcommon/q_jobs.h"
#include "../tiki/tiki_shared.h"

#if defined(__ARM_NEON) || defined(__aarch64__)
#    include <arm_neon.h>
#    define OH2_SIMD_NEON 1
#elif defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
#    include <emmintrin.h>
#    define OH2_SIMD_SSE2 1
#endif

suninfo_t       s_sun;
static vec3_t   ambientlight;
static int      light_reference_count = 0;
static int      s_exclusiveDropped;
static int      s_sphereWroteAmbient;

#define MAX_SPHERE_FLASH_TRACK 512

vec3_t spheredef[SPHERE_NUM_BASIS] = {
    { 1.0f,  0.0f,  0.0f},
    {-1.0f,  0.0f,  0.0f},
    { 0.0f,  1.0f,  0.0f},
    { 0.0f, -1.0f,  0.0f},
    { 0.0f,  0.0f,  1.0f},
    { 0.0f,  0.0f, -1.0f}
};

static vec3_t sphereleafoffsets[9] = {
    { 0.0f,  0.0f,  0.0f},
    { 0.0f,  0.0f,  1.0f},
    { 1.0f,  0.0f,  0.0f},
    { 0.0f,  1.0f,  0.0f},
    {-1.0f,  0.0f,  0.0f},
    { 0.0f, -1.0f,  0.0f},
    { 1.0f,  1.0f,  0.0f},
    {-1.0f, -1.0f,  0.0f},
    { 0.0f,  0.0f, -1.0f}
};

static void RB_Sphere_DrawDebugLine(const spherel_t *thislight, float fIntensity, const vec3_t vOrigin)
{
    int    i;
    vec3_t newColor;
    vec3_t fakeLine, fakeLine2;

    if (!r_light_lines->integer) {
        return;
    }

    RB_PushModelView();
    RB_LoadModelViewMatrix(backEnd.ori.modelMatrix);
    vkDepthRange(0.0, 0.0);
    VK_BeginWire();

    if (r_light_lines->integer == 2) {
        newColor[0] = thislight->color[0] * fIntensity;
        newColor[1] = thislight->color[1] * fIntensity;
        newColor[2] = thislight->color[2] * fIntensity;

        if (newColor[0] > 1 || newColor[1] > 1 || newColor[2] > 1) {
            NormalizeColor(newColor, newColor);
        }
    } else if (thislight->type == SPHEREL_SPOT) {
        newColor[0] = 1.0;
        newColor[1] = 0.7;
        newColor[2] = 0.7;
    } else {
        newColor[0] = 1.0;
        newColor[1] = 1.0;
        newColor[2] = 1.0;
    }

    RB_ImmColor3f(newColor[0], newColor[1], newColor[2]);

    RB_ImmBegin(VK_LINES);
    RB_ImmVertex3fv(vOrigin);
    RB_ImmVertex3fv(backEnd.currentSphere->origin);

    for (i = 0; i < 5; i += 2) {
        VectorMA(vOrigin, 16.0, spheredef[i], fakeLine);
        VectorMA(vOrigin, -16.0, spheredef[i], fakeLine2);

        RB_ImmVertex3fv(fakeLine);
        RB_ImmVertex3fv(fakeLine2);
    }

    if (thislight->type == SPHEREL_SPOT) {
        RB_ImmColor3f(0.7, 1.0, 0.7);

        MatrixTransformVectorRight(backEnd.currentEntity->e.axis, thislight->targetNormal, fakeLine);
        VectorMA(vOrigin, 32.0, fakeLine, fakeLine);

        RB_ImmVertex3fv(vOrigin);
        RB_ImmVertex3fv(fakeLine);
    }

    RB_ImmEnd();
    vkDepthRange(0.0, 1.0);
    RB_PopModelView();
}

static void R_Sphere_AccumulateBasis(const vec3_t vColor, float fScale, const vec3_t vDirModel)
{
    int    i;
    float  fWeight;
    vec3_t *pBucket = backEnd.currentSphere->pointcolor;

    for (i = 0; i < SPHERE_NUM_BASIS; i++) {
        fWeight = fScale * DotProduct(vDirModel, spheredef[i]);
        if (fWeight > 0.0f) {
            pBucket[i][0] += vColor[0] * fWeight;
            pBucket[i][1] += vColor[1] * fWeight;
            pBucket[i][2] += vColor[2] * fWeight;
        }
    }
}

/* These point traces repeat per spherical shader and per frame an entity holds
   still, and on a loaded world each is a pure function of its exact endpoints
   plus the two cvars that edit a trace, so the verdict is memoised on those. */

#define SPHERE_TRACE_MEMO 64

typedef struct {
    unsigned epoch;
    unsigned cvars;
    unsigned start[3];
    unsigned end[3];
    trace_t  trace;
    qboolean valid;
} sphereTraceMemo_t;

static sphereTraceMemo_t s_sphereTraceMemo[SPHERE_TRACE_MEMO];
static unsigned          s_sphereTraceEpoch = 1;

static unsigned R_Sphere_TraceCvarKey(void)
{
    static cvar_t *noCurves, *playerCurveClip;
    unsigned       key = 0;

    if (!noCurves) {
        noCurves        = ri.Cvar_Get("cm_noCurves", "0", 0);
        playerCurveClip = ri.Cvar_Get("cm_playerCurveClip", "1", 0);
    }
    if (noCurves && noCurves->integer) {
        key |= 1;
    }
    if (playerCurveClip && playerCurveClip->integer) {
        key |= 2;
    }
    return key;
}

static void R_Sphere_PointTrace(const vec3_t vStart, const vec3_t vEnd, trace_t *trace)
{
    unsigned           key[6], h, cvars;
    sphereTraceMemo_t *m;

    Com_Memcpy(key, vStart, sizeof(float) * 3);
    Com_Memcpy(key + 3, vEnd, sizeof(float) * 3);

    h = key[0] ^ (key[1] * 2654435761u) ^ (key[2] * 2246822519u)
      ^ (key[3] * 3266489917u) ^ (key[4] * 668265263u) ^ (key[5] * 374761393u);
    h ^= h >> 15;
    m = &s_sphereTraceMemo[h % SPHERE_TRACE_MEMO];
    cvars = R_Sphere_TraceCvarKey();

    if (m->valid && m->epoch == s_sphereTraceEpoch && m->cvars == cvars
        && !memcmp(m->start, key, sizeof(key[0]) * 3)
        && !memcmp(m->end, key + 3, sizeof(key[0]) * 3)) {
        *trace = m->trace;
        return;
    }

    ri.CM_BoxTrace(trace, vStart, vEnd, vec3_origin, vec3_origin, 0, CONTENTS_SOLID, 0);

    m->valid = qtrue;
    m->epoch = s_sphereTraceEpoch;
    m->cvars = cvars;
    Com_Memcpy(m->start, key, sizeof(key[0]) * 3);
    Com_Memcpy(m->end, key + 3, sizeof(key[0]) * 3);
    m->trace = *trace;
}

/* the sky trace's verdict, for the DOCC:slight row */
static int g_sunSkyHit;

static void R_Sphere_Light_Sun(const vec3_t vDir, const vec3_t vColor)
{
    trace_t trace;
    vec3_t  vEnd;
    vec3_t  vDirModel;
    qboolean hitSun;

    VectorMA(backEnd.currentSphere->worldOrigin, 131072.0, vDir, vEnd);
    R_Sphere_PointTrace(backEnd.currentSphere->worldOrigin, vEnd, &trace);

    hitSun = (qboolean)((trace.surfaceFlags >> 2) & 1);
    g_sunSkyHit = hitSun ? 1 : 0;

    if (r_light_sun_line->integer) {
        vec3_t transpos;
        vec3_t temppos;

        VectorSubtract(trace.endpos, backEnd.currentEntity->e.origin, temppos);
        MatrixTransformVectorRight(backEnd.currentEntity->e.axis, temppos, transpos);

        VK_State(VKS_POLYMODE_LINE | VKS_DEPTHMASK_TRUE);
        RB_PushModelView();
        RB_LoadModelViewMatrix(backEnd.ori.modelMatrix);
        vkDepthRange(0.0, 0.0);
        VK_BeginWire();
        RB_ImmBegin(VK_LINES);

        if (hitSun) {
            RB_ImmColor3f(1.0, 1.0, 0.0);
        } else {
            RB_ImmColor3f(0.0, 0.0, 0.0);
        }

        RB_ImmVertex3fv(backEnd.currentSphere->origin);
        RB_ImmColor3f(0.5, 0.5, 0.5);
        RB_ImmVertex3fv(transpos);
        RB_ImmEnd();

        vkDepthRange(0.0, 1.0);
        RB_PopModelView();
    }

    if (!hitSun) {
        return;
    }

    MatrixTransformVectorRight(backEnd.currentEntity->e.axis, vDir, vDirModel);
    VectorNormalizeFast(vDirModel);

    R_Sphere_AccumulateBasis(vColor, 255.0f, vDirModel);
}

static void R_Sphere_AddNewPointOrSpotLight(const spherel_t *thislight, float fBrightness)
{
    vec3_t vDelta;
    vec3_t vDir;
    vec3_t vDirModel;
    vec3_t vDebug;
    float  fDistSquared;
    float  fDist;
    float  fIntensity;
    float  fDot;
    float  fFalloff;
    float  fT;

    VectorSubtract(thislight->origin, backEnd.currentSphere->worldOrigin, vDelta);
    fDistSquared = VectorLengthSquared(vDelta);

    if (fDistSquared == 0.0f) {
        VectorSet(vDelta, 0.0f, 0.0f, 1.0f);
        fDistSquared = 1.0f;
    }

    if (fDistSquared > thislight->falloff_end_dist * thislight->falloff_end_dist) {
        return;
    }

    fDist = sqrt(fDistSquared);
    VectorScale(vDelta, 1.0f / fDist, vDir);

    fIntensity = fBrightness;

    if (thislight->type == SPHEREL_SPOT) {
        fDot = DotProduct(vDir, thislight->targetNormal);

        if (fDot <= thislight->dotProduct_hotspot) {
            if (fDot >= thislight->dotProduct_penumbra) {
                fIntensity = fBrightness
                           * ((1.0f - thislight->spherical_ambient)
                                  * ((fDot - thislight->dotProduct_penumbra)
                                     / (thislight->dotProduct_hotspot - thislight->dotProduct_penumbra))
                              + thislight->spherical_ambient);
            } else {
                fIntensity = fBrightness * thislight->spherical_ambient;
            }
        }

        if (fIntensity >= -0.01f && fIntensity <= 0.01f) {
            return;
        }
    }

    if (fDist >= thislight->falloff_start_dist) {
        if (fDist <= thislight->falloff_end_dist) {
            fT = (fDist - thislight->falloff_start_dist)
               / (thislight->falloff_end_dist - thislight->falloff_start_dist);

            if (thislight->curveOffset == 0.0f) {
                fFalloff = 1.0f - fT;
            } else {
                fFalloff = (thislight->curveOffset * ((1.0f - fT) * thislight->curveOffset))
                         / ((fT + thislight->curveOffset) * (fT + thislight->curveOffset));
            }

            fIntensity = fIntensity * fFalloff;
        } else {
            fIntensity = 0.0f;
        }
    }

    if (fIntensity >= -0.01f && fIntensity <= 0.01f) {
        return;
    }

    vDirModel[0] = DotProduct(vDir, backEnd.currentEntity->e.axis[0]);
    vDirModel[1] = DotProduct(vDir, backEnd.currentEntity->e.axis[1]);
    vDirModel[2] = DotProduct(vDir, backEnd.currentEntity->e.axis[2]);

    R_Sphere_AccumulateBasis(thislight->color, 255.0f * fIntensity, vDirModel);

    VectorScale(vDirModel, fDist, vDebug);
    RB_Sphere_DrawDebugLine(thislight, fIntensity, vDebug);
}

/* DOCC:slight -- names the light whose verdict or brightness moved on a still entity */
static void R_Sphere_TrackLight(const spherel_t *thislight, float fBrightness, int iVerdict, int iSrc)
{
    static struct {
        int   frame;
        int   v;
        float br;
    } s_track[MAX_MAP_SPHERE_LIGHTS_EF2];
    static int s_rows;
    int        i;

    if (!thislight) {
        return;
    }

    i = (int)(thislight - tr.sLights);
    if (i < 0 || i >= MAX_MAP_SPHERE_LIGHTS_EF2) {
        return;
    }

    if (s_track[i].frame && s_track[i].frame != RB_FrameCount()
        && (s_track[i].v != iVerdict || fabs(fBrightness - s_track[i].br) > 0.01f)
        && (s_rows < 24 || (s_rows % 600) == 0)) {
        s_rows++;

    }

    s_track[i].frame = RB_FrameCount();
    s_track[i].br    = fBrightness;
    s_track[i].v     = iVerdict;
}

static void R_Sphere_AddNewLight(const spherel_t *thislight)
{
    trace_t trace;
    float   fBrightness;
    vec3_t  vColor;
    qboolean bVisible;
    qboolean bAllowed;

    if (thislight->needs_trace) {
        if (thislight->type == SPHEREL_SUN) {
            bVisible = qtrue;
        } else {
            qboolean bWorthTracing = qtrue;

            if (thislight->type == SPHEREL_POINT) {
                vec3_t vDelta;

                VectorSubtract(thislight->origin, backEnd.currentSphere->worldOrigin, vDelta);
                bWorthTracing = (qboolean)(VectorLengthSquared(vDelta)
                                           <= thislight->falloff_end_dist * thislight->falloff_end_dist);
            }

            if (bWorthTracing) {
                R_Sphere_PointTrace(backEnd.currentSphere->worldOrigin, thislight->origin, &trace);
                bVisible = (qboolean)(trace.fraction >= 1.0f);
            } else {
                bVisible = qfalse;
            }
        }
    } else {
        bVisible = qtrue;
    }

    if (!bVisible) {
        R_Sphere_TrackLight(thislight, 0.0f, 1, 0);
        return;
    }

    if (!backEnd.currentEntity->e.tiki) {
        R_Sphere_TrackLight(thislight, 0.0f, 2, 0);
        return;
    }

    if (thislight->exclusiveLightNameCount) {
        int i;
        const unsigned int uTikiHash = backEnd.currentEntity->e.tiki->exclusive_light_name_hash;

        bAllowed = qfalse;
        for (i = 0; i < thislight->exclusiveLightNameCount; i++) {
            if (thislight->exclusiveLightNameHashList[i] == uTikiHash) {
                bAllowed = qtrue;
                break;
            }
        }

        if (!bAllowed) {
            s_exclusiveDropped++;
            R_Sphere_TrackLight(thislight, 0.0f, 3, 0);
            return;
        }
    }

    fBrightness = thislight->brightness;
    if (thislight->group_num != -1 && tr.world) {
        fBrightness = fBrightness
                    * ((float)backEnd.refdef.lightGroupIntensity[thislight->group_num & 0xFF] / 255.0f);
    }

    if (fBrightness >= -0.01f && fBrightness <= 0.01f) {
        R_Sphere_TrackLight(thislight, fBrightness, 4, 0);
        return;
    }

    switch (thislight->type) {
    case SPHEREL_POINT:
    case SPHEREL_SPOT:
        R_Sphere_AddNewPointOrSpotLight(thislight, fBrightness);
        R_Sphere_TrackLight(thislight, fBrightness, 0, 0);
        break;
    case SPHEREL_SUN:
        VectorScale(thislight->color, fBrightness, vColor);
        R_Sphere_Light_Sun(thislight->targetNormal, vColor);
        R_Sphere_TrackLight(thislight, fBrightness, 0, 1);
        break;
    case SPHEREL_AREA:
        ri.Printf(PRINT_ALL, "R_Sphere_AddNewLight : area lights not yet supported\n");
        break;
    default:
        ri.Printf(
            PRINT_ALL,
            "R_Sphere_AddNewLight : bad light->type #%d for light at (%.0f, %.0f, %.0f)\n",
            thislight->type,
            thislight->origin[0],
            thislight->origin[1],
            thislight->origin[2]
        );
        break;
    }
}

static qboolean R_Sphere_CalculateSphereOrigin(void)
{
    refEntity_t *ent;
    dtiki_t     *tiki;
    skelFrame_t *nf;
    vec3_t       vBase;
    vec3_t       vLocal;
    float        fBound;
    float        fScale;

    ent = &backEnd.currentEntity->e;

    tiki = ent->tiki;
    if (!tiki) {
        return qfalse;
    }

    nf = ent->nf;
    if (!nf) {
        return qfalse;
    }

    fBound = (tiki->skelIndex >= 0) ? nf->radius : ((tikiFrame_t *)nf)->radius;

    backEnd.currentSphere->radius = tiki->load_scale * (fBound * ent->scale) * 0.5f;

    VectorAdd(nf->bounds[0], nf->bounds[1], vLocal);
    VectorScale(vLocal, 0.5f, vLocal);
    VectorAdd(vLocal, tiki->load_origin, vLocal);
    VectorAdd(vLocal, tiki->light_offset, vLocal);

    fScale = tiki->load_scale * ent->scale;
    VectorScale(vLocal, fScale, vLocal);

    VectorCopy(vLocal, backEnd.currentSphere->origin);

    if (ent->renderfx & RF_LIGHTING_ORIGIN) {
        VectorCopy(ent->lightingOrigin, vBase);
    } else {
        VectorCopy(ent->origin, vBase);
    }

    MatrixTransformVector(vLocal, ent->axis, backEnd.currentSphere->worldOrigin);
    VectorAdd(backEnd.currentSphere->worldOrigin, vBase, backEnd.currentSphere->worldOrigin);

    return qtrue;
}

static qboolean R_Sphere_SetupGlobals(void)
{
    int      i;
    int      nLeaves;
    vec3_t   vSample;
    mnode_t *leaf;

    if ((backEnd.refdef.rdflags & RDF_NOWORLDMODEL)
        || (backEnd.currentEntity && (backEnd.currentEntity->e.renderfx & RF_FULLBRIGHT))) {
        for (i = 0; i < SPHERE_NUM_BASIS; i++) {
            VectorSet(
                backEnd.currentSphere->pointcolor[i],
                (float)tr.identityLightByte,
                (float)tr.identityLightByte,
                (float)tr.identityLightByte
            );
        }
        VectorClear(backEnd.currentSphere->ambient);
        return qfalse;
    }

    if (!R_Sphere_CalculateSphereOrigin()) {
        return qfalse;
    }

    light_reference_count++;

    memset(backEnd.currentSphere->leaves, 0, sizeof(backEnd.currentSphere->leaves));
    nLeaves = 0;

    for (i = 0; i < 9; i++) {
        int j;

        VectorMA(backEnd.currentSphere->worldOrigin, backEnd.currentSphere->radius, sphereleafoffsets[i], vSample);
        leaf = R_PointInLeaf(vSample);

        if (leaf->area == -1) {
            continue;
        }

        for (j = 0; j < 4; j++) {
            if (backEnd.currentSphere->leaves[j] == leaf) {
                break;
            }
        }

        if (j == 4 && nLeaves < 4) {
            backEnd.currentSphere->leaves[nLeaves++] = leaf;
        }
    }

    backEnd.currentSphere->numLights   = 0;
    backEnd.currentSphere->TessFunction = &RB_Light_Sphere;
    return qtrue;
}

static qboolean R_Sphere_ResetPointColors(void)
{
    int      i;
    qboolean bHaveOffset = qfalse;
    vec3_t   vOffset;

    VectorClear(vOffset);

    if (backEnd.currentEntity) {
        if (backEnd.currentEntity->e.renderfx & RF_LIGHTOFFSET) {
            bHaveOffset = qtrue;
            vOffset[0]  = (float)backEnd.currentEntity->e.shaderRGBA[0];
            vOffset[1]  = (float)backEnd.currentEntity->e.shaderRGBA[1];
            vOffset[2]  = (float)backEnd.currentEntity->e.shaderRGBA[2];
        } else if (backEnd.currentEntity->e.renderfx & RF_MINLIGHT) {
            bHaveOffset = qtrue;
            vOffset[0] = vOffset[1] = vOffset[2] = 32.0f * tr.identityLight;
        }
    }

    /* retail @0x00044FC0 writes that same zero constant here unconditionally: the
       sphere's ambient stays black and only the RF_EXTRALIGHT arm fills it */
    VectorClear( backEnd.currentSphere->ambient );

    if (tr.numSLights && !r_fullbright->integer && backEnd.currentSphere->leaves[0]) {
        for (i = 0; i < SPHERE_NUM_BASIS; i++) {
            VectorAdd(ambientlight, vOffset, backEnd.currentSphere->pointcolor[i]);
        }
        return qtrue;
    }

    for (i = 0; i < SPHERE_NUM_BASIS; i++) {
        backEnd.currentSphere->pointcolor[i][0] = (float)tr.identityLightByte + (bHaveOffset ? vOffset[0] : 0.0f);
        backEnd.currentSphere->pointcolor[i][1] = (float)tr.identityLightByte + (bHaveOffset ? vOffset[1] : 0.0f);
        backEnd.currentSphere->pointcolor[i][2] = (float)tr.identityLightByte + (bHaveOffset ? vOffset[2] : 0.0f);
    }
    return qfalse;
}

static void R_Sphere_BuildStaticLights(spherel_t **pLightList)
{
    int i, j;

    if (tr.world->vis) {
        for (j = 0; j < 4; j++) {
            mnode_t *leaf = backEnd.currentSphere->leaves[j];
            if (!leaf) {
                break;
            }

            for (i = 0; i < leaf->numlights; i++) {
                spherel_t *pLight = leaf->lights[i];
                byte       mask;

                mask = backEnd.refdef.areamask[pLight->leaf->area >> 3];
                if (mask & (1 << (pLight->leaf->area & 7))) {
                    continue;
                }
                if (pLight->reference_count == light_reference_count) {
                    continue;
                }
                if (pLight->type == SPHEREL_SUN) {
                    continue;
                }

                pLightList[backEnd.currentSphere->numLights++] = pLight;
                pLight->reference_count                        = light_reference_count;
            }
        }

        for (i = 0; i < tr.numSLights; i++) {
            if (tr.sLights[i].type == SPHEREL_SUN) {
                pLightList[backEnd.currentSphere->numLights++] = &tr.sLights[i];
            }
        }
    } else {
        for (i = 0; i < tr.numSLights; i++) {
            pLightList[backEnd.currentSphere->numLights++] = &tr.sLights[i];
        }
    }
}

void R_Sphere_BuildDLights(spherel_t **pLightList)
{
    int i;

    backEnd.numExactDLights = 0;
    backEnd.bExactDLights   = (qboolean)(backEnd.refdef.num_dlights != 0);

    if (backEnd.refdef.num_dlights) {
        backEnd.currentSphere->TessFunction = &RB_Light_Sphere_ExactDLights;

        for (i = 0; i < backEnd.refdef.num_dlights && backEnd.numExactDLights != MAX_DLIGHTS; i++) {
            dlight_t *dl = &backEnd.refdef.dlights[i];
            vec3_t    vDelta;
            vec3_t    vLocal;

            VectorSubtract(dl->origin, backEnd.currentSphere->worldOrigin, vDelta);
            if (VectorLength(vDelta) > backEnd.currentSphere->radius + dl->radius) {
                continue;
            }

            VectorSubtract(dl->origin, backEnd.currentEntity->e.origin, vLocal);
            MatrixTransformVectorRight(
                backEnd.currentEntity->e.axis, vLocal, backEnd.exactDLights[backEnd.numExactDLights].transformed
            );
            backEnd.exactDLights[backEnd.numExactDLights].index = i;
            backEnd.numExactDLights++;
        }
    } else {
        backEnd.currentSphere->TessFunction = &RB_Light_Sphere;

        // dead in retail (num_dlights is 0 here by construction) -- kept for fidelity
        for (i = 0; i < backEnd.refdef.num_dlights; i++) {
            dlight_t  *dl     = &backEnd.refdef.dlights[i];
            spherel_t *pLight = &tr.sLights[tr.numSLights + i];

            VectorCopy(dl->origin, pLight->origin);
            VectorCopy(dl->color, pLight->color);
            pLight->leaf                   = R_PointInLeaf(dl->origin);
            pLight->needs_trace            = 0;
            pLight->type                   = SPHEREL_POINT;
            pLight->falloff_end_dist       = dl->radius;
            pLight->falloff_start_dist     = 0.5f * dl->radius;
            pLight->brightness             = 1.0f;
            pLight->curveOffset            = 0.8f;
            pLight->spherical_ambient      = 0.0f;
            pLight->dotProduct_hotspot     = 0.0f;
            pLight->dotProduct_penumbra    = 0.0f;
            pLight->exclusiveLightNameCount = 0;
            VectorSet(pLight->targetNormal, 0.0f, 0.0f, 1.0f);

            pLightList[backEnd.currentSphere->numLights++] = pLight;
        }
    }
}

static void EmphasizeSphereColors(void)
{
    int i;

    if (backEnd.refdef.rdflags & RDF_FULLBRIGHT) {
        for (i = 0; i < SPHERE_NUM_BASIS; i++) {
            VectorSet(backEnd.currentSphere->pointcolor[i], 255.0f, 255.0f, 255.0f);
        }
        return;
    }

    if (r_light_emphasizePercent->integer) {
        float fScale = 0.01f * r_light_emphasizePercent->value + 1.0f;

        for (i = 0; i < SPHERE_NUM_BASIS; i++) {
            VectorScale(backEnd.currentSphere->pointcolor[i], fScale, backEnd.currentSphere->pointcolor[i]);
        }
    }

    if (r_light_emphasize->integer > 1) {
        for (i = 0; i < SPHERE_NUM_BASIS; i++) {
            backEnd.currentSphere->pointcolor[i][0] += r_light_emphasize->value;
            backEnd.currentSphere->pointcolor[i][1] += r_light_emphasize->value;
            backEnd.currentSphere->pointcolor[i][2] += r_light_emphasize->value;
        }
    }
}

static void R_Sphere_NormalizeColors(void)
{
    int   i;
    float fMult;

    if (backEnd.bExactDLights) {
        return;
    }

    fMult = tr.overbrightMult;

    for (i = 0; i < SPHERE_NUM_BASIS; i++) {
        float *c = backEnd.currentSphere->pointcolor[i];

        if (fMult != 0.0f) {
            VectorScale(c, fMult, c);
        }

        if (c[0] > 255.0f || c[1] > 255.0f || c[2] > 255.0f) {
            NormalizeColor(c, c);
            VectorScale(c, 255.0f, c);
        }
    }
}

void R_Sphere_SetupEntity()
{
    int        i;
    float      fDist;
    vec3_t     vDelta;
    vec3_t     vLightDir;
    vec3_t     vDrawn;
    spherel_t *lightlist[MAX_MAP_SPHERE_LIGHTS_EF2];

    /* retail @0x464C0 enters with the tess function the walk reset; the record
       arm and R_Sphere_SetupGlobals/R_Sphere_BuildDLights are its writers */
    if ((backEnd.currentEntity->e.renderfx & RF_FULLBRIGHT) || r_light_nolight->integer) {
        backEnd.currentSphere->TessFunction = &RB_Light_FullbrightSphere;
        return;
    }

    if (!R_Sphere_SetupGlobals()) {
        return;
    }
    s_exclusiveDropped = 0;
    if (!R_Sphere_ResetPointColors()) {
        return;
    }

    if (s_sun.exists) {
        R_Sphere_Light_Sun(s_sun.direction, s_sun.color);
    }

    R_Sphere_BuildStaticLights(lightlist);
    R_Sphere_BuildDLights(lightlist);

    backEnd.pc.c_characterlights += backEnd.currentSphere->numLights;
    for (i = 0; i < backEnd.currentSphere->numLights; i++) {
        R_Sphere_AddNewLight(lightlist[i]);
    }

    VectorClear(vLightDir);
    for (i = 0; i < SPHERE_NUM_BASIS; i++) {
        VectorMA(vLightDir, VectorLength(backEnd.currentSphere->pointcolor[i]), spheredef[i], vLightDir);
    }
    VectorNormalize(vLightDir);
    VectorCopy(vLightDir, backEnd.currentEntity->lightDir);

    EmphasizeSphereColors();
    R_Sphere_NormalizeColors();

    VectorSubtract(backEnd.currentEntity->e.origin, backEnd.refdef.vieworg, vDelta);
    fDist = VectorLength(vDelta);

    if ((backEnd.currentEntity->e.renderfx & RF_EXTRALIGHT) && !r_light_simple->integer
        && fDist <= r_light_simple_dist->value) {
        float fFudge = r_light_ambientFudge->value;

        /* retail draws this branch from the sphere itself and leaves the record alone; the row still names which one ran */
        s_sphereWroteAmbient = 0;

        VectorClear(backEnd.currentSphere->ambient);
        for (i = 0; i < SPHERE_NUM_BASIS; i++) {
            VectorAdd(backEnd.currentSphere->ambient, backEnd.currentSphere->pointcolor[i], backEnd.currentSphere->ambient);
            VectorScale(backEnd.currentSphere->pointcolor[i], 1.0f - fFudge, backEnd.currentSphere->pointcolor[i]);
        }

        VectorScale(backEnd.currentSphere->ambient, fFudge * 0.1666666716337204f, backEnd.currentSphere->ambient);
        VectorScale(
            backEnd.currentSphere->ambient, r_light_ambientEmphasize->value, backEnd.currentSphere->ambient
        );
        VectorCopy(backEnd.currentSphere->ambient, vDrawn);
    } else {
        vec3_t vAmbient;

        s_sphereWroteAmbient = 1;
        backEnd.currentSphere->TessFunction = &RB_CalcColorFromEntityLighting;

        VectorClear(vAmbient);
        for (i = 0; i < SPHERE_NUM_BASIS; i++) {
            VectorAdd(vAmbient, backEnd.currentSphere->pointcolor[i], vAmbient);
        }

        VectorScale(vAmbient, 0.28333333134651184f, vAmbient);

        vAmbient[0] = Q_min(vAmbient[0], 255.0f);
        vAmbient[1] = Q_min(vAmbient[1], 255.0f);
        vAmbient[2] = Q_min(vAmbient[2], 255.0f);

        VectorCopy(vAmbient, backEnd.currentEntity->ambientLight);

        ((byte *)&backEnd.currentEntity->ambientLightInt)[0] = (byte)vAmbient[0];
        ((byte *)&backEnd.currentEntity->ambientLightInt)[1] = (byte)vAmbient[1];
        ((byte *)&backEnd.currentEntity->ambientLightInt)[2] = (byte)vAmbient[2];
        ((byte *)&backEnd.currentEntity->ambientLightInt)[3] = 0xFF;

        backEnd.currentEntity->e.shaderRGBA[0] = (byte)vAmbient[0];
        backEnd.currentEntity->e.shaderRGBA[1] = (byte)vAmbient[1];
        backEnd.currentEntity->e.shaderRGBA[2] = (byte)vAmbient[2];
        /* retail @0x464C0 writes the fourth byte opaque: the colour is read as one int */
        backEnd.currentEntity->e.shaderRGBA[3] = 0xFF;

        VectorClear(backEnd.currentEntity->directedLight);
        VectorCopy(vAmbient, vDrawn);
    }

    /* an entity that has not moved whose resolved ambient changed names itself with the light set that produced it */
}

void RB_Static_SetupModel()
{
    /* frame-carry: walk side reads the record's refdef */
    RB_SetupStaticModelLighting(
        &backEnd.refdef, backEnd.currentStaticModel, backEnd.currentStaticModel->origin
    );
}

void RB_Light_FullbrightSphere(unsigned char *colors)
{
    int i;

    for (i = 0; i < tess.numVertexes; i++) {
        colors[i * 4]     = 0xFF;
        colors[i * 4 + 1] = 0xFF;
        colors[i * 4 + 2] = 0xFF;
        colors[i * 4 + 3] = 0xFF;
    }
}

typedef struct {
    const float   *normals;
    unsigned char *colors;
    vec3_t         ambient;
    vec3_t         bucket[6];
} rbLightSphereCtx_t;

static void RB_Light_SphereRange(void *vctx, int begin, int end)
{
    const rbLightSphereCtx_t *c      = (const rbLightSphereCtx_t *)vctx;
    const float              *normal = c->normals + begin * 4;
    unsigned char            *colors = c->colors + begin * 4;
    const float               ambR = c->ambient[0], ambG = c->ambient[1], ambB = c->ambient[2];
    const float               pxR = c->bucket[0][0], pxG = c->bucket[0][1], pxB = c->bucket[0][2];
    const float               nxR = c->bucket[1][0], nxG = c->bucket[1][1], nxB = c->bucket[1][2];
    const float               pyR = c->bucket[2][0], pyG = c->bucket[2][1], pyB = c->bucket[2][2];
    const float               nyR = c->bucket[3][0], nyG = c->bucket[3][1], nyB = c->bucket[3][2];
    const float               pzR = c->bucket[4][0], pzG = c->bucket[4][1], pzB = c->bucket[4][2];
    const float               nzR = c->bucket[5][0], nzG = c->bucket[5][1], nzB = c->bucket[5][2];
    int                       i = begin;

#ifdef OH2_SIMD_NEON
    const float32x4_t vZero = vdupq_n_f32(0.0f);
    const float32x4_t v255  = vdupq_n_f32(255.0f);
    const float32x4_t vAmbR = vdupq_n_f32(ambR), vAmbG = vdupq_n_f32(ambG), vAmbB = vdupq_n_f32(ambB);
    const float32x4_t vPxR = vdupq_n_f32(pxR), vPxG = vdupq_n_f32(pxG), vPxB = vdupq_n_f32(pxB);
    const float32x4_t vNxR = vdupq_n_f32(nxR), vNxG = vdupq_n_f32(nxG), vNxB = vdupq_n_f32(nxB);
    const float32x4_t vPyR = vdupq_n_f32(pyR), vPyG = vdupq_n_f32(pyG), vPyB = vdupq_n_f32(pyB);
    const float32x4_t vNyR = vdupq_n_f32(nyR), vNyG = vdupq_n_f32(nyG), vNyB = vdupq_n_f32(nyB);
    const float32x4_t vPzR = vdupq_n_f32(pzR), vPzG = vdupq_n_f32(pzG), vPzB = vdupq_n_f32(pzB);
    const float32x4_t vNzR = vdupq_n_f32(nzR), vNzG = vdupq_n_f32(nzG), vNzB = vdupq_n_f32(nzB);

    for (; i + 4 <= end; i += 4, normal += 16, colors += 16) {
        float32x4x4_t n4  = vld4q_f32(normal);
        float32x4_t   nx  = n4.val[0];
        float32x4_t   ny  = n4.val[1];
        float32x4_t   nz  = n4.val[2];
        uint32x4_t    mx  = vcltq_f32(nx, vZero);
        uint32x4_t    my  = vcltq_f32(ny, vZero);
        uint32x4_t    mz  = vcltq_f32(nz, vZero);
        float32x4_t   ax  = vabsq_f32(nx);
        float32x4_t   ay  = vabsq_f32(ny);
        float32x4_t   az  = vabsq_f32(nz);

        float32x4_t r = vAmbR;
        float32x4_t g = vAmbG;
        float32x4_t b = vAmbB;
#    if defined(__aarch64__)
        r = vfmaq_f32(r, ax, vbslq_f32(mx, vNxR, vPxR));
        r = vfmaq_f32(r, ay, vbslq_f32(my, vNyR, vPyR));
        r = vfmaq_f32(r, az, vbslq_f32(mz, vNzR, vPzR));

        g = vfmaq_f32(g, ax, vbslq_f32(mx, vNxG, vPxG));
        g = vfmaq_f32(g, ay, vbslq_f32(my, vNyG, vPyG));
        g = vfmaq_f32(g, az, vbslq_f32(mz, vNzG, vPzG));

        b = vfmaq_f32(b, ax, vbslq_f32(mx, vNxB, vPxB));
        b = vfmaq_f32(b, ay, vbslq_f32(my, vNyB, vPyB));
        b = vfmaq_f32(b, az, vbslq_f32(mz, vNzB, vPzB));
#    else
        r = vmlaq_f32(r, ax, vbslq_f32(mx, vNxR, vPxR));
        r = vmlaq_f32(r, ay, vbslq_f32(my, vNyR, vPyR));
        r = vmlaq_f32(r, az, vbslq_f32(mz, vNzR, vPzR));

        g = vmlaq_f32(g, ax, vbslq_f32(mx, vNxG, vPxG));
        g = vmlaq_f32(g, ay, vbslq_f32(my, vNyG, vPyG));
        g = vmlaq_f32(g, az, vbslq_f32(mz, vNzG, vPzG));

        b = vmlaq_f32(b, ax, vbslq_f32(mx, vNxB, vPxB));
        b = vmlaq_f32(b, ay, vbslq_f32(my, vNyB, vPyB));
        b = vmlaq_f32(b, az, vbslq_f32(mz, vNzB, vPzB));
#    endif
        uint32x4_t rInt = vcvtq_u32_f32(vminq_f32(vmaxq_f32(r, vZero), v255));
        uint32x4_t gInt = vcvtq_u32_f32(vminq_f32(vmaxq_f32(g, vZero), v255));
        uint32x4_t bInt = vcvtq_u32_f32(vminq_f32(vmaxq_f32(b, vZero), v255));

        uint32x4_t rgba = vorrq_u32(
            vorrq_u32(rInt, vshlq_n_u32(gInt, 8)),
            vorrq_u32(vshlq_n_u32(bInt, 16), vdupq_n_u32(0xFF000000u))
        );
        vst1q_u32((uint32_t *)colors, rgba);
    }
#elif defined(OH2_SIMD_SSE2)
    const __m128 vZero    = _mm_setzero_ps();
    const __m128 v255     = _mm_set1_ps(255.0f);
    const __m128 vSignBit = _mm_set1_ps(-0.0f);
    const __m128 vAmbR = _mm_set1_ps(ambR), vAmbG = _mm_set1_ps(ambG), vAmbB = _mm_set1_ps(ambB);
    const __m128 vPxR = _mm_set1_ps(pxR), vPxG = _mm_set1_ps(pxG), vPxB = _mm_set1_ps(pxB);
    const __m128 vNxR = _mm_set1_ps(nxR), vNxG = _mm_set1_ps(nxG), vNxB = _mm_set1_ps(nxB);
    const __m128 vPyR = _mm_set1_ps(pyR), vPyG = _mm_set1_ps(pyG), vPyB = _mm_set1_ps(pyB);
    const __m128 vNyR = _mm_set1_ps(nyR), vNyG = _mm_set1_ps(nyG), vNyB = _mm_set1_ps(nyB);
    const __m128 vPzR = _mm_set1_ps(pzR), vPzG = _mm_set1_ps(pzG), vPzB = _mm_set1_ps(pzB);
    const __m128 vNzR = _mm_set1_ps(nzR), vNzG = _mm_set1_ps(nzG), vNzB = _mm_set1_ps(nzB);
    const __m128i vAlpha = _mm_set1_epi32((int)0xFF000000u);

    for (; i + 4 <= end; i += 4, normal += 16, colors += 16) {
        __m128 n0 = _mm_loadu_ps(normal + 0);
        __m128 n1 = _mm_loadu_ps(normal + 4);
        __m128 n2 = _mm_loadu_ps(normal + 8);
        __m128 n3 = _mm_loadu_ps(normal + 12);
        _MM_TRANSPOSE4_PS(n0, n1, n2, n3);

        __m128 mx = _mm_cmplt_ps(n0, vZero);
        __m128 my = _mm_cmplt_ps(n1, vZero);
        __m128 mz = _mm_cmplt_ps(n2, vZero);
        __m128 ax = _mm_andnot_ps(vSignBit, n0);
        __m128 ay = _mm_andnot_ps(vSignBit, n1);
        __m128 az = _mm_andnot_ps(vSignBit, n2);

        __m128 bxR = _mm_or_ps(_mm_and_ps(mx, vNxR), _mm_andnot_ps(mx, vPxR));
        __m128 byR = _mm_or_ps(_mm_and_ps(my, vNyR), _mm_andnot_ps(my, vPyR));
        __m128 bzR = _mm_or_ps(_mm_and_ps(mz, vNzR), _mm_andnot_ps(mz, vPzR));
        __m128 r   = _mm_add_ps(vAmbR, _mm_add_ps(_mm_mul_ps(ax, bxR), _mm_add_ps(_mm_mul_ps(ay, byR), _mm_mul_ps(az, bzR))));

        __m128 bxG = _mm_or_ps(_mm_and_ps(mx, vNxG), _mm_andnot_ps(mx, vPxG));
        __m128 byG = _mm_or_ps(_mm_and_ps(my, vNyG), _mm_andnot_ps(my, vPyG));
        __m128 bzG = _mm_or_ps(_mm_and_ps(mz, vNzG), _mm_andnot_ps(mz, vPzG));
        __m128 g   = _mm_add_ps(vAmbG, _mm_add_ps(_mm_mul_ps(ax, bxG), _mm_add_ps(_mm_mul_ps(ay, byG), _mm_mul_ps(az, bzG))));

        __m128 bxB = _mm_or_ps(_mm_and_ps(mx, vNxB), _mm_andnot_ps(mx, vPxB));
        __m128 byB = _mm_or_ps(_mm_and_ps(my, vNyB), _mm_andnot_ps(my, vPyB));
        __m128 bzB = _mm_or_ps(_mm_and_ps(mz, vNzB), _mm_andnot_ps(mz, vPzB));
        __m128 b   = _mm_add_ps(vAmbB, _mm_add_ps(_mm_mul_ps(ax, bxB), _mm_add_ps(_mm_mul_ps(ay, byB), _mm_mul_ps(az, bzB))));

        __m128i rInt = _mm_cvttps_epi32(_mm_min_ps(_mm_max_ps(r, vZero), v255));
        __m128i gInt = _mm_cvttps_epi32(_mm_min_ps(_mm_max_ps(g, vZero), v255));
        __m128i bInt = _mm_cvttps_epi32(_mm_min_ps(_mm_max_ps(b, vZero), v255));
        __m128i rgba = _mm_or_si128(_mm_or_si128(rInt, _mm_slli_epi32(gInt, 8)), _mm_or_si128(_mm_slli_epi32(bInt, 16), vAlpha));
        _mm_storeu_si128((__m128i *)colors, rgba);
    }
#endif

    for (; i < end; i++, normal += 4, colors += 4) {
        const float *bx = c->bucket[normal[0] < 0.0f];
        const float *by = c->bucket[2 + (normal[1] < 0.0f)];
        const float *bz = c->bucket[4 + (normal[2] < 0.0f)];
        float        ax = fabsf(normal[0]);
        float        ay = fabsf(normal[1]);
        float        az = fabsf(normal[2]);
        float        r  = ambR + ax * bx[0] + ay * by[0] + az * bz[0];
        float        g  = ambG + ax * bx[1] + ay * by[1] + az * bz[1];
        float        b  = ambB + ax * bx[2] + ay * by[2] + az * bz[2];

        colors[0] = (unsigned char)(int)Q_min(Q_max(r, 0.0f), 255.0f);
        colors[1] = (unsigned char)(int)Q_min(Q_max(g, 0.0f), 255.0f);
        colors[2] = (unsigned char)(int)Q_min(Q_max(b, 0.0f), 255.0f);
        colors[3] = 0xFF;
    }
}

void RB_Light_Sphere(unsigned char *colors)
{
    rbLightSphereCtx_t ctx;

    ctx.normals = tess.normal[0];
    ctx.colors  = colors;
    VectorCopy(backEnd.currentSphere->ambient, ctx.ambient);
    memcpy(ctx.bucket, backEnd.currentSphere->pointcolor, sizeof(ctx.bucket));

    if (tess.numVertexes >= 512) {
        JobPool_ParallelRange(tess.numVertexes, 256, RB_Light_SphereRange, &ctx);
    } else {
        RB_Light_SphereRange(&ctx, 0, tess.numVertexes);
    }
}

void RB_Light_Sphere_ExactDLights(unsigned char *colors)
{
    int    i, j;
    float *normal   = tess.normal[0];
    float *xyz      = tess.xyz[0];
    vec3_t *pBucket = backEnd.currentSphere->pointcolor;
    const float ambR = backEnd.currentSphere->ambient[0];
    const float ambG = backEnd.currentSphere->ambient[1];
    const float ambB = backEnd.currentSphere->ambient[2];
    float   fOverbright = tr.overbrightMult;

    for (i = 0; i < tess.numVertexes; i++, normal += 4, xyz += 4, colors += 4) {
        const float *bx = pBucket[normal[0] < 0.0f];
        const float *by = pBucket[2 + (normal[1] < 0.0f)];
        const float *bz = pBucket[4 + (normal[2] < 0.0f)];
        float        ax = fabsf(normal[0]);
        float        ay = fabsf(normal[1]);
        float        az = fabsf(normal[2]);
        int          r, g, b;
        float        fr, fg, fb;

        fr = Q_min(ambR + ax * bx[0] + ay * by[0] + az * bz[0], 255.0f);
        fg = Q_min(ambG + ax * bx[1] + ay * by[1] + az * bz[1], 255.0f);
        fb = Q_min(ambB + ax * bx[2] + ay * by[2] + az * bz[2], 255.0f);

        r = (int)fr;
        g = (int)fg;
        b = (int)fb;

        if (fOverbright != 0.0f) {
            r = (int)((float)r * fOverbright);
            g = (int)((float)g * fOverbright);
            b = (int)((float)b * fOverbright);
        }

        for (j = 0; j < backEnd.numExactDLights; j++) {
            const dlight_t *dl = &backEnd.refdef.dlights[backEnd.exactDLights[j].index];
            vec3_t          vDelta;
            float           fDot;
            float           fScale;

            VectorSubtract(backEnd.exactDLights[j].transformed, xyz, vDelta);
            fDot = DotProduct(vDelta, normal);
            if (fDot < 0.0f) {
                continue;
            }

            fScale = 7500.0f * dl->radius;
            {
                float d2 = DotProduct(vDelta, vDelta);
                float inv;

                if (d2 <= 0.0f) {
                    continue;
                }
                inv = 1.0f / sqrtf(d2);
                fScale = fDot * (inv * (inv * (fScale * inv)));
            }

            r = (int)(fScale * dl->color[0] + (float)r);
            g = (int)(fScale * dl->color[1] + (float)g);
            b = (int)(fScale * dl->color[2] + (float)b);
        }

        if ((r | g | b) & ~0xFF) {
            int   iMax   = r > g ? r : g;
            float fScale;

            if (b > iMax) {
                iMax = b;
            }

            fScale = 255.0f / (float)iMax;
            r      = (int)((float)r * fScale);
            g      = (int)((float)g * fScale);
            b      = (int)((float)b * fScale);
        }

        colors[0] = (unsigned char)r;
        colors[1] = (unsigned char)g;
        colors[2] = (unsigned char)b;
        colors[3] = 0xFF;
    }
}

void R_Sphere_InitLights()
{
    const char *ents;
    const char *ret;
    qboolean    bFlareDirSet;

    ents         = ri.CM_EntityString();
    bFlareDirSet = qfalse;

    s_sun.szFlareName[0] = 0;
    s_sun.exists         = qfalse;

    /* a new world: every verdict names geometry that is gone */
    Com_Memset(s_sphereTraceMemo, 0, sizeof(s_sphereTraceMemo));
    s_sphereTraceEpoch++;
    if (!s_sphereTraceEpoch) {
        Com_Memset(s_sphereTraceMemo, 0, sizeof(s_sphereTraceMemo));
        s_sphereTraceEpoch = 1;
    }

    /* retail @0x000471C0 seeds ambientlight from the float at 0x22A718[0]+8, and
       R_Sphere_NormalizeColors compares overbrightMult against that same slot, so
       the slot is 0.0; the map's own "ambientlight" key still overrides it below */
    VectorClear( ambientlight );
    backEnd.sphere.TessFunction = &RB_Light_Sphere;
    backEnd.currentSphere       = &backEnd.sphere;
    backEnd.bExactDLights       = qfalse;
    backEnd.numExactDLights     = 0;

    R_InitLightGroups();

    while (ents) {
        ret = COM_Parse((char **)&ents);
        if (!ret || !*ret) {
            break;
        }
        if (*ret == '{' || *ret == '}') {
            continue;
        }

        if (!strcmp(ret, "suncolor") || !strcmp(ret, "sunlight")) {
            sscanf(COM_Parse((char **)&ents), "%f %f %f", &s_sun.color[0], &s_sun.color[1], &s_sun.color[2]);
            VectorScale(s_sun.color, tr.overbrightMult, s_sun.color);
            s_sun.exists = qtrue;
        } else if (!strcmp(ret, "sundirection")) {
            vec3_t dir;

            sscanf(COM_Parse((char **)&ents), "%f %f %f", &dir[0], &dir[1], &dir[2]);
            AngleVectors(dir, s_sun.direction, 0, 0);

            s_sun.exists = qtrue;
            if (!bFlareDirSet) {
                VectorCopy(s_sun.direction, s_sun.flaredirection);
            }
        } else if (!strcmp(ret, "sunflaredirection")) {
            vec3_t dir;

            sscanf(COM_Parse((char **)&ents), "%f %f %f", &dir[0], &dir[1], &dir[2]);
            AngleVectors(dir, s_sun.flaredirection, 0, 0);
            bFlareDirSet = qtrue;
        } else if (!strcmp(ret, "sunflarename")) {
            Q_strncpyz(s_sun.szFlareName, COM_Parse((char **)&ents), sizeof(s_sun.szFlareName));
        } else if (!strcmp(ret, "ambientlight")) {
            sscanf(COM_Parse((char **)&ents), "%f %f %f", &ambientlight[0], &ambientlight[1], &ambientlight[2]);
        } else {
            COM_Parse((char **)&ents);
        }
    }

    if (s_sun.exists && !s_sun.szFlareName[0]) {
        Q_strncpyz(s_sun.szFlareName, "sun", sizeof(s_sun.szFlareName));
    }
}

static float R_SphereLightIntensityAt(const spherel_t *pLight, const vec3_t vPos, const byte *groupIntensity);

static void R_Sphere_AccumulateAtPoint(const vec3_t vPos, vec3_t vLight, const byte *groupIntensity)
{
    int          i;
    int          numlights;
    spherel_t  **lights;
    mnode_t     *leaf;

    VectorCopy(ambientlight, vLight);

    if (!tr.world || !tr.numSLights) {
        vLight[0] = vLight[1] = vLight[2] = (float)tr.identityLightByte;
        return;
    }

    leaf = NULL;
    if (tr.world->vis) {
        leaf = R_PointInLeaf(vPos);
        if (leaf->area == -1) {
            leaf = NULL;
        }
    }

    if (leaf) {
        numlights = leaf->numlights;
        lights    = leaf->lights;
    } else {
        numlights = 0;
        lights    = NULL;
    }

    for (i = 0; i < numlights; i++) {
        spherel_t *pLight = lights[i];
        float      fIntensity;

        if (pLight->type == SPHEREL_SUN) {
            VectorMA(vLight, 255.0f * pLight->brightness, pLight->color, vLight);
            continue;
        }

        fIntensity = R_SphereLightIntensityAt(pLight, vPos, groupIntensity);
        if (fIntensity > 0.0f) {
            VectorMA(vLight, 255.0f * fIntensity, pLight->color, vLight);
        }
    }
}

void R_GetLightingAtPoint(const vec3_t vPos, vec3_t vLight, const byte *groupIntensity)
{
    R_Sphere_AccumulateAtPoint(vPos, vLight, groupIntensity);
}

typedef struct gatheredLight_s {
    spherel_t *pLight;
    float      fIntensity;
} gatheredLight_t;

#define MAX_GATHERED_LIGHTS 8

static float R_SphereLightIntensityAt(const spherel_t *pLight, const vec3_t vPos, const byte *groupIntensity)
{
    vec3_t vDelta;
    float  fDist, fT, fIntensity, fFalloff;

    if (pLight->type == SPHEREL_AREA || pLight->type == SPHEREL_SUN) {
        return 0.0f;
    }

    VectorSubtract(pLight->origin, vPos, vDelta);
    fDist = VectorLength(vDelta);
    if (fDist > pLight->falloff_end_dist) {
        return 0.0f;
    }

    fIntensity = pLight->brightness;
    if (tr.world && pLight->group_num != -1) {
        fIntensity *= (float)groupIntensity[pLight->group_num & 0xFF] / 255.0f;
    }

    if (pLight->type == SPHEREL_SPOT && fDist > 0.0f) {
        float fDot = DotProduct(vDelta, pLight->targetNormal) / fDist;

        if (fDot <= pLight->dotProduct_hotspot) {
            if (fDot >= pLight->dotProduct_penumbra) {
                fIntensity *= (1.0f - pLight->spherical_ambient)
                                  * ((fDot - pLight->dotProduct_penumbra)
                                     / (pLight->dotProduct_hotspot - pLight->dotProduct_penumbra))
                              + pLight->spherical_ambient;
            } else {
                fIntensity *= pLight->spherical_ambient;
            }
        }
    }

    if (fDist >= pLight->falloff_start_dist) {
        fT = (fDist - pLight->falloff_start_dist) / (pLight->falloff_end_dist - pLight->falloff_start_dist);

        if (pLight->curveOffset == 0.0f) {
            fFalloff = 1.0f - fT;
        } else {
            fFalloff = (pLight->curveOffset * ((1.0f - fT) * pLight->curveOffset))
                     / ((fT + pLight->curveOffset) * (fT + pLight->curveOffset));
        }
        fIntensity *= fFalloff;
    }

    if (fIntensity <= 0.01f) {
        return 0.0f;
    }

    return fIntensity;
}

static void R_InsertLightIntoList(spherel_t *pLight, float fIntensity, gatheredLight_t *pList, int *pCount)
{
    int i, j;

    for (i = 0; i < *pCount; i++) {
        if (fIntensity > pList[i].fIntensity) {
            break;
        }
    }

    if (i >= MAX_GATHERED_LIGHTS) {
        return;
    }

    for (j = Q_min(*pCount, MAX_GATHERED_LIGHTS - 1); j > i; j--) {
        pList[j] = pList[j - 1];
    }

    pList[i].pLight     = pLight;
    pList[i].fIntensity = fIntensity;

    if (*pCount < MAX_GATHERED_LIGHTS) {
        (*pCount)++;
    }
}

int R_GatherLightSources(const vec3_t vPos, vec3_t *pvLightPos, vec3_t *pvLightIntensity, int iMaxLights)
{
    int             i;
    int             iLightCount;
    int             iFound;
    gatheredLight_t lights[MAX_GATHERED_LIGHTS];
    mnode_t        *leaf;

    if (iMaxLights <= 0 || r_fullbright->integer || !tr.world) {
        return 0;
    }

    memset(lights, 0, sizeof(lights));
    iFound = 0;

    leaf = NULL;
    if (tr.world->vis) {
        leaf = R_PointInLeaf(vPos);
        if (leaf->area == -1 || !leaf->numlights) {
            leaf = NULL;
        }
    }

    if (leaf) {
        const spherel_t *seenLights[256];
        int              numSeen = 0;

        for (i = 0; i < leaf->numlights; i++) {
            spherel_t *pCurrLight = leaf->lights[i];
            float      fIntensity;
            int        s;
            qboolean   dup = qfalse;

            if (!pCurrLight || !pCurrLight->leaf) {
                continue;
            }
            if (pCurrLight->leaf->area >= 0 &&
                (tr.refdef.areamask[pCurrLight->leaf->area >> 3] & (1 << (pCurrLight->leaf->area & 7)))) {
                continue;
            }
            for (s = 0; s < numSeen; s++) {
                if (seenLights[s] == pCurrLight) {
                    dup = qtrue;
                    break;
                }
            }
            if (dup) {
                continue;
            }
            if (numSeen < (int)ARRAY_LEN(seenLights)) {
                seenLights[numSeen++] = pCurrLight;
            }

            fIntensity = R_SphereLightIntensityAt(pCurrLight, vPos, tr.refdef.lightGroupIntensity);
            if (fIntensity > 0.0f) {
                R_InsertLightIntoList(pCurrLight, fIntensity, lights, &iFound);
            }
        }
    } else {
        for (i = 0; i < tr.numSLights; i++) {
            float fIntensity = R_SphereLightIntensityAt(&tr.sLights[i], vPos, tr.refdef.lightGroupIntensity);

            if (fIntensity > 0.0f) {
                R_InsertLightIntoList(&tr.sLights[i], fIntensity, lights, &iFound);
            }
        }
    }

    iLightCount = 0;

    if (s_sun.exists) {
        trace_t trace;
        vec3_t  vEnd;

        VectorMA(vPos, 131072.0, s_sun.direction, vEnd);
        ri.CM_BoxTrace(&trace, vPos, vEnd, vec3_origin, vec3_origin, 0, CONTENTS_SOLID, 0);

        if (trace.surfaceFlags & SURF_SKY) {
            VectorMA(vPos, 131072.0, s_sun.direction, pvLightPos[0]);
            pvLightIntensity[0][0] = s_sun.color[0] * (1.0 / 510.0);
            pvLightIntensity[0][1] = s_sun.color[1] * (1.0 / 510.0);
            pvLightIntensity[0][2] = s_sun.color[2] * (1.0 / 510.0);
            iLightCount            = 1;
        }
    }

    for (i = 0; iLightCount < iMaxLights && i < iFound; i++, iLightCount++) {
        vec3_t vColor;

        VectorCopy(lights[i].pLight->origin, pvLightPos[iLightCount]);
        VectorScale(lights[i].pLight->color, lights[i].fIntensity, vColor);

        if (vColor[0] > 1.0 || vColor[1] > 1.0 || vColor[2] > 1.0) {
            NormalizeColor(vColor, vColor);
        }

        VectorCopy(vColor, pvLightIntensity[iLightCount]);
    }

    return iLightCount;
}
