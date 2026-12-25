#include <gtest/gtest.h>
#include "components/LocomotionAnim.hpp"
#include "components/LocomotionSpeeds.hpp"
#include <utility>

#include <limits>

using namespace LocomotionAnim;

TEST(LocomotionAnimSpec, Rate)
{
    EXPECT_NEAR(PlaybackRate(4.0f, 4.0f), 1.0f, 1e-6f);
    EXPECT_NEAR(PlaybackRate(5.0f, 4.0f), 1.25f, 1e-6f);
    EXPECT_NEAR(PlaybackRate(0.3f, 4.0f), kMinRate, 1e-6f); // crawling: clamped, not slow motion
    EXPECT_NEAR(PlaybackRate(20.0f, 4.0f), kMaxRate, 1e-6f);
    EXPECT_NEAR(PlaybackRate(3.0f, 0.0f), 1.0f, 1e-6f);     // bad reference
    EXPECT_NEAR(PlaybackRate(std::numeric_limits<float>::quiet_NaN(), 4.0f), 1.0f, 1e-6f);
    EXPECT_NEAR(PlaybackRate(-1.0f, 4.0f), 1.0f, 1e-6f);
}

TEST(LocomotionAnimSpec, TurnSide)
{
    const float d90 = 1.5707963f, d170 = 2.9670597f, d30 = 0.5235988f, d10 = 0.1745329f;
    EXPECT_TRUE(TurnSide(0, d90, true) == 1);
    EXPECT_TRUE(TurnSide(0, -d90, true) == -1);
    EXPECT_TRUE(TurnSide(0, d30, true) == 0);              // below enter: no turn
    EXPECT_TRUE(TurnSide(0, d90, false) == 0);             // not eligible (moving, airborne...)
    EXPECT_TRUE(TurnSide(1, d30, true) == 1);              // hysteresis: still active at 30°
    EXPECT_TRUE(TurnSide(1, d10, true) == 0);              // exits below 15°
    EXPECT_TRUE(TurnSide(1, -d170, true) == 1);            // never flips side while active
    EXPECT_TRUE(TurnSide(-1, d170, true) == -1);
    EXPECT_TRUE(TurnSide(1, d90, false) == 0);             // interrupted
}

TEST(LocomotionSpeedsSpec, CyclesMatchMovementWithoutClampingTheRate)
{
    for(const auto &s : {kTrainerSpeeds, kPokemonSpeeds})
    {
        for(const auto [move, clip] : {std::pair {s.walk, s.walkClip}, std::pair {s.run, s.runClip},
                                       std::pair {s.crouch, s.crouchClip}})
        {
            EXPECT_FLOAT_EQ(LocomotionAnim::PlaybackRate(move, clip, LocomotionAnim::kMinRate, s.maxRate),
                            move / clip);
        }
        EXPECT_LT(s.walk, s.runExit);
        EXPECT_LT(s.runExit, s.runEnter);
        EXPECT_LT(s.runEnter, s.run);
    }
}
