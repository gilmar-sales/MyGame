#include <gtest/gtest.h>
#include "systems/MoveCharge.hpp"
#include "systems/MoveTrajectory.hpp"

#include <cmath>

TEST(MoveChargeSpec, Behaviour)
{
    MoveDef base {};
    base.power = 40.f;
    base.range = 8.f;
    base.lungeDistance = 2.5f;
    base.chargeSpeed = 10.f;
    base.projectileSpeed = 12.f;
    base.projectileLife = 1.f;
    base.statusDps = 3.f;
    base.inflictIntensity = 2.f;

    const auto ai = MoveCharge::Apply(base, MoveCharge::kCatalogCast);
    EXPECT_TRUE(ai.power == base.power && ai.range == base.range);
    EXPECT_TRUE(ai.projectileSpeed == base.projectileSpeed);
    const auto tap = MoveCharge::Apply(base, 0.f);
    EXPECT_TRUE(std::abs(tap.power - 24.f) < 1e-4f && tap.range == 4.f);
    EXPECT_TRUE(tap.lungeDistance == 1.25f && tap.chargeSpeed == 5.f);
    EXPECT_TRUE(std::abs(tap.statusDps - 1.8f) < 1e-4f && std::abs(tap.inflictIntensity - 1.2f) < 1e-4f);
    EXPECT_TRUE(MoveTrajectory::Flight(tap, {1, 0, 0}, tap.projectileLife).x == 6.f);
    float charge = 0.f;
    for(int i = 0; i < 45; ++i)
        charge = MoveCharge::Advance(charge, 1.f / 60.f);
    const auto half = MoveCharge::Apply(base, charge);
    EXPECT_TRUE(std::abs(half.power - 42.f) < 1e-4f);
    EXPECT_TRUE(std::abs(half.range - 8.f) < 1e-4f);
    for(int i = 0; i < 45; ++i)
        charge = MoveCharge::Advance(charge, 1.f / 60.f);
    EXPECT_TRUE(charge == 1.f);
    EXPECT_TRUE(MoveCharge::Advance(charge, 120.f) == 1.f);
    const auto full = MoveCharge::Apply(base, 10.f);
    EXPECT_TRUE(full.power == 60.f && full.range == 12.f);
    EXPECT_TRUE(full.lungeDistance == 3.75f && full.chargeSpeed == 15.f);
    EXPECT_TRUE(full.statusDps == 4.5f && full.inflictIntensity == 3.f);
    EXPECT_TRUE(full.cooldown == base.cooldown && full.stamina == base.stamina);
    EXPECT_TRUE(base.power == 40.f && base.range == 8.f);
    const auto offset = MoveTrajectory::Flight(full, {1, 0, 0}, full.projectileLife);
    EXPECT_TRUE(offset.x == 18.f);
}

TEST(MoveChargeSpec, AimWaitsForConfirmOrCancel)
{
    MoveCharge::AimInput idle;
    for(bool &ready : idle.ready)
        ready = true;
    auto press = idle;
    press.pressed[0] = true;
    auto confirm = idle;
    confirm.confirm = true;
    auto cancel = idle;
    cancel.cancel = true;

    int slot = -1;
    float charge = 0.f;
    EXPECT_EQ(MoveCharge::StepAim(slot, charge, confirm, 0.1f), -1); // nothing to confirm
    EXPECT_EQ(MoveCharge::StepAim(slot, charge, press, 0.1f), -1);
    EXPECT_EQ(slot, 0);
    // Keeps charging with the button released and never casts by itself.
    EXPECT_EQ(MoveCharge::StepAim(slot, charge, idle, 10.f), -1);
    EXPECT_EQ(charge, 1.f);
    EXPECT_EQ(MoveCharge::StepAim(slot, charge, confirm, 0.1f), 0);

    auto both = confirm;
    both.cancel = true;
    EXPECT_EQ(MoveCharge::StepAim(slot, charge, both, 0.1f), -1); // cancel wins
    EXPECT_EQ(slot, -1);
    EXPECT_EQ(charge, 0.f);

    MoveCharge::StepAim(slot, charge, press, 0.1f);
    MoveCharge::StepAim(slot, charge, idle, 0.5f);
    auto other = idle;
    other.pressed[2] = true;
    EXPECT_EQ(MoveCharge::StepAim(slot, charge, other, 0.1f), -1);
    EXPECT_EQ(slot, 2);
    EXPECT_EQ(charge, 0.f);
    EXPECT_EQ(MoveCharge::StepAim(slot, charge, other, 0.1f), 2); // same button confirms

    auto unready = confirm;
    unready.ready[2] = false;
    EXPECT_EQ(MoveCharge::StepAim(slot, charge, unready, 0.1f), -1);
    EXPECT_EQ(slot, -1);
}
