// Standalone tests for the pure helpers in Modules/pokemon/src/systems/WildBehavior.hpp and the
// profile scaling in Locomotion.hpp.
// Build: g++ -std=c++20 -I<glm include> -Itests/stubs
//        -IModules/pokemon/src -IModules/charactermovement/src/components tests/wildbehavior_test.cpp
#include "Locomotion.hpp"
#include "systems/WildBehavior.hpp"

#include <cstdio>

using namespace WildBehavior;

static int gFailures = 0;
#define CHECK(c) do { if(!(c)) { std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); ++gFailures; } } while(0)
#define NEAR(a, b, e) CHECK(std::abs((a) - (b)) <= (e))

static void TestArrival()
{
    CHECK(ArrivalSpeed(4.0f, 0.0f, 24.0f, 0.1f) == 0.0f);
    CHECK(ArrivalSpeed(4.0f, -1.0f, 24.0f, 0.1f) == 0.0f);
    CHECK(ArrivalSpeed(0.0f, 5.0f, 24.0f, 0.1f) == 0.0f);
    CHECK(ArrivalSpeed(4.0f, 50.0f, 24.0f, 0.1f) == 4.0f); // far: state speed untouched
    NEAR(ArrivalSpeed(100.0f, 2.0f, 24.0f, 0.0f), std::sqrt(2.0f * 24.0f * 2.0f), 1e-4f);
    // No stall: a tiny remaining distance still allows a (small) positive speed.
    CHECK(ArrivalSpeed(4.0f, 0.01f, 24.0f, 0.1f) > 0.0f);
    // The returned speed really stops in time (with the reaction step).
    const float v = ArrivalSpeed(100.0f, 1.5f, 24.0f, 0.1f);
    NEAR(v * 0.1f + v * v / 48.0f, 1.5f, 1e-3f);
    // Monotonic in distance.
    CHECK(ArrivalSpeed(7.0f, 1.0f, 24.0f, 0.1f) < ArrivalSpeed(7.0f, 2.0f, 24.0f, 0.1f));
}

static void TestHolding()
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
    CHECK(toggles <= 1);
    CHECK(!UpdateHolding(true, 0.4f + kResumeMargin + 0.01f, 0.4f)); // leaves beyond resume
    CHECK(UpdateHolding(true, 0.4f + kResumeMargin - 0.01f, 0.4f));
}

static void TestExplore()
{
    const glm::vec3 base {0, 0, 1};
    for(float d = -1.0f; d <= 1.0f; d += 0.25f)
    {
        const glm::vec3 h = ExploreHeading(base, {1, 0, 0}, 0.0f, d);
        const float     ang = std::acos(std::clamp(glm::dot(h, base), -1.0f, 1.0f));
        CHECK(ang <= kExploreDeviation + 1e-4f);
        NEAR(glm::length(h), 1.0f, 1e-4f);
    }
    // Zero deviation, no edge: keeps heading. Full edge: points home.
    CHECK(glm::length(ExploreHeading(base, {1, 0, 0}, 0.0f, 0.0f) - base) < 1e-4f);
    CHECK(glm::length(ExploreHeading(base, {1, 0, 0}, 1.0f, 0.0f) - glm::vec3 {1, 0, 0}) < 1e-4f);
    // Degenerate input stays finite.
    const glm::vec3 z = ExploreHeading({0, 0, 0}, {0, 0, 0}, 0.5f, 0.3f);
    CHECK(std::isfinite(z.x) && std::isfinite(z.z));
    CHECK(EdgeWeight(0.0f, 10.0f) == 0.0f && std::abs(EdgeWeight(10.0f, 10.0f) - 1.0f) < 1e-5f);
    CHECK(EdgeWeight(8.0f, 10.0f) > 0.0f && EdgeWeight(8.0f, 10.0f) < 1.0f);
}

static void TestSteerArrival()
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
    CHECK(Steer(in, grid).speedScale == 1.0f);
    in.distToGoal = 0.4f;
    CHECK(Steer(in, grid).speedScale == 0.0f); // inside the stop radius: explicit stop
    in.distToGoal = 0.7f;
    const float s = Steer(in, grid).speedScale;
    CHECK(s > 0.0f && s < 1.0f);
    // Flee keeps full speed regardless of the (nearby) goal.
    in.finiteGoal = false;
    CHECK(Steer(in, grid).speedScale == 1.0f);
}

static void TestSeparation()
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
    CHECK(glm::length(oa.dir - ob.dir) > 1e-3f);
    const SteerOutput oa2 = Steer(a, grid);
    CHECK(glm::length(oa.dir - oa2.dir) < 1e-6f);

    // Dense group: the side correction is capped, direction stays finite and unit.
    AgentGrid crowd;
    for(int i = 0; i < 12; ++i)
    {
        crowd.Add({static_cast<std::uint64_t>(10 + i), {0.2f * i - 1.0f, 0, 0.7f}, 0.5f});
    }
    crowd.Build();
    SteerInput c; c.selfId = 99; c.pos = {0, 0, 0}; c.desired = {0, 0, 1};
    const SteerOutput oc = Steer(c, crowd);
    NEAR(glm::length(oc.dir), 1.0f, 1e-4f);
    CHECK(std::isfinite(oc.dir.x) && std::isfinite(oc.speedScale));

    // A big neighbour beyond the default 3-unit search is still seen.
    AgentGrid big;
    big.Add({5, {0, 0, 2.4f}, 2.0f});
    big.Build();
    SteerInput d; d.selfId = 1; d.pos = {0, 0, 0}; d.desired = {0, 0, 1};
    CHECK(Steer(d, big).speedScale < 1.0f);
}

static void TestProfile()
{
    const Locomotion::Settings base {};
    const Locomotion::Settings agile = Locomotion::Scale(base, {1.25f, 1.25f, 1.25f});
    const Locomotion::Settings heavy = Locomotion::Scale(base, {0.75f, 0.75f, 0.75f});
    NEAR(agile.groundAccel, 18.0f * 1.25f, 1e-4f);
    NEAR(heavy.turnRun, 360.0f * 0.75f, 1e-3f);
    // Invalid multipliers fall back to the shared values.
    const Locomotion::Settings bad = Locomotion::Scale(base, {0.0f, -1.0f, std::nanf("")});
    CHECK(bad.groundAccel == base.groundAccel && bad.brakeDecel == base.brakeDecel &&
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
    CHECK(timeTo(agile) < timeTo(base) && timeTo(base) < timeTo(heavy));
}

static void TestLookAhead()
{
    NEAR(LookAhead(0.0f, 24.0f, 0.5f, 0.25f), 0.5f, 1e-5f);
    CHECK(LookAhead(7.0f, 24.0f, 0.5f, 0.25f) > LookAhead(4.0f, 24.0f, 0.5f, 0.25f));
    CHECK(std::isfinite(LookAhead(4.0f, 0.0f, 0.5f, 0.25f)));
}

int main()
{
    TestArrival();
    TestHolding();
    TestExplore();
    TestSteerArrival();
    TestSeparation();
    TestProfile();
    TestLookAhead();
    std::printf(gFailures ? "FAILED (%d)\n" : "OK\n", gFailures);
    return gFailures ? 1 : 0;
}
