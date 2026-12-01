#version 310 es
layout(location = 0) in vec4 position;
layout(location = 1) in vec4 uv;
layout(location = 0) mediump out vec4 fuv;
void main()
{
	fuv = uv;
	gl_Position = position;
}
