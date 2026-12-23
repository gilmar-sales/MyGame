#version 450
layout(location=0) in vec2 inUV;
layout(location=0) out vec4 outColor;
layout(set=0,binding=0) uniform sampler2D scene;
layout(set=0,binding=1) uniform sampler2D depthMap;
layout(push_constant) uniform TailHeat {
    vec4 camera; // focal length in viewport heights, near, far, reverse Z
    vec4 clock;  // seconds, count
    vec4 zones[6]; // camera-relative right, up, distance, horizontal radius
} heat;

void main() {
    vec2 resolution = textureSize(scene, 0);
    vec2 aspect = vec2(resolution.x / resolution.y, 1.);
    vec2 screen = (inUV - .5) * aspect;
    vec2 shift = vec2(0.);
    float z = texture(depthMap, inUV).r;
    if (heat.camera.w > .5) z = 1. - z;
    float distanceToScene = heat.camera.y * heat.camera.z / mix(heat.camera.z, heat.camera.y, z);
    for(int i=0; i<int(heat.clock.y); ++i) {
        vec4 zone = heat.zones[i];
        if(distanceToScene < zone.z - .12) continue;
        float scale = heat.camera.x / zone.z;
        vec2 p = (screen - vec2(zone.x,-zone.y)*scale) / (zone.w*scale);
        // Fade out toward the tail attachment. Positive screen Y points down.
        float freeTip = 1. - smoothstep(.55, 1.32, p.y);
        p.y *= .52;
        float r2 = dot(p,p);
        if(r2 >= 1.) continue;
        // Two rising waves, softened to zero at the boundary of the hot air.
        float t = heat.clock.x * 6.2831853;
        float wave = sin(7.*p.y + 2.*t + sin(4.*p.x + t));
        float ripple = sin(12.*p.y + 3.*t - 3.*p.x);
        shift += vec2(wave + .45*ripple, .32*ripple) * freeTip * (1.-r2)*(1.-r2)
                 * min(3., zone.w*scale*resolution.y*.14);
    }
    outColor = texture(scene, inUV + shift / resolution);
}
