#version 310 es
layout(location = 0) in vec4 position;
layout(location = 1) in vec4 vcolour;
layout(location = 0) mediump out vec4 fcolour;
void main()
{
	fcolour = vcolour;
	gl_Position = position;
}
