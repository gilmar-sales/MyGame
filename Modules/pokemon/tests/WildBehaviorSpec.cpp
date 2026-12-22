#include <gtest/gtest.h>
#include "Locomotion.hpp"
#include "systems/WildBehavior.hpp"

using namespace WildBehavior;

TEST(WildBehaviorSpec, Arrival)
{
    EXPECT_TRUE(ArrivalSpeed(4.0f, 0.0f, 24.0f, 0.1f) == 0.0f);
    EXPECT_TRUE(ArrivalSpeed(4.0f, -1.0f, 24.0f, 0.1f) == 0.0f);
    EXPECT_TRUE(ArrivalSpeed(0.0f, 5.0f, 24.0f, 0.1f) == 0.0f);
    EXPECT_TRUE(ArrivalSpeed(4.0f, 50.0f, 24.0f, 0.1f) == 4.0f); // far: state speed untouched
    EXPECT_NEAR(ArrivalSpeed(100.0f, 2.0f, 24.0f, 0.0f), std::sqrt(2.0f * 24.0f * 2.0f), 1e-4f);
    // No stall: a tiny remaining distance still allows a (small) positive speed.
    EXPECT_TRUE(ArrivalSpeed(4.0f, 0.01f, 24.0f, 0.1f) > 0.0f);
    // The returned speed really stops in time (with the reaction step).
    const float v = ArrivalSpeed(100.0f, 1.5f, 24.0f, 0.1f);
    EXPECT_NEAR(v * 0.1f + v * v / 48.0f, 1.5f, 1e-3f);
    // Monotonic in distance.
    EXPECT_TRUE(ArrivalSpeed(7.0f, 1.0f, 24.0f, 0.1f) < ArrivalSpeed(7.0f, 2.0f, 24.0f, 0.1f));
}

TEST(WildBehaviorSpec, Holding)
{
    // Target jitter within +-0.1 of the tolerance never toggles the state.
    bool holding = false;
    int  toggles = 0;
    for(int i = 0; i < 300; ++i)
    {
        const float dist = 0.4f + (i % 2 ? 0.1f : -0.1f) * 0.9f; // 0.31 .. 0.49
        const bool  next = UpdateHolding(holding, dist, 0.4f);
        toggles += next != holding;
        holding = next;
    }
    EXPECT_TRUE(toggles <= 1);
    EXPECT_TRUE(!UpdateHolding(true, 0.4f + kResumeMargin + 0.01f, 0.4f)); // leaves beyond resume
    EXPECT_TRUE(UpdateHolding(true, 0.4f + kResumeMargin - 0.01f, 0.4f));
}

TEST(WildBehaviorSpec, Explore)
{
    const fra::Vec3 base {0, 0, 1};
    for(float d = -1.0f; d <= 1.0f; d += 0.25f)
    {
        const fra::Vec3 h = ExploreHeading(base, {1, 0, 0}, 0.0f, d);
        const float     ang = std::acos(std::clamp(fra::Dot(h, base), -1.0f, 1.0f));
        EXPECT_TRUE(ang <= kExploreDeviation + 1e-4f);
        EXPECT_NEAR(fra::Length(h), 1.0f, 1e-4f);
    }
    // Zero deviation, no edge: keeps heading. Full edge: points home.
    EXPECT_TRUE(fra::Length(ExploreHeading(base, {1, 0, 0}, 0.0f, 0.0f) - base) < 1e-4f);
    EXPECT_TRUE(fra::Length(ExploreHeading(base, {1, 0, 0}, 1.0f, 0.0f) - fra::Vec3 {1, 0, 0}) < 1e-4f);
    // Degenerate input stays finite.
    const fra::Vec3 z = ExploreHeading({0, 0, 0}, {0, 0, 0}, 0.5f, 0.3f);
    EXPECT_TRUE(std::isfinite(z.x) && std::isfinite(z.z));
    EXPECT_TRUE(EdgeWeight(0.0f, 10.0f) == 0.0f && std::abs(EdgeWeight(10.0f, 10.0f) - 1.0f) < 1e-5f);
    EXPECT_TRUE(EdgeWeight(8.0f, 10.0f) > 0.0f && EdgeWeight(8.0f, 10.0f) < 1.0f);
}

TEST(WildBehaviorSpec, SteerArrival)
{
    AgentGrid grid;
    grid.Build();
    SteerInput in;
    in.desired = {1, 0, 0};
    in.selfId = 1;
    in.finiteGoal = true;
    in.speed = 4.0f;
    in.stepSeconds = 0.1f;
    in.arriveRadius = 0.4f;
    in.distToGoal = 10.0f;
    EXPECT_TRUE(Steer(in, grid).speedScale == 1.0f);
    in.distToGoal = 0.4f;
    EXPECT_TRUE(Steer(in, grid).speedScale == 0.0f); // inside the stop radius: explicit stop
    in.distToGoal = 0.7f;
    const float s = Steer(in, grid).speedScale;
    EXPECT_TRUE(s > 0.0f && s < 1.0f);
    // Flee keeps full speed regardless of the (nearby) goal.
    in.finiteGoal = false;
    EXPECT_TRUE(Steer(in, grid).speedScale == 1.0f);
}

TEST(WildBehaviorSpec, Separation)
{
    // Coincident agents get opposite, stable pushes.
    AgentGrid grid;
    grid.Add({1, {0, 0, 0}, 0.5f});
    grid.Add({2, {0, 0, 0}, 0.5f});
    grid.Build();
    SteerInput a; a.selfId = 1; a.pos = {0, 0, 0}; a.desired = {0, 0, 1};
    SteerInput b = a; b.selfId = 2;
    const SteerOutput oa = Steer(a, grid);
    const SteerOutput ob = Steer(b, grid);
    EXPECT_TRUE(fra::Length(oa.dir - ob.dir) > 1e-3f);
    const SteerOutput oa2 = Steer(a, grid);
    EXPECT_TRUE(fra::Length(oa.dir - oa2.dir) < 1e-6f);

    // Dense group: the side correction is capped, direction stays finite and unit.
    AgentGrid crowd;
    for(int i = 0; i < 12; ++i)
    {
        crowd.Add({static_cast<std::uint64_t>(10 + i), {0.2f * i - 1.0f, 0, 0.7f}, 0.5f});
    }
    crowd.Build();
    SteerInput c; c.selfId = 99; c.pos = {0, 0, 0}; c.desired = {0, 0, 1};
    const SteerOutput oc = Steer(c, crowd);
    EXPECT_NEAR(fra::Length(oc.dir), 1.0f, 1e-4f);
    EXPECT_TRUE(std::isfinite(oc.dir.x) && std::isfinite(oc.speedScale));

    // A big neighbour beyond the default 3-unit search is still seen.
    AgentGrid big;
    big.Add({5, {0, 0, 2.4f}, 2.0f});
    big.Build();
    SteerInput d; d.selfId = 1; d.pos = {0, 0, 0}; d.desired = {0, 0, 1};
    EXPECT_TRUE(Steer(d, big).speedScale < 1.0f);
}

TEST(WildBehaviorSpec, Profile)
{
    const Locomotion::Settings base {};
    const Locomotion::Settings agile = Locomotion::Scale(base, {1.25f, 1.25f, 1.25f});
    const Locomotion::Settings heavy = Locomotion::Scale(base, {0.75f, 0.75f, 0.75f});
    EXPECT_NEAR(agile.groundAccel, 18.0f * 1.25f, 1e-4f);
    EXPECT_NEAR(heavy.turnRun, 360.0f * 0.75f, 1e-3f);
    // Invalid multipliers fall back to the shared values.
    const Locomotion::Settings bad = Locomotion::Scale(base, {0.0f, -1.0f, std::nanf("")});
    EXPECT_TRUE(bad.groundAccel == base.groundAccel && bad.brakeDecel == base.brakeDecel &&
          bad.turnStill == base.turnStill);

    // Agile reaches full speed sooner than heavy.
    const auto timeTo = [](const Locomotion::Settings &s) {
        Locomotion::State st; Locomotion::Reset(st, 0.0f);
        Locomotion::Input in; in.intent = {0, 4};
        for(int i = 1; i <= 600; ++i)
        {
            if(Locomotion::Step(s, st, in, 1.0f / 120.0f).velocity.y >= 3.99f) return i / 120.0f;
        }
        return 99.0f;
    };
    EXPECT_TRUE(timeTo(agile) < timeTo(base) && timeTo(base) < timeTo(heavy));
}

TEST(WildBehaviorSpec, LookAhead)
{
    EXPECT_NEAR(LookAhead(0.0f, 24.0f, 0.5f, 0.25f), 0.5f, 1e-5f);
    EXPECT_TRUE(LookAhead(7.0f, 24.0f, 0.5f, 0.25f) > LookAhead(4.0f, 24.0f, 0.5f, 0.25f));
    EXPECT_TRUE(std::isfinite(LookAhead(4.0f, 0.0f, 0.5f, 0.25f)));
}
