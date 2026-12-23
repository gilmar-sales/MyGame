#include <gtest/gtest.h>
#include "components/Locomotion.hpp"
#include "components/SprintDash.hpp"

#include <cstdlib>

using namespace Locomotion;

static Settings S;

static Output Simulate(State &st, const Input &in, float t, float fps, float *dist = nullptr)
{
    Output o; const float dt = 1.0f / fps; const int n = static_cast<int>(std::round(t * fps));
    for(int i = 0; i < n; ++i) { o = Step(S, st, in, dt); if(dist) *dist += fra::Length(o.velocity) * dt; }
    return o;
}

TEST(LocomotionSpec, Angles)
{
    EXPECT_NEAR(SignedAngle(0, Radians(90)), Radians(90), 1e-4f);
    EXPECT_NEAR(SignedAngle(0, Radians(-90)), -Radians(90), 1e-4f);
    // 179 -> -179 takes the short way (+2 deg)
    EXPECT_NEAR(SignedAngle(Radians(179), Radians(-179)), Radians(2), 1e-3f);
    EXPECT_TRUE(SignedAngle(0, kPi, 1.0f) > 0); EXPECT_TRUE(SignedAngle(0, kPi, -1.0f) < 0);
    EXPECT_NEAR(std::abs(SignedAngle(0, kPi)), kPi, 1e-3f);
}

TEST(LocomotionSpec, Cardinals)
{
    // YawToQuat must match the legacy quatLookAt(-front) on all four directions.
    const fra::Vec3 dirs[] = {{0,0,1},{1,0,0},{0,0,-1},{-1,0,0}};
    for(const auto &d : dirs)
    {
        const fra::Quat legacy = fra::LookRotation(-d, fra::Vec3{0,1,0});
        const fra::Quat mine = YawToQuat(YawOf({d.x, d.z}));
        EXPECT_TRUE(std::abs(fra::Dot(legacy, mine)) > 0.9999f);
        EXPECT_NEAR(WrapAngle(QuatToYaw(mine) - YawOf({d.x, d.z})), 0.0f, 1e-3f);
    }
}

TEST(LocomotionSpec, TurnLimit)
{
    State st; Reset(st, 0.0f);
    Input in; in.hasFacing = true; in.facing = Front(Radians(90));
    const Output o = Step(S, st, in, 1.0f / 60.0f);
    EXPECT_NEAR(o.yaw, Radians(720.0f / 60.0f), 1e-3f); // limited per step
    // 180 flip: stable direction over steps
    State f; Reset(f, 0.0f); Input back; back.hasFacing = true; back.facing = {0, -1};
    float prev = 0; int flips = 0; float sign = 0;
    for(int i = 0; i < 60; ++i)
    {
        const float y = Step(S, f, back, 1.0f / 60.0f).yaw;
        const float d = WrapAngle(y - prev);
        if(sign != 0 && d * sign < 0 && std::abs(y) < kPi - 0.05f) ++flips;
        if(std::abs(d) > 1e-6f) sign = d > 0 ? 1.0f : -1.0f;
        prev = y;
    }
    EXPECT_TRUE(flips == 0);
    EXPECT_NEAR(std::abs(WrapAngle(f.yaw)), kPi, 1e-3f);
}

TEST(LocomotionSpec, Degenerate)
{
    State st; Reset(st, 0.3f);
    Input in; in.intent = {1e-9f, 1e-9f};
    for(int i = 0; i < 100; ++i) { const Output o = Step(S, st, in, 1.0f/60.0f); EXPECT_TRUE(IsFinite(o.velocity)); EXPECT_NEAR(o.yaw, 0.3f, 1e-6f); }
    const Output z = Step(S, st, in, 0.0f); EXPECT_NEAR(z.yaw, 0.3f, 1e-6f);
    const Output n = Step(S, st, in, -1.0f); EXPECT_NEAR(n.yaw, 0.3f, 1e-6f);
    Input bad; bad.intent = {NAN, 1}; const Output b = Step(S, st, bad, 1.0f/60.0f); EXPECT_TRUE(IsFinite(b.velocity));
    const Output inf = Step(S, st, in, INFINITY); EXPECT_TRUE(IsFinite(inf.velocity));
    // uninitialised state is handled
    State u; const Output uo = Step(S, u, in, 0.016f); EXPECT_TRUE(IsFinite(uo.velocity));
}

TEST(LocomotionSpec, FrameRateIndependence)
{
    float d[3], stop[3]; const float fps[] = {30, 60, 120};
    for(int k = 0; k < 3; ++k)
    {
        State st; Reset(st, 0.0f);
        Input in; in.intent = {0, 7.0f};
        d[k] = 0; Simulate(st, in, 1.0f, fps[k], &d[k]);
        EXPECT_NEAR(fra::Length(st.velocity), 7.0f, 1e-3f);
        Input none; float sd = 0; const float dt = 1.0f / fps[k]; int frames = 0;
        while(fra::Length(st.velocity) > 1e-4f && frames < 1000) { auto o = Step(S, st, none, dt); sd += fra::Length(o.velocity) * dt; ++frames; }
        stop[k] = frames * dt; d[k] += sd;
    }
    for(int k = 1; k < 3; ++k)
    {
        EXPECT_TRUE(std::abs(d[k] - d[0]) / d[0] < 0.05f);
        EXPECT_TRUE(std::abs(stop[k] - stop[0]) < 0.05f * stop[0] + 1.0f / 30.0f);
    }
}

TEST(LocomotionSpec, Reference)
{
    // 0 -> 4 in ~0.22 s ; 7 -> 0 in ~0.29 s over ~1.02 units
    State st; Reset(st, 0); Input in; in.intent = {0, 4.0f};
    int n = 0; while(fra::Length(st.velocity) < 3.999f && n < 600) { Step(S, st, in, 1.0f/60); ++n; }
    EXPECT_NEAR(n / 60.0f, 0.222f, 0.03f);
    Reset(st, 0, {0, 7}); Input none; float dist = 0; n = 0;
    while(fra::Length(st.velocity) > 1e-4f && n < 600) { auto o = Step(S, st, none, 1.0f/60); dist += fra::Length(o.velocity) / 60; ++n; }
    EXPECT_NEAR(n / 60.0f, 0.292f, 0.03f); EXPECT_NEAR(dist, 1.02f, 0.15f);
}

TEST(LocomotionSpec, FrontalBehaviour)
{
    // 180 reversal at full speed: brakes while turning, never exceeds limit, ends up going the other way.
    State st; Reset(st, 0, {0, 7}); Input in; in.intent = {0, -7.0f};
    float maxSpeed = 0, minSpeed = 99;
    for(int i = 0; i < 120; ++i) { auto o = Step(S, st, in, 1.0f/60); const float v = fra::Length(o.velocity); maxSpeed = std::max(maxSpeed, v); if(i > 5 && i < 25) minSpeed = std::min(minSpeed, v); }
    EXPECT_TRUE(maxSpeed <= 7.0f + 1e-3f); EXPECT_TRUE(minSpeed < 3.0f);
    EXPECT_NEAR(st.velocity.y, -7.0f, 1e-2f);
    // diagonal does not exceed the requested magnitude
    State d; Reset(d, 0); Input di; di.intent = fra::Normalize(fra::Vec2{1,1}) * 4.0f;
    Simulate(d, di, 1.0f, 60); EXPECT_NEAR(fra::Length(d.velocity), 4.0f, 1e-3f);
    // independent facing preserves the direction of travel while body turns
    State f; Reset(f, 0); Input fi; fi.intent = {3, 0}; fi.hasFacing = true; fi.facing = {0, 1};
    Simulate(f, fi, 1.0f, 60); EXPECT_NEAR(f.velocity.x, 3.0f, 1e-3f); EXPECT_NEAR(f.yaw, 0.0f, 1e-4f);
}

TEST(LocomotionSpec, WallAndAir)
{
    State st; Reset(st, 0); Input in; in.intent = {0, 7.0f}; in.hasMeasured = true; in.measured = {0, 0};
    Simulate(st, in, 2.0f, 60); EXPECT_TRUE(fra::Length(st.velocity) < 1.0f); // no accumulated push into a wall
    State a; Reset(a, 0, {0, 5}); Input air; air.mode = Mode::Air;
    Simulate(a, air, 0.5f, 60); EXPECT_NEAR(a.velocity.y, 5.0f, 1e-3f);        // momentum preserved
    air.intent = {0, -5.0f}; Step(S, a, air, 1.0f/60);
    EXPECT_NEAR(a.velocity.y, 5.0f - 18.0f * 0.35f / 60.0f, 1e-3f);       // limited air control
}

TEST(LocomotionSpec, SlideFromCharacterApex)
{
    const fra::Vec2 rest {0.0f};
    const auto slide = SlideOffCharacter(rest, rest, rest, 0.0f);
    EXPECT_GT(slide.y, 0.0f);
    EXPECT_FLOAT_EQ(slide.x, 0.0f);
    EXPECT_LT(SlideOffCharacter({-0.1f, 0}, rest, rest, 0.0f).x, 0.0f);
}

TEST(LocomotionSpec, SlideOvercomesInwardInputOnMovingCharacter)
{
    const fra::Vec2 support {1, 0};
    const fra::Vec2 normal {0.2f, 0};
    const auto slide = SlideOffCharacter({-7, 3}, support, normal, 0.0f);
    EXPECT_GT(slide.x, support.x);
    EXPECT_FLOAT_EQ(slide.y, 3.0f);
    EXPECT_FLOAT_EQ(SlideOffCharacter({7, 0}, support, normal, 0.0f).x, 7.0f);
}

TEST(LocomotionSpec, SprintDashLocksSecondDirectionAndChargesOnce)
{
    for(float fps : {30.f, 60.f, 144.f})
    {
        SprintDash dash;
        MovementStamina budget;
        float stamina = 100.f;
        budget.Settle(stamina, 100.f, 10.f, 0.f);
        const float dt = 1.f / fps;
        EXPECT_EQ(dash.Step(true, Mode::Ground, {1, 0}, dt, budget), 0.f);
        EXPECT_EQ(dash.Step(false, Mode::Ground, {1, 0}, dt, budget), 0.f);
        fra::Vec2 distance {0.f};
        for(int i = 0; i < fps; ++i)
        {
            const float fraction = dash.Step(i == 0, Mode::Ground,
                i == 0 ? fra::Vec2 {-1, 1} : fra::Vec2 {0.f}, dt, budget);
            if(fraction == 0.f)
                break;
            distance += dash.direction * (SprintDash::speed * fraction * dt);
            budget.Settle(stamina, 100.f, 10.f, dt);
            EXPECT_EQ(stamina, 85.f);
        }
        EXPECT_NEAR(distance.x, -distance.y, 1e-5f);
        EXPECT_GT(distance.y, 0.f);
        EXPECT_NEAR(fra::Length(distance), 2.88f, 1e-4f);
    }
}

TEST(LocomotionSpec, SprintDashRequiresTimelyPressGroundMovementAndStamina)
{
    SprintDash dash;
    MovementStamina budget;
    budget.available = 14.f;
    const fra::Vec2 zero {0.f}, dir {1, 0};
    dash.Step(true, Mode::Ground, dir, 0.01f, budget);
    EXPECT_EQ(dash.Step(true, Mode::Ground, dir, 0.1f, budget), 0.f);
    EXPECT_EQ(budget.spent, 0.f);
    budget.available = 15.f;
    EXPECT_EQ(dash.Step(true, Mode::Ground, dir, 0.31f, budget), 0.f);
    EXPECT_EQ(dash.Step(true, Mode::Ground, zero, 0.01f, budget), 0.f);
    EXPECT_EQ(dash.Step(true, Mode::Air, dir, 0.01f, budget), 0.f);
    EXPECT_EQ(dash.Step(true, Mode::Ground, dir, 0.01f, budget), 0.f);
    EXPECT_GT(dash.Step(true, Mode::Ground, dir, 0.1f, budget), 0.f);
    EXPECT_EQ(dash.Step(false, Mode::Crouch, dir, 0.01f, budget), 0.f);
}

TEST(LocomotionSpec, SprintDrainsWithoutRegenAndRecoversAfterExhaustion)
{
    MovementStamina budget;
    float stamina = 13.f;
    budget.Settle(stamina, 100.f, 10.f, 0.f);
    EXPECT_TRUE(budget.Sprint(1.f));
    budget.Settle(stamina, 100.f, 10.f, 1.f);
    EXPECT_FLOAT_EQ(stamina, 1.f);
    EXPECT_TRUE(budget.Sprint(0.1f));
    budget.Settle(stamina, 100.f, 10.f, 0.1f);
    EXPECT_EQ(stamina, 0.f);
    budget.Settle(stamina, 100.f, 10.f, 1.f);
    EXPECT_FALSE(budget.Sprint(0.1f));
    budget.Settle(stamina, 100.f, 10.f, 0.5f);
    EXPECT_TRUE(budget.Sprint(0.1f));
}
