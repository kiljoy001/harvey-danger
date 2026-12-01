#version 310 es
precision mediump float;
layout(binding = 0) uniform sampler2D tex;
layout(location = 0) in vec4 fuv;
layout(location = 0) out vec4 colour;
void main()
{
	colour = textureLod(tex, fuv.xy, 0.0);
}
