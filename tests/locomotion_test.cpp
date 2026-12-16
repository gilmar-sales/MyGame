// Standalone tests for Modules/charactermovement/src/components/Locomotion.hpp.
// Build: g++ -std=c++20 -I<glm include> -IModules/charactermovement/src/components tests/locomotion_test.cpp
#include "Locomotion.hpp"

#include <cstdio>
#include <cstdlib>

using namespace Locomotion;

static int gFailures = 0;
#define CHECK(c) do { if(!(c)) { std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); ++gFailures; } } while(0)
#define NEAR(a, b, e) CHECK(std::abs((a) - (b)) <= (e))

static Settings S;

static Output Run(State &st, const Input &in, float t, float fps, float *dist = nullptr)
{
    Output o; const float dt = 1.0f / fps; const int n = static_cast<int>(std::round(t * fps));
    for(int i = 0; i < n; ++i) { o = Step(S, st, in, dt); if(dist) *dist += glm::length(o.velocity) * dt; }
    return o;
}

static void TestAngles()
{
    NEAR(SignedAngle(0, Radians(90)), Radians(90), 1e-4f);
    NEAR(SignedAngle(0, Radians(-90)), -Radians(90), 1e-4f);
    // 179 -> -179 takes the short way (+2 deg)
    NEAR(SignedAngle(Radians(179), Radians(-179)), Radians(2), 1e-3f);
    CHECK(SignedAngle(0, kPi, 1.0f) > 0); CHECK(SignedAngle(0, kPi, -1.0f) < 0);
    NEAR(std::abs(SignedAngle(0, kPi)), kPi, 1e-3f);
}

static void TestCardinals()
{
    // YawToQuat must match the legacy quatLookAt(-front) on all four directions.
    const glm::vec3 dirs[] = {{0,0,1},{1,0,0},{0,0,-1},{-1,0,0}};
    for(const auto &d : dirs)
    {
        const glm::quat legacy = glm::quatLookAt(-d, glm::vec3{0,1,0});
        const glm::quat mine = YawToQuat(YawOf({d.x, d.z}));
        CHECK(std::abs(glm::dot(legacy, mine)) > 0.9999f);
        NEAR(WrapAngle(QuatToYaw(mine) - YawOf({d.x, d.z})), 0.0f, 1e-3f);
    }
}

static void TestTurnLimit()
{
    State st; Reset(st, 0.0f);
    Input in; in.hasFacing = true; in.facing = Front(Radians(90));
    const Output o = Step(S, st, in, 1.0f / 60.0f);
    NEAR(o.yaw, Radians(720.0f / 60.0f), 1e-3f); // limited per step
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
    CHECK(flips == 0);
    NEAR(std::abs(WrapAngle(f.yaw)), kPi, 1e-3f);
}

static void TestDegenerate()
{
    State st; Reset(st, 0.3f);
    Input in; in.intent = {1e-9f, 1e-9f};
    for(int i = 0; i < 100; ++i) { const Output o = Step(S, st, in, 1.0f/60.0f); CHECK(IsFinite(o.velocity)); NEAR(o.yaw, 0.3f, 1e-6f); }
    const Output z = Step(S, st, in, 0.0f); NEAR(z.yaw, 0.3f, 1e-6f);
    const Output n = Step(S, st, in, -1.0f); NEAR(n.yaw, 0.3f, 1e-6f);
    Input bad; bad.intent = {NAN, 1}; const Output b = Step(S, st, bad, 1.0f/60.0f); CHECK(IsFinite(b.velocity));
    const Output inf = Step(S, st, in, INFINITY); CHECK(IsFinite(inf.velocity));
    // uninitialised state is handled
    State u; const Output uo = Step(S, u, in, 0.016f); CHECK(IsFinite(uo.velocity));
}

static void TestFrameRateIndependence()
{
    float d[3], stop[3]; const float fps[] = {30, 60, 120};
    for(int k = 0; k < 3; ++k)
    {
        State st; Reset(st, 0.0f);
        Input in; in.intent = {0, 7.0f};
        d[k] = 0; Run(st, in, 1.0f, fps[k], &d[k]);
        NEAR(glm::length(st.velocity), 7.0f, 1e-3f);
        Input none; float sd = 0; const float dt = 1.0f / fps[k]; int frames = 0;
        while(glm::length(st.velocity) > 1e-4f && frames < 1000) { auto o = Step(S, st, none, dt); sd += glm::length(o.velocity) * dt; ++frames; }
        stop[k] = frames * dt; d[k] += sd;
        std::printf("fps %3.0f: dist %.3f  stop time %.3f\n", fps[k], d[k], stop[k]);
    }
    for(int k = 1; k < 3; ++k)
    {
        CHECK(std::abs(d[k] - d[0]) / d[0] < 0.05f);
        CHECK(std::abs(stop[k] - stop[0]) < 0.05f * stop[0] + 1.0f / 30.0f);
    }
}

static void TestReference()
{
    // 0 -> 4 in ~0.22 s ; 7 -> 0 in ~0.29 s over ~1.02 units
    State st; Reset(st, 0); Input in; in.intent = {0, 4.0f};
    int n = 0; while(glm::length(st.velocity) < 3.999f && n < 600) { Step(S, st, in, 1.0f/60); ++n; }
    NEAR(n / 60.0f, 0.222f, 0.03f);
    Reset(st, 0, {0, 7}); Input none; float dist = 0; n = 0;
    while(glm::length(st.velocity) > 1e-4f && n < 600) { auto o = Step(S, st, none, 1.0f/60); dist += glm::length(o.velocity) / 60; ++n; }
    NEAR(n / 60.0f, 0.292f, 0.03f); NEAR(dist, 1.02f, 0.15f);
}

static void TestFrontalBehaviour()
{
    // 180 reversal at full speed: brakes while turning, never exceeds limit, ends up going the other way.
    State st; Reset(st, 0, {0, 7}); Input in; in.intent = {0, -7.0f};
    float maxSpeed = 0, minSpeed = 99;
    for(int i = 0; i < 120; ++i) { auto o = Step(S, st, in, 1.0f/60); const float v = glm::length(o.velocity); maxSpeed = std::max(maxSpeed, v); if(i > 5 && i < 25) minSpeed = std::min(minSpeed, v); }
    CHECK(maxSpeed <= 7.0f + 1e-3f); CHECK(minSpeed < 3.0f);
    NEAR(st.velocity.y, -7.0f, 1e-2f);
    // diagonal does not exceed the requested magnitude
    State d; Reset(d, 0); Input di; di.intent = glm::normalize(glm::vec2{1,1}) * 4.0f;
    Run(d, di, 1.0f, 60); NEAR(glm::length(d.velocity), 4.0f, 1e-3f);
    // independent facing preserves the direction of travel while body turns
    State f; Reset(f, 0); Input fi; fi.intent = {3, 0}; fi.hasFacing = true; fi.facing = {0, 1};
    Run(f, fi, 1.0f, 60); NEAR(f.velocity.x, 3.0f, 1e-3f); NEAR(f.yaw, 0.0f, 1e-4f);
}

static void TestWallAndAir()
{
    State st; Reset(st, 0); Input in; in.intent = {0, 7.0f}; in.hasMeasured = true; in.measured = {0, 0};
    Run(st, in, 2.0f, 60); CHECK(glm::length(st.velocity) < 1.0f); // no accumulated push into a wall
    State a; Reset(a, 0, {0, 5}); Input air; air.mode = Mode::Air;
    Run(a, air, 0.5f, 60); NEAR(a.velocity.y, 5.0f, 1e-3f);        // momentum preserved
    air.intent = {0, -5.0f}; Step(S, a, air, 1.0f/60);
    NEAR(a.velocity.y, 5.0f - 18.0f * 0.35f / 60.0f, 1e-3f);       // limited air control
}

int main()
{
    TestAngles(); TestCardinals(); TestTurnLimit(); TestDegenerate();
    TestFrameRateIndependence(); TestReference(); TestFrontalBehaviour(); TestWallAndAir();
    std::printf(gFailures ? "%d FAILURES\n" : "ALL PASSED\n", gFailures);
    return gFailures ? 1 : 0;
}
