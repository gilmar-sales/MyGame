#include "components/Locomotion.hpp"
#include "components/SprintDash.hpp"
#include "components/Swimming.hpp"

#include <gtest/gtest.h>

using namespace Swimming;

TEST(SwimmingSpec, EnterAndExitHaveHysteresis)
{
    const Profile p = ForHeight(kTrainer, 1.55f);
    EXPECT_FALSE(Update(false, p.enterDepth - 0.05f, true, 0.0f, p)); // wading
    EXPECT_TRUE(Update(false, p.enterDepth, true, 0.0f, p));
    // Between the thresholds the current mode is kept.
    const float between = (p.enterDepth + p.exitDepth) * 0.5f;
    EXPECT_TRUE(Update(true, between, true, 0.0f, p));
    EXPECT_FALSE(Update(false, between, true, 0.0f, p));
    EXPECT_FALSE(Update(true, p.exitDepth, true, 0.0f, p)); // reached the shallows
    // Floating high while moving does not end the swim without ground.
    EXPECT_TRUE(Update(true, p.moveImmersion, false, 0.0f, p));
}

TEST(SwimmingSpec, DepthsFollowTheBodyHeight)
{
    for(const float height: {1.0f, 1.55f, 2.6f})
    {
        const Profile p = ForHeight(kTrainer, height);
        EXPECT_FLOAT_EQ(p.idleImmersion, kTrainer.idle * height);
        // The head stays out, and the thresholds keep their order.
        EXPECT_LT(p.enterDepth, height);
        EXPECT_LT(p.exitDepth, p.enterDepth);
        EXPECT_LT(p.moveImmersion, p.exitDepth);
        EXPECT_GT(p.exitDepth, kClearDepth);
    }
}

TEST(SwimmingSpec, JumpingOutDoesNotReenterWhileRising)
{
    const Profile p = ForHeight(kTrainer, 1.55f);
    EXPECT_FALSE(Update(false, 2.0f, false, 5.0f, p));
    EXPECT_TRUE(Update(false, 2.0f, false, -1.0f, p));
    EXPECT_FALSE(Update(true, 0.0f, false, 0.0f, p)); // clear of the water
}

TEST(SwimmingSpec, BodySettlesAtTheImmersionDepthEvenAfterADive)
{
    constexpr float dt = 1.0f / 60.0f;
    float depth = 3.0f;
    float speed = -8.0f; // falling in
    for(int i = 0; i < 600; ++i)
    {
        speed = FloatVelocity(speed - 9.81f * dt, depth, 1.6f, dt);
        depth -= speed * dt;
    }
    EXPECT_NEAR(depth, 1.6f, 0.1f);
    EXPECT_NEAR(speed, 0.0f, 0.2f);
}

TEST(SwimmingSpec, NoDashInTheWater)
{
    Locomotion::SprintDash      dash;
    Locomotion::MovementStamina budget;
    budget.available = 100.0f;
    dash.Step(true, Locomotion::Mode::Swim, {0.0f, 1.0f}, 0.1f, budget);
    EXPECT_EQ(dash.Step(true, Locomotion::Mode::Swim, {0.0f, 1.0f}, 0.1f, budget), 0.0f);
    EXPECT_EQ(budget.spent, 0.0f);
}
