#include <gtest/gtest.h>
#include "data/Experience.hpp"

TEST(ExperienceSpec, CurveIsMediumFast)
{
    EXPECT_EQ(Experience::ForLevel(1), 0);
    EXPECT_EQ(Experience::ForLevel(10), 1000);
    EXPECT_EQ(Experience::ForLevel(100), 1000000);
    EXPECT_EQ(Experience::ForLevel(150), 1000000);
}

TEST(ExperienceSpec, YieldScalesWithDefeatedLevel)
{
    EXPECT_EQ(Experience::Yield(64, 10), 128);
    EXPECT_EQ(Experience::Yield(0, 1), 1);
}

TEST(ExperienceSpec, AddLevelsUpAcrossSeveralLevels)
{
    // Unseeded experience starts at the level's floor.
    auto gain = Experience::Add(10, 0, 330);
    EXPECT_EQ(gain.level, 10);
    EXPECT_EQ(gain.experience, 1330);

    gain = Experience::Add(gain.level, gain.experience, 1);
    EXPECT_EQ(gain.level, 11);
    EXPECT_EQ(gain.levelsUp, 1);

    gain = Experience::Add(5, Experience::ForLevel(5), Experience::ForLevel(8) - 125);
    EXPECT_EQ(gain.level, 8);
    EXPECT_EQ(gain.levelsUp, 3);
}

TEST(ExperienceSpec, CapsAtMaxLevel)
{
    const auto gain = Experience::Add(99, Experience::ForLevel(99), 10000000);
    EXPECT_EQ(gain.level, 100);
    EXPECT_EQ(gain.experience, Experience::ForLevel(100));
    EXPECT_FLOAT_EQ(Experience::Progress(100, gain.experience), 1.f);
}

TEST(ExperienceSpec, ProgressWithinLevel)
{
    EXPECT_FLOAT_EQ(Experience::Progress(10, 1000), 0.f);
    EXPECT_NEAR(Experience::Progress(10, 1000 + 331 / 2), .5f, .01f);
}
