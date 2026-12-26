#include "systems/OceanWaves.hpp"

#include <gtest/gtest.h>

namespace
{
    ocean::OceanParams Params()
    {
        ocean::OceanParams p {};
        ocean::ApplyStyle(ocean::OceanStyle {}, p);
        p.seaLevel = 2.0f;
        return p;
    }
}

TEST(OceanWavesSpec, StaysAroundTheSeaLevel)
{
    const auto p = Params();
    float sum = 0.0f, lowest = 1e9f, highest = -1e9f;
    constexpr int n = 4000;
    for(int i = 0; i < n; ++i)
    {
        const float h = ocean::SurfaceHeight(p, i * 0.73f, i * -0.41f, i * 0.05f);
        sum += h;
        lowest  = std::min(lowest, h);
        highest = std::max(highest, h);
    }
    EXPECT_NEAR(sum / n, p.seaLevel, 0.05f);
    EXPECT_LT(highest - p.seaLevel, 1.0f);
    EXPECT_LT(p.seaLevel - lowest, 1.0f);
    EXPECT_GT(highest - lowest, 0.1f); // there are waves
}

TEST(OceanWavesSpec, FlatSeaAndMovingWaves)
{
    auto p = Params();
    EXPECT_NE(ocean::SurfaceHeight(p, 3.0f, 4.0f, 0.0f), ocean::SurfaceHeight(p, 3.0f, 4.0f, 1.0f));
    p.amplitude = 0.0f;
    EXPECT_FLOAT_EQ(ocean::SurfaceHeight(p, 3.0f, 4.0f, 1.0f), p.seaLevel);
}
