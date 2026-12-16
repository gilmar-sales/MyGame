// Standalone test. Include Modules/pokemon/src and the SDK GLM headers.
#include "systems/MoveCharge.hpp"
#include "systems/MoveTrajectory.hpp"

#include <cassert>
#include <cmath>

int main()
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
    assert(ai.power == base.power && ai.range == base.range);
    assert(ai.projectileSpeed == base.projectileSpeed);
    const auto tap = MoveCharge::Apply(base, 0.f);
    assert(tap.power == 20.f && tap.range == 4.f);
    assert(tap.lungeDistance == 1.25f && tap.chargeSpeed == 5.f);
    assert(tap.statusDps == 1.5f && tap.inflictIntensity == 1.f);
    assert(MoveTrajectory::Flight(tap, {1, 0, 0}, tap.projectileLife).x == 6.f);
    float charge = 0.f;
    for(int i = 0; i < 45; ++i)
        charge = MoveCharge::Advance(charge, 1.f / 60.f);
    const auto half = MoveCharge::Apply(base, charge);
    assert(std::abs(half.power - 50.f) < 1e-4f);
    assert(std::abs(half.range - 8.f) < 1e-4f);
    for(int i = 0; i < 45; ++i)
        charge = MoveCharge::Advance(charge, 1.f / 60.f);
    assert(charge == 1.f);
    assert(MoveCharge::Advance(charge, 120.f) == 1.f);
    const auto full = MoveCharge::Apply(base, 10.f);
    assert(full.power == 80.f && full.range == 12.f);
    assert(full.lungeDistance == 3.75f && full.chargeSpeed == 15.f);
    assert(full.statusDps == 6.f && full.inflictIntensity == 4.f);
    assert(full.cooldown == base.cooldown && full.stamina == base.stamina);
    assert(base.power == 40.f && base.range == 8.f);
    const auto offset = MoveTrajectory::Flight(full, {1, 0, 0}, full.projectileLife);
    assert(offset.x == 18.f);
}
