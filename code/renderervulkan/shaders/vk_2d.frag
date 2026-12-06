#version 450


layout(constant_id = 0) const int k_AlphaTest = -1;

layout(location = 1) in mediump vec4 v_Color;
layout(location = 2) in vec2 v_TexCoord0;

layout(set = 0, binding = 1) uniform mediump sampler2D u_Tex0;



layout(location = 0) out mediump vec4 fragColor;

void main()
{
	mediump vec4 t0 = texture(u_Tex0, v_TexCoord0);
	mediump vec4 c = (u_TexEnv0 == 3) ? t0 : t0 * v_Color;
	int atest = (k_AlphaTest >= 0) ? k_AlphaTest : u_AlphaTest;
	if (atest == 1)      { if (!(c.a > 0.0)) discard; }
	else if (atest == 2) { if (!(c.a < 0.5)) discard; }
	else if (atest == 4) { if (!(c.a >= 0.5)) discard; }
	fragColor = c;
}
