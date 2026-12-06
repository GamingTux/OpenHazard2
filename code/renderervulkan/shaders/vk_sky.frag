#version 450


//@@VK_CLIP@@
layout(constant_id = 1) const int k_ClipPlane = -1;
layout(constant_id = 10) const int k_DirectFx = 0;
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
	if (k_DirectFx == 1) {
		mediump vec3 cl = clamp(c.rgb, 0.0, 1.0);
		c.rgb = mix(c.rgb, cl * cl * (3.0 - 2.0 * cl), 0.14);
		float ign = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
		c.rgb += (ign - 0.5) * (1.0 / 255.0);
	}
	fragColor = c;
}
