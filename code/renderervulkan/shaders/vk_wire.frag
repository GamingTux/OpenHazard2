#version 450
precision highp float;	
//@@VK_CLIP@@
layout(constant_id = 1) const int k_ClipPlane = -1;
layout(location = 2) in float v_ClipDist;

layout(location = 1) in mediump vec4 v_Color;
layout(location = 0) out mediump vec4 fragColor;
void main()
{
	if (k_ClipPlane != 0) {
		if ((k_ClipPlane > 0 || u_ClipPlaneEnable != 0) && v_ClipDist < 0.0) discard;
	}
	fragColor = v_Color;
}
