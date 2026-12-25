#version 330 core

// Draws one triangle that covers the window, so there is no mesh to set up

out vec2 screen; // From -aspect to aspect and -1 to 1, with y down like in the texture

uniform float aspect;

void main()
{
    vec2 corner = vec2(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0);
    screen = vec2(corner.x * aspect, -corner.y);
    gl_Position = vec4(corner, 0.0, 1.0);
}
