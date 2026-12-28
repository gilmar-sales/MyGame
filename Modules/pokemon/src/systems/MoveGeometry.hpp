#pragma once

#include <Freya/Math/Math.hpp>

#include <array>
#include <cmath>
#include <cstdint>

namespace MoveGeometry
{
    // Tile order matches Shaders/Post/move_atlas.comp.
    enum class Tile { Bolt, Water, Acid, Fire, Eye, Note, Spore, Crack };

    constexpr std::uint32_t kWidth = 512;
    constexpr std::uint32_t kHeight = 256;

    inline fra::Vec4 TileRect(Tile tile)
    {
        const int i = static_cast<int>(tile);
        const float u = (i % 4) * 0.25f;
        const float v = (i / 4) * 0.5f;
        return {u, v, u + 0.25f, v + 0.5f};
    }

    struct Face
    {
        fra::Vec3 a, b, tip, normal;
    };

    // Rotate the eight vertices once per stone, including both caps.
    inline std::array<Face, 12> Rock(float angle)
    {
        const auto rotation = fra::AngleAxis(angle, fra::Normalize(fra::Vec3 {1, 2, 0.4f}));
        std::array<fra::Vec3, 6> rim {};
        for(int i = 0; i < 6; ++i)
        {
            const float a = 6.2831853f * i / 6.f;
            rim[i] = rotation * fra::Vec3 {std::cos(a), i % 2 ? 0.14f : -0.09f, 0.83f * std::sin(a)};
        }

        std::array<Face, 12> faces {};
        std::size_t count = 0;
        for(float sign : {-1.f, 1.f})
        {
            const auto tip = rotation * fra::Vec3 {0.18f, sign * 0.86f, -0.13f};
            for(int i = 0; i < 6; ++i)
            {
                const auto a = rim[i];
                const auto b = rim[(i + 1) % 6];
                const auto normal = fra::Normalize(fra::Cross(b - tip, a - tip)) * sign;
                faces[count++] = {a, b, tip, normal};
            }
        }
        return faces;
    }
} // namespace MoveGeometry
