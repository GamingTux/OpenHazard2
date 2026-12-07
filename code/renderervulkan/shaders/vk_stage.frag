#version 450
#define VK_FRAGMENT 1


//@@VK_COMMON@@

//@@VK_CLIP@@
layout(constant_id = 0) const int k_AlphaTest = -1;
layout(constant_id = 1) const int k_ClipPlane = -1;
layout(constant_id = 2) const int k_FogMode   = -1;
layout(constant_id = 3) const int k_FlatMode  = -1;
layout(constant_id = 10) const int k_DirectFx = 0;

layout(location = 4) in float v_ClipDist;

layout(location = 1) in mediump vec4 v_Color;
layout(location = 2) in vec2 v_TexCoord0;
layout(location = 3) in float v_FogDepth;
#ifdef VKP_LIGHTMAP
layout(location = 5) in vec2 v_TexCoord1;
#endif
layout(location = 6) in mediump float v_FxSpec;

layout(location = 0) out mediump vec4 fragColor;

void main()
{
	if (k_ClipPlane != 0) {
		if ((k_ClipPlane > 0 || u_ClipPlaneEnable != 0) && v_ClipDist < 0.0) discard;
	}
	mediump vec4 t0 = texture(u_Tex0, v_TexCoord0);
	mediump vec4 c = t0 * v_Color;

	/* Screen-space micro-relief (k_DirectFx == 1, 0 extra TMU fetches) evaluated in
	   uniform control flow before any alpha-test discard. For k_DirectFx == 3 (_nh maps
	   only bind to opaque surfaces with k_AlphaTest == 0), u_NormalMap is fetched lazily
	   after u_Tex1 to minimize live register pressure on VideoCore VII QPUs. */
	mediump float fxTexRG = 0.0;
	mediump float fxGx = 0.0;
	mediump float fxGy = 0.0;
	if (k_DirectFx == 1) {
		fxTexRG = t0.r + t0.g;
		fxGx = dFdx(fxTexRG);
		fxGy = dFdy(fxTexRG);
	} else if (k_DirectFx == 3) {
		fxTexRG = t0.r + t0.g;
	}

#ifdef VKP_LIGHTMAP
	mediump vec4 t1 = texture(u_Tex1, v_TexCoord1);
	#if defined(VKP_TEXENV_ADD)
		c = t0 * v_Color + t1;
	#elif defined(VKP_TEXENV_INTERPOLATE)
		c.rgb = t1.rgb * v_Color.a + t0.rgb * (1.0 - v_Color.a);
		c.a   = t0.a * t1.a;
	#elif defined(VKP_TEXENV_COMBINE4)
		c.rgb = (1.0 - t0.rgb) * (1.0 - t1.rgb) + t1.rgb * (1.0 - t1.rgb) + t0.rgb * t1.rgb;
	#else
		c = t0 * t1 * v_Color;
	#endif
#endif

	int atest = (k_AlphaTest >= 0) ? k_AlphaTest : u_AlphaTest;
	if (atest == 5) {
		/* Hardware MSAA Alpha-to-Coverage: sharpen alpha edge in uniform control flow, no discard! */
		c.a = clamp((c.a - 0.5) / max(fwidth(c.a), 1e-4) + 0.5, 0.0, 1.0);
	} else if (atest == 1) {
		if (!(c.a > 0.0)) discard;
	} else if (atest == 2) {
		if (!(c.a < 0.5)) discard;
	} else if (atest == 4) {
		if (!(c.a >= 0.5)) discard;
	}

	// flat-world diagnostic: 1 forces red, 2 shows the batch's vertex colour; the
	// alpha the test above ran on is untouched, so the alpha axis stays readable
	int flatMode = (k_FlatMode >= 0) ? k_FlatMode : u_FlatMode;
	if (flatMode == 1) {
		c.rgb = vec3(1.0, 0.0, 0.0);
	} else if (flatMode == 2) {
		c.rgb = v_Color.rgb;
	} else if (k_DirectFx == 1) {
		/* Zero-FBO Direct-FX: ultra-lean micro-relief + crevice AO + light-gated
		   Blinn-Phong specular & Fresnel rim (single-pass TBDR, 4-thread QPU). */
		mediump float relief = clamp(1.0 + fxGx * 0.35 - fxGy * 0.65 - (abs(fxGx) + abs(fxGy)) * 0.20, 0.78, 1.22);
#ifdef VKP_LIGHTMAP
		mediump vec3 lightCol = t1.rgb * v_Color.rgb;
#else
		mediump vec3 lightCol = v_Color.rgb;
#endif
		mediump float specTerm = v_FxSpec * (0.25 + 0.375 * fxTexRG);
		c.rgb = c.rgb * relief + lightCol * specTerm;
	} else if (k_DirectFx == 3) {
		/* Zero-FBO Direct-FX + real _nh tangent-space normal & crevice micro-AO
		   (1x-aniso TMU fetch, deferred past u_Tex1 for minimal QPU register pressure). */
		mediump vec3 fxNH = texture(u_NormalMap, v_TexCoord0).rgb;
		mediump vec2 nxy = fxNH.rg * 2.0 - 1.0;
		mediump float nLight = nxy.x * 0.42 - nxy.y * 0.58;
		mediump float relief = clamp((1.0 + nLight) * (0.62 + 0.42 * fxNH.b), 0.60, 1.28);
#ifdef VKP_LIGHTMAP
		mediump vec3 lightCol = t1.rgb * v_Color.rgb;
#else
		mediump vec3 lightCol = v_Color.rgb;
#endif
		mediump float specTerm = v_FxSpec * (0.25 + 0.375 * fxTexRG) * clamp((0.65 + nLight * 1.30) * fxNH.b, 0.20, 1.75);
		c.rgb = c.rgb * relief + lightCol * specTerm;
	} else if (k_DirectFx == 2) {
		/* Additive glow / volumetric beams: gentle luminous boost without S-curve clipping. */
		c.rgb *= 1.15;
	}

	int fogMode = (k_FogMode >= 0) ? k_FogMode : u_FogMode;
	if (fogMode == 2) {
		c.rgb = VK_FixedFog(c.rgb, v_FogDepth);
	}

	if ((k_DirectFx == 1 || k_DirectFx == 3) && flatMode == 0) {
		/* Hue-preserving scalar filmic S-curve (exact smoothstep(v)/v ratio, 0 divisions). */
		mediump float cl = clamp(max(c.r, max(c.g, c.b)), 0.0, 1.0);
		mediump float sc = 1.0 + 0.28 * (cl * (3.0 - (cl + cl)) - 1.0);
		c.rgb *= sc;
	}

	fragColor = c;
}
