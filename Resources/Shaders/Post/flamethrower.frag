#version 450
#extension GL_GOOGLE_include_directive : require
#include "freya_pass.inc"
#include "fire_color.inc"

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outColor;

// Mirror of MoveFxRenderSystem::FireJets.
struct Jet {
    vec4 originAge;
    vec4 axisReach;
    vec4 shape; // radius, sustain, contact, unused
};
FREYA_PARAMS { Jet jets[8]; uint count; } fx;

// Adapted from XorDev's "3D Fire". Advect the twisted field away from the nozzle.
float turbulence(vec3 p, float age) {
    float angle = 1.8*p.y - 5.0*age;
    vec2 cs = vec2(cos(angle), sin(angle));
    p.xz = mat2(cs.x, cs.y, -cs.y, cs.x) * p.xz;
    p.y -= 8.0*age;
    vec3 q = p;
    for (float f = 2.0; f < 15.0; f /= 0.6)
        q += cos((q.yzx - vec3(age, 0.6*age, f))*f)/f;
    return dot(q-p, vec3(0.72, 0.28, 0.54));
}

vec4 marchJet(Jet jet, vec3 eye, vec3 ray, float limit) {
    vec3 axis = jet.axisReach.xyz;
    float reach = jet.axisReach.w;
    float radius = jet.shape.x;
    vec3 side = normalize(cross(axis, abs(axis.y) < 0.99 ? vec3(0,1,0) : vec3(1,0,0)));
    mat3 local = transpose(mat3(side, axis, cross(side, axis)));
    vec3 ro = local * (eye - jet.originAge.xyz);
    vec3 rd = local * ray;

    // Intersect the oriented bounds first, including for views down the jet.
    vec3 inv = 1.0 / mix(rd, vec3(1e-7), lessThan(abs(rd), vec3(1e-7)));
    vec3 a = (vec3(-radius, 0, -radius) - ro)*inv;
    vec3 b = (vec3(radius, reach, radius) - ro)*inv;
    vec3 lo = min(a,b), hi = max(a,b);
    float start = max(0.0, max(lo.x, max(lo.y, lo.z)));
    float end = min(limit, min(hi.x, min(hi.y, hi.z)));
    if (end <= start) return vec4(0);

    float stepSize = (end-start)/28.0;
    vec4 sum = vec4(0);
    for (int i = 0; i < 28; ++i) {
        vec3 p = ro + rd*(start + (float(i)+0.5)*stepSize);
        float u = p.y/reach;
        vec2 r = p.xz/radius;
        r.y -= 0.12*u*u;
        float contact = jet.shape.z*smoothstep(0.79, 1.0, u);
        float cap = mix(1.0-smoothstep(0.76, 1.0, u), 1.0+0.15*contact, jet.shape.z);
        float width = (0.065 + 0.62*u)*cap;
        float radial = length(r);
        if (radial > width*1.55 + 0.03) continue;
        float n = turbulence(vec3(r.x*2.5, u*4.8, r.y*2.5), jet.originAge.w);
        float fuel = 1.0 - radial/max(width, 0.001) + 0.45*n;
        float density = smoothstep(-0.12, 0.35, fuel)
                      * (1.0-smoothstep(0.78, 0.88, radial));
        float heat = smoothstep(0.0, 0.94, fuel + 0.24 - 0.74*u + 0.28*contact);
        float opacity = 1.0 - exp(-density*stepSize*4.5/(radius*(0.22+u)));
        sum += (1.0-sum.a)*opacity*vec4(fireColor(heat), 1.0);
        if (sum.a > 0.99) break;
    }
    return sum*jet.shape.y;
}

void main() {
    float nearZ = freya.reverseZ != 0u ? 1.0 : 0.0;
    vec3 eye = freyaWorldFromDepth(uv, nearZ);
    vec3 ray = normalize(eye-freya.cameraPos);
    float depth = texelFetch(freyaSceneDepth, ivec2(gl_FragCoord.xy), 0).r;
    float limit = freyaIsSky(depth) ? 1e6 : length(freyaWorldFromDepth(uv, depth)-eye);
    vec4 fire = vec4(0);
    for (uint i = 0; i < fx.count; ++i) {
        vec4 jet = marchJet(fx.jets[i], eye, ray, limit);
        fire += (1.0-fire.a)*jet;
    }
    if (fire.a < 0.001) discard;
    vec3 scene = texelFetch(freyaSceneColor, ivec2(gl_FragCoord.xy), 0).rgb;
    outColor = vec4(fire.rgb + (1.0-fire.a)*scene, 1.0);
}
