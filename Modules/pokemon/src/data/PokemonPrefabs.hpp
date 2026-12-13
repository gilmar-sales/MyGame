#pragma once

#include <Frigga/Asset/AssetRegistry.hpp>

#include <string_view>

namespace PokemonPrefabs
{
    /// Resources-relative prefab path for @p key, read from Resources/Config/pokemon.json
    /// ("prefabs" object). The file is parsed once on first use. Returns an empty view
    /// (and logs to stderr) if the file or key is missing.
    [[nodiscard]] std::string_view Get(const fg::AssetRegistry &assets, std::string_view key);
} // namespace PokemonPrefabs
