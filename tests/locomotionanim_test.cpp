// Standalone tests for Modules/charactermovement/src/components/LocomotionAnim.hpp.
// Build: g++ -std=c++20 -IModules/charactermovement/src/components tests/locomotionanim_test.cpp
#include "LocomotionAnim.hpp"

#include <cstdio>
#include <limits>

using namespace LocomotionAnim;

static int gFailures = 0;
#define CHECK(c) do { if(!(c)) { std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); ++gFailures; } } while(0)
#define NEAR(a, b, e) CHECK(std::abs((a) - (b)) <= (e))

static void TestRate()
{
    NEAR(PlaybackRate(4.0f, 4.0f), 1.0f, 1e-6f);
    NEAR(PlaybackRate(5.0f, 4.0f), 1.25f, 1e-6f);
    NEAR(PlaybackRate(0.3f, 4.0f), kMinRate, 1e-6f); // crawling: clamped, not slow motion
    NEAR(PlaybackRate(20.0f, 4.0f), kMaxRate, 1e-6f);
    NEAR(PlaybackRate(3.0f, 0.0f), 1.0f, 1e-6f);     // bad reference
    NEAR(PlaybackRate(std::numeric_limits<float>::quiet_NaN(), 4.0f), 1.0f, 1e-6f);
    NEAR(PlaybackRate(-1.0f, 4.0f), 1.0f, 1e-6f);
}

static void TestTurnSide()
{
    const float d90 = 1.5707963f, d170 = 2.9670597f, d30 = 0.5235988f, d10 = 0.1745329f;
    CHECK(TurnSide(0, d90, true) == 1);
    CHECK(TurnSide(0, -d90, true) == -1);
    CHECK(TurnSide(0, d30, true) == 0);              // below enter: no turn
    CHECK(TurnSide(0, d90, false) == 0);             // not eligible (moving, airborne...)
    CHECK(TurnSide(1, d30, true) == 1);              // hysteresis: still active at 30°
    CHECK(TurnSide(1, d10, true) == 0);              // exits below 15°
    CHECK(TurnSide(1, -d170, true) == 1);            // never flips side while active
    CHECK(TurnSide(-1, d170, true) == -1);
    CHECK(TurnSide(1, d90, false) == 0);             // interrupted
}

int main()
{
    TestRate();
    TestTurnSide();
    std::printf(gFailures == 0 ? "OK\n" : "%d failure(s)\n", gFailures);
    return gFailures == 0 ? 0 : 1;
}
