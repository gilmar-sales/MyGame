#include <gtest/gtest.h>
#include "data/StatFormulas.hpp"

namespace
{
    /// Average hits to knock out an equal-level neutral target (IV 15, base 55 in every stat).
    float HitsToKo(int level, float power, float stab, float typeMult)
    {
        const int hp    = CalcHp(55, 15, level);
        const int other = CalcOther(55, 15, level);
        return static_cast<float>(hp) /
               static_cast<float>(CalcDamage(level, power, other, other, stab, typeMult, 0.925f));
    }
} // namespace

TEST(BalanceSpec, BasicAttacksNeedSeveralHitsAtAnyLevel)
{
    for(const int level : {5, 10, 25, 50, 100})
    {
        EXPECT_GE(HitsToKo(level, 40.f, 1.f, 1.f), 8.f) << level;
        EXPECT_LE(HitsToKo(level, 40.f, 1.f, 1.f), 14.f) << level;
    }
}

TEST(BalanceSpec, NothingOneShotsEvenWithAdvantageAndCritical)
{
    for(const int level : {5, 10, 25, 50, 100})
    {
        // Heaviest charged move (85 * 1.5), STAB, 2x type, critical.
        EXPECT_GT(HitsToKo(level, 127.5f, Balance::kStab * Balance::kCritMultiplier, 2.f), 1.f)
            << level;
        // A common strong move with type advantage still takes several hits.
        EXPECT_GE(HitsToKo(level, 65.f, Balance::kStab, 2.f), 3.f) << level;
    }
}

TEST(BalanceSpec, VolleysSplitDamageBetweenProjectiles)
{
    const int full = CalcDamage(50, 50.f, 80, 80, 1.f, 1.f, 1.f);
    const int leaf = CalcDamage(50, 50.f, 80, 80, 1.f, 1.f, 1.f, Balance::kVolleyScale / 9.f);
    EXPECT_NEAR(9 * leaf, full * Balance::kVolleyScale, 5.f);
}

TEST(BalanceSpec, CooldownScaleIsBounded)
{
    EXPECT_FLOAT_EQ(CooldownScale(50), 1.f);
    EXPECT_FLOAT_EQ(CooldownScale(200), 0.85f);
    EXPECT_FLOAT_EQ(CooldownScale(1), 1.15f);
}
