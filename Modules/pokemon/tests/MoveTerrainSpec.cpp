#include <gtest/gtest.h>
#include "systems/MoveTerrain.hpp"

#include <optional>

TEST(MoveTerrainSpec, FollowsWalkableFloorOnly)
{
    const fra::Vec3 forward {0, 0, 1};
    // Gentle ramp starting at z = 1.
    const auto ramp = [](const fra::Vec3 &p) -> std::optional<float> {
        return std::max(0.f, p.z - 1.f) * 0.25f;
    };
    EXPECT_NEAR(MoveTerrain::Follow(ramp, {0, 0.75f, 2}, {0, 0.75f, 3}), 0.25f, 1e-5f);
    EXPECT_NEAR(MoveTerrain::Follow(ramp, {0, 0.75f, 3}, {0, 0.75f, 2}), -0.25f, 1e-5f);

    const auto wall = [](const fra::Vec3 &p) -> std::optional<float> { return p.z > 1.f ? 3.f : 0.f; };
    EXPECT_EQ(MoveTerrain::Follow(wall, {0, 0.75f, 0.9f}, {0, 0.75f, 1.1f}), 0.f);

    const auto up = MoveTerrain::AimBeam(ramp, {}, forward, 8.f);
    EXPECT_GT(up.y, 0.f);
    // The beam, fired 0.6 above the feet, never dips under the ramp.
    for(float z = 1.f; z <= 8.f; z += 0.5f)
        EXPECT_GT(0.6f + up.y / up.z * z, *ramp({0, 0, z}));
    EXPECT_NEAR(MoveTerrain::AimBeam(wall, {}, forward, 8.f).y, 0.f, 1e-5f);
}
