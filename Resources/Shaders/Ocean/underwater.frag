#version 450
#extension GL_GOOGLE_include_directive : require
#include "freya_pass.inc"
#include "ocean.inc"

layout(location = 0) in vec2 inUv;
layout(location = 0) out vec4 outColor;

void main()
{
    // Decided per pixel, on the near plane: a half submerged camera gets a
    // waterline.
    float nearDepth = freya.reverseZ != 0u ? 1.0 : 0.0;
    vec3  near      = freyaWorldFromDepth(inUv, nearDepth);
    if (near.y > waveHeight(near.xz, freya.time) || insideHull(near))
        discard;

    ivec2 pixel = ivec2(gl_FragCoord.xy);
    float depth = texelFetch(freyaSceneDepth, pixel, 0).r;
    bool  sky   = freyaIsSky(depth);
    float range = sky ? 200.0
                      : length(freyaWorldFromDepth(inUv, depth) -
                               freya.cameraPos);

    vec3 transmitted = exp(-p.ocean.absorption * range);
    vec3 color = mix(p.ocean.underwaterColor,
                     texelFetch(freyaSceneColor, pixel, 0).rgb, transmitted);

    outColor = vec4(color, 1.0);
    // Open water with nothing behind must not count as sky, or the composite
    // paints the sky over it: give it a depth just before the far plane.
    gl_FragDepth = sky ? (freya.reverseZ != 0u ? 2e-6 : 0.999998) : depth;
}
