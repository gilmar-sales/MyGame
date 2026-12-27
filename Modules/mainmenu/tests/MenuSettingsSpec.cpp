#include "MenuSettings.hpp"

#include <gtest/gtest.h>

TEST(MenuSettingsSpec, SerializedSettingsAreReadBack)
{
    MenuSettings saved;
    saved.fullscreen   = true;
    saved.width        = 1920;
    saved.height       = 1080;
    saved.vsync        = false;
    saved.shadows      = MenuSettings::Off;
    saved.fxaa         = true;
    saved.drawDistance = 450.f;
    saved.masterVolume = 0.35f;
    saved.sensitivity  = 1.75f;
    saved.invertY      = true;

    MenuSettings loaded;
    loaded.Parse(saved.Serialize());

    EXPECT_EQ(loaded, saved);
}

TEST(MenuSettingsSpec, BadInputIsIgnoredOrClamped)
{
    MenuSettings settings;
    settings.Parse("garbage\nunknown=3\nssao=abc\nshadows=99\nmasterVolume=-2\nwidth=nan\n");

    MenuSettings expected;
    expected.shadows      = MenuSettings::Ultra;
    expected.masterVolume = 0.f;
    EXPECT_EQ(settings, expected);
}

TEST(MenuSettingsSpec, PresetsAreRecognisedUntilCustomised)
{
    MenuSettings settings;
    for(int level = MenuSettings::Low; level <= MenuSettings::Ultra; ++level)
    {
        settings.ApplyPreset(level);
        EXPECT_EQ(settings.Preset(), level);
    }
    settings.bloom = MenuSettings::Off;
    EXPECT_EQ(settings.Preset(), 0);
}

TEST(MenuSettingsSpec, PicksTheClosestListedResolution)
{
    MenuSettings settings;
    settings.width  = 1900;
    settings.height = 1060;
    EXPECT_EQ(MenuSettings::kResolutions[settings.ResolutionIndex()].width, 1920);
}

TEST(MenuSettingsSpec, HazeHidesTheFarPlaneAtEveryDrawDistance)
{
    for(const float distance : {MenuSettings::kMinDrawDistance, MenuSettings::kMaxDrawDistance})
    {
        MenuSettings settings;
        settings.drawDistance = distance;
        const auto haze       = settings.DistanceHaze();
        EXPECT_LT(haze.fogStart, haze.skyFadeStart);
        EXPECT_LT(haze.skyFadeStart, haze.skyFadeEnd);
        EXPECT_LT(haze.skyFadeEnd, distance);
        EXPECT_GT(haze.fogDensity, 0.f);
    }
}
