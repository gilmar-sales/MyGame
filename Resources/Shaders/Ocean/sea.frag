#version 450
#extension GL_GOOGLE_include_directive : require
#include "freya_pass.inc"
#include "ocean.inc"

layout(location = 0) in vec3 inWorld;
layout(location = 1) in vec3 inCurrClip;
layout(location = 2) in vec3 inPrevClip;

layout(location = 0) out vec4 outColor; // linear HDR
layout(location = 1) out vec2 outVelocity;

void main()
{
    if (insideHull(inWorld))
        discard;

    vec3  toCamera = freya.cameraPos - inWorld;
    float distance_ = length(toCamera);
    vec3  view     = toCamera / distance_;

    // The geometry gives the swell, noise gives the chop on top of it.
    float footprint = length(fwidth(inWorld.xz));
    vec3  geometry  = waveSurface(inWorld.xz, freya.time);
    vec3  chop      = chopSlope(inWorld.xz, freya.time, footprint);
    vec2  slope     = geometry.yz / (1.0 + distance_ * 0.004) + chop.xy;
    vec3  normal    = normalize(vec3(-slope.x, 1.0, -slope.y));

    // Decided by the camera, not per triangle: the coarse far cells face away
    // at grazing angles.
    bool below = freya.cameraPos.y <
                 waveHeight(freya.cameraPos.xz, freya.time);

    vec3 color;
    if (below)
    {
        // Snell's window: the sky above, total reflection outside it.
        vec3 refracted = refract(-view, -normal, 1.333);
        // The mirrored depths vary with the slope, so the waves stay
        // readable outside the window.
        vec3 deep = p.ocean.underwaterColor *
                    max(1.0 + 2.5 * dot(normal.xz, vec2(0.8, 0.6)), 0.3);
        if (dot(refracted, refracted) < 0.5)
            color = deep;
        else
        {
            float facing = max(dot(view, -normal), 0.0);
            color = mix(deep, skyColor(refracted),
                        smoothstep(0.55, 0.85, facing));
        }
    }
    else
    {
        // Facets turned away from the camera are hidden by others.
        float cosView = max(dot(normal, view), 0.05);
        float fresnel = 0.02 + 0.98 * pow(1.0 - cosView, 5.0);
        fresnel *= p.ocean.reflectivity;

        vec3 reflected = reflect(-view, normal);
        reflected.y    = abs(reflected.y);

        float crest = clamp((inWorld.y - p.ocean.seaLevel) /
                                    max(p.ocean.amplitude, 1e-3) * 0.5 +
                                0.4,
                            0.0, 1.0);
        // From far away the swell's colour would show as a repeating pattern.
        crest = mix(crest, 0.4, smoothstep(30.0, 150.0, distance_));
        vec3 body = p.ocean.waterColor + p.ocean.crestColor * crest * crest;

        // Depth along the view ray keeps beaches and submerged pier bases visible.
        ivec2 texel = ivec2(gl_FragCoord.xy);
        float depth = texelFetch(freyaSceneDepth, texel, 0).r;
        if (!freyaIsSky(depth))
        {
            vec3 floorPos = freyaWorldFromDepth(gl_FragCoord.xy / freya.renderSize, depth);
            float column = max(0.0, inWorld.y - floorPos.y);
            vec3 sand = texelFetch(freyaSceneColor, texel, 0).rgb;
            vec3 lagoon = mix(p.ocean.shallowColor, body, smoothstep(0.5, p.ocean.shallowDepth, column));
            body = mix(sand, lagoon, 1.0 - exp(-p.ocean.opacity * length(inWorld - floorPos)));
            float wash = 1.0 - smoothstep(0.03, p.ocean.foamWidth + 0.14 * crest, column);
            body = mix(body, p.ocean.foamColor, min(1.0, p.ocean.foamStrength * wash * (0.32 + 0.36 * crest)));
        }
        color = mix(body, skyColor(reflected), fresnel);

        // Sun glints: a Beckmann lobe, wider where the chop is unresolved.
        float roughness = p.ocean.roughness + chop.z;
        vec3  halfway   = normalize(view + p.ocean.sunDirection);
        float cosHalf   = max(dot(normal, halfway), 0.01);
        float tan2      = (1.0 - cosHalf * cosHalf) / (cosHalf * cosHalf);
        float glint     = exp(-tan2 / roughness) * 0.012 / roughness;
        color += glint * p.ocean.glintColor;

        // Haze: melt into the horizon.
        float haze =
            smoothstep(p.ocean.hazeStart,
                       max(p.ocean.hazeEnd, p.ocean.hazeStart + 1.0), distance_);
        color = mix(color, p.ocean.horizonColor, pow(haze, p.ocean.hazeCurve));

        // Round horizon, a lens look: towards the sides of the screen, paint
        // the farthest water as sky. Only the colour changes, so depth, hulls
        // and whatever stands in the water stay where they are.
        vec4 pixel   = freya.viewProj * vec4(inWorld, 1.0);
        vec2 away    = inWorld.xz - freya.cameraPos.xz;
        vec4 horizon = freya.viewProj * vec4(away.x, 0.0, away.y, 0.0);
        if (p.ocean.roundness > 0.0 && horizon.w > 0.0)
        {
            float side = pixel.x / pixel.w;
            float cut  = p.ocean.roundness * min(side * side, 2.0);
            // How far below the flat horizon; +Y is down in Vulkan.
            float gap = pixel.y / pixel.w - horizon.y / horizon.w;
            color     = mix(p.ocean.horizonColor, color,
                            smoothstep(cut, cut * 1.6 + 0.01, gap));
        }
    }

    outColor    = vec4(color, 1.0);
    outVelocity = freyaVelocity(inCurrClip, inPrevClip);
}
