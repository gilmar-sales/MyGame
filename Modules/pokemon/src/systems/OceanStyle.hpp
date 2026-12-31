// Adapted from Freya Examples/OceanShowcase. Keep the scalar layout in sync with ocean.inc.
#pragma once
#include <Freya/Math/Math.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
namespace ocean
{
    // Scene component. RGB values are linear, including HDR sky reflections.
    struct OceanStyle
    {
        bool enabled = true;
        bool renderInEditor = true; // false: only during Play
        float waveHeight = .22f;
        float swellLength = 30.f;
        float speed = 1.f;
        float direction = 34.f;
        float spread = 1.f;
        float sharpness = 1.f;
        float drag = .35f;
        float falloff = .78f;
        float lengthRatio = 1.23f;
        int waveCount = 6;
        float chopStrength = .12f;
        float chopSize = 3.4f;
        float chopFalloff = .88f;
        float chopSpeed = 1.f;
        int chopOctaves = 6;

        fra::Vec3 water{.012f, .14f, .32f};
        fra::Vec3 crest{.055f, .43f, .52f};
        float crestGlow = .6f;
        fra::Vec3 shallowColor{.035f, .43f, .46f};
        float shallowDepth = 9.f;
        float opacity = .55f;
        fra::Vec3 foamColor{.78f, .94f, .98f};
        float foamWidth = .38f;
        float foamStrength = 1.f;

        float reflectivity = .55f;
        float roughness = .0018f;
        float sunAzimuth = -121.f;
        float sunElevation = 22.6f;
        float glint = 2.2f;
        fra::Vec3 glintColor{1.f, .95f, .9f};
        fra::Vec3 zenith{.22f, .5f, 1.6f};
        fra::Vec3 horizon{.58f, 1.05f, 2.1f};
        float hazeStart = 1400.f;
        float hazeEnd = 2900.f;
        float hazeCurve = .8f;
        float roundness = 0.f;
        fra::Vec3 underwater{.008f, .075f, .115f};
        fra::Vec3 absorption{.2f, .05f, .035f};
    };

    inline constexpr std::uint32_t kMaxHulls = 4;

    /// Mirror of struct Ocean in Resources/Shaders/Ocean/ocean.inc.
    struct OceanParams
    {
        float         seaLevel;
        float         amplitude;
        float         wavelength;
        float         speed;
        float         direction;
        float         spread;
        float         sharpness;
        float         waveMean;
        float         drag;
        float         falloff;
        float         lengthRatio;
        std::uint32_t waveCount;
        float         chopStrength;
        float         chopSize;
        float         chopFalloff;
        float         chopSpeed;
        std::uint32_t chopOctaves;
        fra::Vec3     sunDirection;
        fra::Vec3     glintColor; // times the glint strength
        fra::Vec3     waterColor;
        fra::Vec3     crestColor; // times the crest glow
        float         reflectivity;
        float         roughness;
        fra::Vec3     zenithColor;
        fra::Vec3     horizonColor;
        float         hazeStart;
        float         hazeEnd;
        float         hazeCurve;
        float         roundness;
        fra::Vec3     underwaterColor;
        fra::Vec3     absorption;
        fra::Vec3     shallowColor;
        float         shallowDepth;
        float         opacity;
        fra::Vec3     foamColor;
        float         foamWidth;
        float         foamStrength;
        std::uint32_t hullCount;
        float         hullHalfWidth;
        float         hullHalfLength;
        float         hullFloor;
        float         hullRim;
        fra::Mat4     worldToHull[kMaxHulls];
    };

    /// Mean of exp(k (sin x - 1)), which centres the waves on the sea level.
    inline float WaveMean(const float sharpness)
    {
        constexpr int kSamples = 64;
        float         sum      = 0.0f;
        for (int i = 0; i < kSamples; ++i)
            sum += std::exp(
                sharpness * (std::sin(6.2831853f * i / kSamples) - 1.0f));
        return sum / kSamples;
    }

    inline fra::Vec3 SunDirection(const OceanStyle& s)
    {
        const float azimuth   = fra::Radians(s.sunAzimuth);
        const float elevation = fra::Radians(s.sunElevation);
        return fra::Vec3(std::cos(elevation) * std::cos(azimuth),
                         std::sin(elevation),
                         std::cos(elevation) * std::sin(azimuth));
    }

    /// Fills everything but the hulls, which come from the simulation.
    inline void ApplyStyle(const OceanStyle& s, OceanParams& p)
    {

        p.amplitude       = s.waveHeight;
        p.wavelength      = std::max(.5f, s.swellLength);
        p.speed           = s.speed;
        p.direction       = fra::Radians(s.direction);
        p.spread          = s.spread;
        p.sharpness       = s.sharpness;
        p.waveMean        = WaveMean(s.sharpness);
        p.drag            = s.drag;
        p.falloff         = s.falloff;
        p.lengthRatio     = s.lengthRatio;
        p.waveCount       = std::clamp(s.waveCount, 1, 12);
        p.chopStrength    = s.chopStrength;
        p.chopSize        = std::max(.01f, s.chopSize);
        p.chopFalloff     = s.chopFalloff;
        p.chopSpeed       = s.chopSpeed;
        p.chopOctaves     = std::clamp(s.chopOctaves, 1, 12);
        p.sunDirection    = SunDirection(s);
        p.glintColor      = s.glintColor * s.glint;
        p.waterColor      = s.water;
        p.crestColor      = s.crest * s.crestGlow;
        p.reflectivity    = s.reflectivity;
        p.roughness       = std::max(.0001f, s.roughness);
        p.zenithColor     = s.zenith;
        p.horizonColor    = s.horizon;
        p.hazeStart       = s.hazeStart;
        p.hazeEnd         = s.hazeEnd;
        p.hazeCurve       = std::max(.01f, s.hazeCurve);
        p.roundness       = s.roundness;
        p.underwaterColor = s.underwater;
        p.absorption      = s.absorption;
        p.shallowColor    = s.shallowColor;
        p.shallowDepth    = std::max(.51f, s.shallowDepth);
        p.opacity         = std::max(0.f, s.opacity);
        p.foamColor       = s.foamColor;
        p.foamWidth       = std::max(.04f, s.foamWidth);
        p.foamStrength    = std::max(0.f, s.foamStrength);
    }
} // namespace ocean
