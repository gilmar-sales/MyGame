// Shared by the sea, the underwater pass and the buoyancy query, so the three
// agree on where the water is.

#define MAX_HULLS 4

// Mirror of OceanParams in OceanStyle.hpp (scalar layout).
struct Ocean {
    float seaLevel;
    float amplitude;
    float wavelength; // of the longest wave
    float speed;
    float direction; // radians
    float spread;    // 0 = all waves along the wind, 1 = every direction
    float sharpness;
    float waveMean; // of one wave of height 1
    float drag;
    float falloff;     // height of each wave relative to the previous
    float lengthRatio; // how much shorter each wave is than the previous
    uint  waveCount;
    float chopStrength;
    float chopSize; // metres
    float chopFalloff;
    float chopSpeed;
    uint  chopOctaves;
    vec3  sunDirection; // towards the sun
    vec3  glintColor;
    vec3  waterColor;
    vec3  crestColor;
    float reflectivity;
    float roughness;
    vec3  zenithColor;
    vec3  horizonColor;
    float hazeStart;
    float hazeEnd;
    float hazeCurve;
    float roundness; // curved horizon at the screen sides, 0 = flat
    vec3  underwaterColor;
    vec3  absorption; // per metre, underwater
    vec3  shallowColor;
    float shallowDepth;
    float opacity;
    vec3  foamColor;
    float foamWidth;
    float foamStrength;
    uint  hullCount;
    float hullHalfWidth;
    float hullHalfLength;
    float hullFloor;
    float hullRim;
    mat4  worldToHull[MAX_HULLS];
};

FREYA_PARAMS { Ocean ocean; } p;

// Height (x) and slope along X and Z (yz) of a sum of peaked waves.
// Offset of octave i from the wind direction.
float spreadAngle(int i)
{
    float turn = mod(float(i) * 2.39996 + 3.1415927, 6.2831853); // golden angle
    return (turn - 3.1415927) * p.ocean.spread;
}

vec3 waveSurface(vec2 xz, float time)
{
    float frequency = 6.2831853 / p.ocean.wavelength;
    float amplitude = p.ocean.amplitude;
    float height    = 0.0;
    vec2  slope     = vec2(0.0);
    vec2  position  = xz;

    for (int i = 0; i < int(p.ocean.waveCount); ++i)
    {
        float angle     = p.ocean.direction + spreadAngle(i);
        vec2  direction = vec2(cos(angle), sin(angle));
        float phase     = dot(direction, position) * frequency +
                          time * p.ocean.speed * sqrt(9.81 * frequency);
        // exp(sin - 1) gives sharp crests and flat troughs.
        float wave  = exp(p.ocean.sharpness * (sin(phase) - 1.0));
        float dWave = wave * cos(phase) * frequency * p.ocean.sharpness;

        height += amplitude * (wave - p.ocean.waveMean);
        slope  += amplitude * dWave * direction;
        // Each wave drags the next ones, which breaks up the repetition.
        position -= direction * amplitude * dWave * p.ocean.drag;

        amplitude *= p.ocean.falloff;
        frequency *= p.ocean.lengthRatio;
    }
    return vec3(p.ocean.seaLevel + height, slope);
}

float waveHeight(vec2 xz, float time)
{
    return waveSurface(xz, time).x;
}

vec3 skyColor(vec3 direction)
{
    // Same gradient as Freya's procedural sky.
    float up = max(direction.y, 0.0);
    return mix(p.ocean.horizonColor, p.ocean.zenithColor, pow(up, 0.6));
}

vec2 noiseHash(vec2 cell)
{
    uvec2 q = uvec2(ivec2(cell)) * uvec2(1597334673u, 3812015801u);
    uint  h = (q.x ^ q.y) * 1597334673u;
    return vec2(uvec2(h, h * 48271u) >> 8u) / float(0xffffffu) * 2.0 - 1.0;
}

// Gradient noise in about [-1, 1]: value (x) and derivative (yz).
vec3 noise(vec2 x)
{
    vec2 i  = floor(x);
    vec2 f  = fract(x);
    vec2 u  = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    vec2 du = 30.0 * f * f * (f * (f - 2.0) + 1.0);

    vec2  ga = noiseHash(i);
    vec2  gb = noiseHash(i + vec2(1.0, 0.0));
    vec2  gc = noiseHash(i + vec2(0.0, 1.0));
    vec2  gd = noiseHash(i + vec2(1.0, 1.0));
    float a  = dot(ga, f);
    float b  = dot(gb, f - vec2(1.0, 0.0));
    float c  = dot(gc, f - vec2(0.0, 1.0));
    float d  = dot(gd, f - vec2(1.0, 1.0));

    float k = a - b - c + d;
    vec2  derivative =
        ga + u.x * (gb - ga) + u.y * (gc - ga) +
        u.x * u.y * (ga - gb - gc + gd) +
        du * (vec2(u.y, u.x) * k + vec2(b, c) - a);
    return vec3(a + u.x * (b - a) + u.y * (c - a) + u.x * u.y * k, derivative);
}

// Slope (xy) of the chop that is too small for the geometry: ridged noise
// octaves, sharp at the crests. Octaves smaller than a pixel fade out and are
// reported as slope variance (z), which widens the sun glints instead of
// aliasing.
vec3 chopSlope(vec2 xz, float time, float footprint)
{
    const mat2 turn      = mat2(0.80, 0.60, -0.60, 0.80);
    float      wind      = p.ocean.direction - 0.6;
    mat2       rotation  = mat2(cos(wind), -sin(wind), sin(wind), cos(wind));
    float      frequency = 1.0 / p.ocean.chopSize; // noise cells per metre
    float      steepness = p.ocean.chopStrength;
    vec2       slope     = vec2(0.0);
    float      variance  = 0.0;

    for (int i = 0; i < int(p.ocean.chopOctaves); ++i)
    {
        float angle   = p.ocean.direction + 0.3 + spreadAngle(i);
        float visible = 1.0 - smoothstep(0.15, 0.6, footprint * frequency);
        if (visible > 0.0)
        {
            vec2 drift = vec2(cos(angle), sin(angle)) * time *
                         p.ocean.chopSpeed * sqrt(9.81 / (6.28 * frequency));
            // Waves are longer across the wind than along it.
            mat2 stretch = mat2(0.7, 0.0, 0.0, 1.15) * rotation;
            vec3  n      = noise(stretch * (xz + drift) * frequency);
            float soft   = sqrt(n.x * n.x + 0.005);
            float ridge  = 1.0 - soft;
            vec2  dn     = transpose(stretch) * n.yz;
            slope += visible * steepness * 2.0 * ridge * (-n.x / soft) * dn;
        }
        variance += (1.0 - visible * visible) * steepness * steepness * 0.5;

        rotation = turn * rotation;
        frequency *= 1.93;
        steepness *= p.ocean.chopFalloff;
    }
    return vec3(slope, variance);
}

// Is the world position inside the dry part of a boat? Same outline as the
// hull mesh: a box with a pointed bow (+Z).
bool insideHull(vec3 world)
{
    for (uint i = 0u; i < p.ocean.hullCount; ++i)
    {
        vec3  q      = (p.ocean.worldToHull[i] * vec4(world, 1.0)).xyz;
        float length = p.ocean.hullHalfLength;
        float taper  = clamp((length - q.z) / (length * 0.6), 0.0, 1.0);
        if (abs(q.z) < length && abs(q.x) < p.ocean.hullHalfWidth * taper &&
            q.y > p.ocean.hullFloor && q.y < p.ocean.hullRim)
            return true;
    }
    return false;
}
