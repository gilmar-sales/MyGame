// Linear HDR colors shared by the tail and the jet, before bloom.
vec3 fireColor(float heat) {
    vec3 color = mix(vec3(1.65, 0.055, 0.004), vec3(2.6, 0.65, 0.015), heat);
    return mix(color, vec3(3.1, 2.4, 0.48), heat*heat*heat);
}
