#pragma once

#include <algorithm>
#include <cmath>

struct StatBlock
{
    int hp      = 0;
    int attack  = 0;
    int defense = 0;
    int spAttack = 0;
    int spDefense = 0;
    int speed   = 0;
};

/// Mainline-inspired formulas (no Nature / EVs), tuned for real-time fights: every stat has a
/// larger floor than the main series so low levels are neither one-shot nor lopsided.
[[nodiscard]] inline int CalcHp(int base, int iv, int level)
{
    level = std::clamp(level, 1, 100);
    iv    = std::clamp(iv, 0, 31);
    base  = std::max(base, 1);
    return ((2 * base + iv) * level) / 100 + 2 * level + 45;
}

[[nodiscard]] inline int CalcOther(int base, int iv, int level)
{
    level = std::clamp(level, 1, 100);
    iv    = std::clamp(iv, 0, 31);
    base  = std::max(base, 1);
    return ((2 * base + iv) * level) / 100 + 15;
}

[[nodiscard]] inline float CalcMaxStamina(float baseStamina, int level)
{
    level = std::clamp(level, 1, 100);
    return baseStamina + static_cast<float>(level) * 1.5f;
}

/// Combat tuning knobs (see BalanceSpec for the fight lengths they are meant to produce).
namespace Balance
{
    /// Type advantages are compressed (2x -> ~1.57x, 4x -> ~2.46x): they decide close fights
    /// without ending them in two hits.
    inline constexpr float kTypeExponent   = 0.65f;
    inline constexpr float kStab           = 1.5f;
    inline constexpr float kCritChance     = 1.0f / 12.0f;
    inline constexpr float kCritMultiplier = 1.5f;
    /// Comeback boost (Overgrow / Blaze / Torrent): elemental STAB moves at low HP.
    inline constexpr float kPinchHpRatio    = 1.0f / 3.0f;
    inline constexpr float kPinchMultiplier = 1.35f;
    /// Damage of a full volley relative to the move power, split across its projectiles.
    inline constexpr float kVolleyScale = 1.2f;
} // namespace Balance

/// Faster species recover their moves sooner (+-15%), from the species' base speed.
[[nodiscard]] inline float CooldownScale(int baseSpeed)
{
    return std::clamp(1.0f - static_cast<float>(baseSpeed - 50) * 0.005f, 0.85f, 1.15f);
}

/// @p hitFraction is the share of the move carried by this hit (volleys split it).
[[nodiscard]] inline int CalcDamage(int level, float power, int offense, int defense, float stab,
                                    float typeMult, float random, float hitFraction = 1.0f)
{
    if(power <= 0.0f || typeMult <= 0.0f)
    {
        return 0;
    }
    level   = std::clamp(level, 1, 100);
    offense = std::max(offense, 1);
    defense = std::max(defense, 1);
    const float levelFactor = 0.4f * static_cast<float>(level) + 2.0f;
    const float raw =
        (levelFactor * power * static_cast<float>(offense) / static_cast<float>(defense) / 50.0f +
         2.0f) *
        stab * std::pow(typeMult, Balance::kTypeExponent) * random * hitFraction;
    return std::max(1, static_cast<int>(std::lround(raw)));
}
