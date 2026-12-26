// CPU mirror of waveSurface() in Resources/Shaders/Ocean/ocean.inc (height only), so gameplay
// floats on the same waves that are drawn. Keep the two in sync.
#pragma once

#include "OceanStyle.hpp"

#include <cmath>

namespace ocean
{
    /// World-space height of the sea at (x, z). `time` is the shader clock
    /// (fra::Renderer::GetPassTime).
    [[nodiscard]] inline float SurfaceHeight(const OceanParams &p, float x, float z, float time)
    {
        float frequency = 6.2831853f / p.wavelength;
        float amplitude = p.amplitude;
        float height    = 0.0f;

        for(int i = 0; i < static_cast<int>(p.waveCount); ++i)
        {
            // Golden-angle offset from the wind direction (spreadAngle in the shader).
            const float turn  = std::fmod(static_cast<float>(i) * 2.39996f + 3.1415927f, 6.2831853f);
            const float angle = p.direction + (turn - 3.1415927f) * p.spread;
            const float dx    = std::cos(angle);
            const float dz    = std::sin(angle);
            const float phase = (dx * x + dz * z) * frequency +
                                time * p.speed * std::sqrt(9.81f * frequency);
            const float wave  = std::exp(p.sharpness * (std::sin(phase) - 1.0f));
            const float dWave = wave * std::cos(phase) * frequency * p.sharpness;

            height += amplitude * (wave - p.waveMean);
            x -= dx * amplitude * dWave * p.drag;
            z -= dz * amplitude * dWave * p.drag;

            amplitude *= p.falloff;
            frequency *= p.lengthRatio;
        }
        return p.seaLevel + height;
    }
} // namespace ocean
