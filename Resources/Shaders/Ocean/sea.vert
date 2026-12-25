#version 450
#extension GL_GOOGLE_include_directive : require
#include "freya_pass.inc"
#include "ocean.inc"

layout(location = 0) out vec3 outWorld;
layout(location = 1) out vec3 outCurrClip;
layout(location = 2) out vec3 outPrevClip;

void main()
{
    vec2 xz  = freyaGridXZ(gl_VertexIndex);
    outWorld = vec3(xz.x, waveHeight(xz, freya.time), xz.y);
    vec3 previous = vec3(xz.x, waveHeight(xz, freya.prevTime), xz.y);

    outCurrClip = freyaCurrClip(outWorld);
    outPrevClip = freyaPrevClip(previous);
    gl_Position = freya.viewProj * vec4(outWorld, 1.0);
}
