#include <gtest/gtest.h>
#include "ui/HudTheme.hpp"

TEST(HudThemeSpec, HealthThresholds)
{
    EXPECT_EQ(HudTheme::HealthColor(0.f), HudTheme::kGrey);
    EXPECT_EQ(HudTheme::HealthColor(.2f), HudTheme::kRed);
    EXPECT_EQ(HudTheme::HealthColor(.5f), HudTheme::kYellow);
    EXPECT_EQ(HudTheme::HealthColor(.51f), HudTheme::kGreen);
    EXPECT_EQ(HudTheme::Fraction(10.f, 0.f), 0.f);
}

TEST(HudThemeSpec, MeterKeepsFillInsideFrame)
{
    fra::UiDraw draw;
    std::vector<fra::UiQuad> quads;
    for(float fill : {-1.f, 0.f, .5f, 1.f, 2.f})
    {
        draw.Clear();
        HudTheme::Meter(draw, {10, 20, 106, 16}, fill, HudTheme::kBlue);
        draw.Snapshot(quads);
        ASSERT_EQ(quads.size(), fill > 0.f ? 2u : 1u);
        if(fill > 0.f)
        {
            EXPECT_EQ(quads.back().rect, glm::vec4(13, 23, std::min(fill, 1.f) * 100, 10));
        }
    }
}
