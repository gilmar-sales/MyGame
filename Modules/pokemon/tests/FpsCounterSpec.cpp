#include <gtest/gtest.h>
#include "ui/FpsCounter.hpp"

TEST(FpsCounterSpec, AveragesOverTheWindow)
{
    FpsCounter fps;
    EXPECT_EQ(fps.Value(), 0.f);
    fps.Tick(0.f);
    EXPECT_EQ(fps.Value(), 0.f);
    fps.Tick(1.f / 64.f);
    EXPECT_FLOAT_EQ(fps.Value(), 64.f);
    for(int i = 0; i < 31; ++i) fps.Tick(1.f / 64.f);
    for(int i = 0; i < 15; ++i) fps.Tick(1.f / 32.f);
    EXPECT_FLOAT_EQ(fps.Value(), 64.f);
    fps.Tick(1.f / 32.f);
    EXPECT_FLOAT_EQ(fps.Value(), 32.f);
}
