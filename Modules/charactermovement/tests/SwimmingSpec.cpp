#include "components/Locomotion.hpp"
#include "components/SprintDash.hpp"
#include "components/Swimming.hpp"

#include <gtest/gtest.h>

using namespace Swimming;

TEST(SwimmingSpec, EnterAndExitHaveHysteresis)
{
    const Profile p = kTrainer;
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

TEST(SwimmingSpec, JumpingOutDoesNotReenterWhileRising)
{
    EXPECT_FALSE(Update(false, 2.0f, false, 5.0f, kTrainer));
    EXPECT_TRUE(Update(false, 2.0f, false, -1.0f, kTrainer));
    EXPECT_FALSE(Update(true, 0.0f, false, 0.0f, kTrainer)); // clear of the water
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
