#version 450

/*
 * The tessellation stream's fragment shader: the stage bundle modulated by the
 * vertex colour, with the alpha-test the stage's state bits asked for -- Vulkan
 * has no fixed-function test to inherit.  The selector is the reference
 * renderer's own: 0 off, 1 GT0, 2 LT128, 4 GE128.
 */

layout( constant_id = 0 ) const int k_AlphaTest = -1;

layout( location = 0 ) in vec2 vTexCoord;
layout( location = 1 ) in mediump vec4 vColor;

layout( binding = 0 ) uniform mediump sampler2D uTexture;

layout( location = 0 ) out mediump vec4 outColor;

/* The same block the vertex stage declares: one push-constant range covers both
   stages, which is what the pipeline layout declares. */
layout( push_constant ) uniform Push
{
	layout( offset = 0 ) mat4 ortho;
	layout( offset = 64 ) vec4 alphaTest;	/* x = the selector (0 = off) */
} pc;

void main()
{
	mediump vec4 texel = texture( uTexture, vTexCoord );
	mediump vec4 colour = texel * vColor;

	int atest = ( k_AlphaTest >= 0 ) ? k_AlphaTest : int( pc.alphaTest.x );
	if ( atest == 1 ) {
		if ( !( colour.a > 0.0 ) ) {
			discard;
		}
	} else if ( atest == 2 ) {
		if ( !( colour.a < 0.5 ) ) {
			discard;
		}
	} else if ( atest == 4 ) {
		if ( !( colour.a >= 0.5 ) ) {
			discard;
		}
	}

	outColor = colour;
}
