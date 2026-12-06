#version 450


//@@VK_CLIP@@
layout(constant_id = 0) const int k_AlphaTest = -1;
layout(constant_id = 1) const int k_ClipPlane = -1;
layout(location = 3) in float v_ClipDist;

layout(location = 1) in mediump vec4 v_Color;
layout(location = 2) in vec2 v_TexCoord0;
layout(set = 0, binding = 1) uniform mediump sampler2D u_Tex0;

layout(location = 0) out mediump vec4 fragColor;
void main()
{
	if (k_ClipPlane != 0) {
		if ((k_ClipPlane > 0 || u_ClipPlaneEnable != 0) && v_ClipDist < 0.0) discard;
	}
	mediump vec4 c = texture(u_Tex0, v_TexCoord0) * v_Color;
	int atest = (k_AlphaTest >= 0) ? k_AlphaTest : u_AlphaTest;
	if (atest == 1)      { if (!(c.a > 0.0)) discard; }
	else if (atest == 2) { if (!(c.a < 0.5)) discard; }
	else if (atest == 4) { if (!(c.a >= 0.5)) discard; }
	fragColor = c;
}
