// Standalone test, include Modules/pokemon/src and the SDK's GLM headers.
#include "systems/MoveTrajectory.hpp"
#include "systems/MoveCharge.hpp"

#include <cassert>
#include <cmath>

int main()
{
    using namespace MoveTrajectory;
    const glm::vec3 forward {0, 0, -1};
    const auto start = Spawn({1, 0, 2}, forward);
    assert(glm::distance(start, glm::vec3{1, 0.75f, 1.45f}) < 1e-5f);

    MoveDef move {};
    move.projectileStyle = ProjectileStyle::Bubble;
    move.projectileSpeed = 10;
    move.projectileSpread = 0.1745f;
    const auto left = LaneDirection(move, forward, -1);
    const auto right = LaneDirection(move, forward, 1);
    assert(left.x * right.x < 0 && std::abs(left.x + right.x) < 1e-6f);
    assert(glm::length(BubbleOffset(forward, 0)) == 0);
    assert(glm::distance(Flight(move, forward, 0.9f), forward * 9.f) < 1e-5f);

    move.projectileStyle = ProjectileStyle::Ember;
    move.projectileSpeed = 11;
    // Compare the guide to the fixed-step projectile simulation.
    const float dt = 1.f / 60;
    float vy = kEmberLift;
    glm::vec3 position {};
    for(int tick = 1; tick <= 45; ++tick)
    {
        position += forward * move.projectileSpeed * dt;
        position.y += (vy - 0.5f * kGravity * dt) * dt;
        vy -= kGravity * dt;
        assert(glm::distance(position, Flight(move, forward, tick * dt)) < 1e-5f);
    }

    move.projectileStyle = ProjectileStyle::Seed;
    move.projectileSpeed = 9.f;
    move.projectileRadius = 0.28f;
    move.projectileLife = 1.4f;
    move.range = 9.f;
    for(float charge : {0.f, 0.5f, 1.f})
    {
        const auto seed = MoveCharge::Apply(move, charge);
        const auto launch = Spawn({}, forward);
        const float landing = (seed.range - kSpawnForward) / seed.projectileSpeed;
        assert(landing < seed.projectileLife);
        assert(Flight(seed, forward, landing * 0.5f).y > 0.f);
        const auto end = launch + Flight(seed, forward, landing);
        assert(std::abs(end.y - seed.projectileRadius) < 1e-5f);
        assert(std::abs(end.z + seed.range) < 1e-5f);

        vy = LaunchLift(seed);
        position = {};
        for(int tick = 1; tick * dt <= landing; ++tick)
        {
            position += forward * seed.projectileSpeed * dt;
            position.y += (vy - 0.5f * kGravity * dt) * dt;
            vy -= kGravity * dt;
            assert(glm::distance(position, Flight(seed, forward, tick * dt)) < 2e-5f);
        }
        assert(vy < 0.f);
    }
}
