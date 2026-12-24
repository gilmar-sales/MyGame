#include <gtest/gtest.h>
#include "systems/MoveCharge.hpp"
#include "systems/MoveTrajectory.hpp"

TEST(PidgeySpec, CatalogAndAttacks)
{
    std::string error;
    ASSERT_TRUE(LoadSpeciesCatalog(POKEMON_RESOURCES, &error)) << error;
    const auto *bird = FindSpecies("pidgey");
    ASSERT_NE(bird, nullptr);
    EXPECT_EQ(bird->primary, ElementType::Normal);
    EXPECT_EQ(bird->secondary, ElementType::Flying);
    EXPECT_TRUE(std::filesystem::exists(std::filesystem::path(POKEMON_RESOURCES) / bird->prefab));
    EXPECT_TRUE(std::filesystem::exists(std::filesystem::path(POKEMON_RESOURCES) / bird->model));
    const std::array<std::string, 4> moves {"peck", "sand_attack", "gust", "wing_attack"};
    ASSERT_EQ(bird->moves, moves);
    for(const auto &id : moves)
    {
        const auto *move = FindMove(id);
        ASSERT_NE(move, nullptr);
        EXPECT_NE(ClipFor("pidgey", ClipRoleForMove(move->category)), ClipFor("pidgey", ClipRole::Idle));
        if(id == "peck" || id == "wing_attack")
        {
            EXPECT_EQ(move->delivery, MoveDelivery::Melee);
            EXPECT_GT(move->lungeDistance, 0.f);
            continue;
        }
        EXPECT_EQ(move->projectileCount, 1);
        for(float charge : {0.f, 0.5f, 1.f})
        {
            const auto cast = MoveCharge::Apply(*move, charge);
            const auto end = MoveTrajectory::Flight(cast, {0, 0, 1}, cast.projectileLife);
            EXPECT_FLOAT_EQ(end.z, cast.range);
            EXPECT_FLOAT_EQ(end.y, 0.f);
        }
    }
    EXPECT_GT(FindMove("wing_attack")->chargeSpeed, 0.f);
    const auto &sand = *FindMove("sand_attack");
    EXPECT_EQ(sand.category, MoveCategory::Status);
    EXPECT_EQ(sand.inflict, StatusEffectKind::AccuracyDown);
    EXPECT_FLOAT_EQ(sand.inflictDuration, 5.f);
    EXPECT_FLOAT_EQ(sand.power, 0.f);
}
