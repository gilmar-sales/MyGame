#include <gtest/gtest.h>
#include "data/PokemonCatalog.hpp"

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>

namespace
{
namespace fs = std::filesystem;

std::string ReadFile(const fs::path &path)
{
    std::ifstream in(path, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}
} // namespace

TEST(SpeciesCatalogSpec, EverySpeciesHasAssetsAndMoves)
{
    std::string error;
    ASSERT_TRUE(LoadSpeciesCatalog(POKEMON_RESOURCES, &error)) << error;
    ASSERT_EQ(SpeciesCatalogSize(), 22u);

    const fs::path resources(POKEMON_RESOURCES);
    for(std::size_t i = 0; i < SpeciesCatalogSize(); ++i)
    {
        const SpeciesDef *species = SpeciesAt(i);
        ASSERT_NE(species, nullptr);
        SCOPED_TRACE(species->id);

        ASSERT_FALSE(species->prefab.empty());
        ASSERT_FALSE(species->model.empty());
        const fs::path prefab = resources / species->prefab;
        EXPECT_TRUE(fs::exists(prefab)) << prefab.string();
        EXPECT_TRUE(fs::exists(resources / species->model)) << species->model;

        // Optional: every albedo the prefab names must exist ("albedo": null is skipped).
        const std::string_view key = "\"albedo\": \"";
        const std::string text = ReadFile(prefab);
        for(std::size_t at = text.find(key); at != std::string::npos; at = text.find(key, at + 1))
        {
            const std::size_t begin = at + key.size();
            const std::size_t end = text.find('"', begin);
            ASSERT_NE(end, std::string::npos);
            const std::string albedo = text.substr(begin, end - begin);
            EXPECT_TRUE(fs::exists(resources / albedo)) << albedo;
        }

        for(const std::string &moveId : species->moves)
        {
            ASSERT_FALSE(moveId.empty());
            EXPECT_NE(FindMove(moveId), nullptr) << moveId;
        }
    }
}

TEST(SpeciesCatalogSpec, MoveFxIdsResolve)
{
    std::string error;
    ASSERT_TRUE(LoadSpeciesCatalog(POKEMON_RESOURCES, &error)) << error;

    // MoveCatalogSize is declared inline in the header and has no usable out-of-line
    // definition for this test, so walk the table until MoveAt runs off the end.
    std::size_t count = 0;
    for(std::size_t i = 0;; ++i)
    {
        const MoveDef *move = MoveAt(i);
        if(move == nullptr)
        {
            break;
        }
        ++count;
        if(move->fxId.empty())
        {
            continue;
        }
        SCOPED_TRACE(std::string(move->id));
        EXPECT_TRUE(move->fxId == "orb" || FindMove(move->fxId) != nullptr)
            << "fxId '" << std::string(move->fxId) << "' resolves to no move";
    }
    EXPECT_GT(count, 0u);
}
