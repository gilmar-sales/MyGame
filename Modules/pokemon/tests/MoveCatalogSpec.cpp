#include <gtest/gtest.h>
#include "data/PokemonCatalog.hpp"

#include <set>
#include <string>

TEST(MoveCatalogSpec, CountsEveryMoveOnce)
{
    std::set<std::string> ids;
    std::size_t count = 0;
    while(const MoveDef *move = MoveAt(count))
    {
        ids.insert(std::string(move->id));
        EXPECT_FALSE(move->description.empty()) << move->id;
        ++count;
    }
    EXPECT_EQ(count, 39u);
    EXPECT_EQ(ids.size(), count);
}

TEST(MoveCatalogSpec, OrbProjectilesReachTheirRange)
{
    std::size_t count = 0;
    while(const MoveDef *move = MoveAt(count++))
    {
        if(move->projectileStyle != ProjectileStyle::Orb)
        {
            continue;
        }
        // Life is range / speed rounded up, so a full-speed orb covers the advertised range.
        EXPECT_GT(move->projectileLife, 0.0f) << move->id;
        EXPECT_GE(move->projectileLife * move->projectileSpeed, move->range - 1e-3f) << move->id;
        EXPECT_EQ(FxId(move->id), "orb") << move->id;
    }
}
