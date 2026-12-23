#pragma once

#include <algorithm>
#include <cstdint>

/// Battle experience. Total experience on the Medium Fast curve (level^3); defeating a Pokémon
/// grants baseExp * level / 5 (richer than the classic /7: fights here last longer).
namespace Experience
{
    inline constexpr std::int64_t kMaxLevel = 100;

    /// Total experience needed to reach @p level. Level 1 starts at 0.
    [[nodiscard]] constexpr std::int64_t ForLevel(std::int64_t level)
    {
        level = std::clamp<std::int64_t>(level, 1, kMaxLevel);
        return level <= 1 ? 0 : level * level * level;
    }

    /// Experience awarded for defeating a Pokémon of @p defeatedLevel. Never less than 1.
    [[nodiscard]] constexpr std::int64_t Yield(int baseExp, std::int64_t defeatedLevel)
    {
        const std::int64_t level = std::clamp<std::int64_t>(defeatedLevel, 1, kMaxLevel);
        return std::max<std::int64_t>(1, std::max(baseExp, 1) * level / 5);
    }

    /// Raises @p experience to at least the floor of @p level (authored or older data that
    /// only stored a level). Returns the normalized value.
    [[nodiscard]] constexpr std::int64_t Normalize(std::int64_t level, std::int64_t experience)
    {
        return std::max(experience, ForLevel(level));
    }

    /// 0..1 progress from the current level's floor to the next one (1 at the level cap).
    [[nodiscard]] constexpr float Progress(std::int64_t level, std::int64_t experience)
    {
        if(level >= kMaxLevel) return 1.f;
        const std::int64_t floor = ForLevel(level);
        const std::int64_t next  = ForLevel(level + 1);
        return std::clamp(static_cast<float>(experience - floor) / static_cast<float>(next - floor),
                          0.f, 1.f);
    }

    struct Gain
    {
        std::int64_t level      = 1;
        std::int64_t experience = 0;
        int          levelsUp   = 0;
    };

    /// Adds @p amount and levels up as many times as the curve allows (capped at kMaxLevel).
    [[nodiscard]] constexpr Gain Add(std::int64_t level, std::int64_t experience,
                                     std::int64_t amount)
    {
        Gain out;
        out.level      = std::clamp<std::int64_t>(level, 1, kMaxLevel);
        out.experience = std::min(Normalize(out.level, experience) + std::max<std::int64_t>(amount, 0),
                                  ForLevel(kMaxLevel));
        while(out.level < kMaxLevel && out.experience >= ForLevel(out.level + 1))
        {
            ++out.level;
            ++out.levelsUp;
        }
        return out;
    }
} // namespace Experience
