#include "data/PokemonPrefabs.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>
#include <string>
#include <unordered_map>

namespace PokemonPrefabs
{
    namespace
    {
        constexpr const char *kConfigRelative = "Config/pokemon.json";

        /// key -> Resources-relative prefab path, filled once by LoadTable().
        std::unordered_map<std::string, std::string> &Table()
        {
            static std::unordered_map<std::string, std::string> table;
            return table;
        }

        /// Flat scan for `"key": "value"` string pairs. Only string-valued members are
        /// collected, so nesting such as `"prefabs": { ... }` is flattened by design. Keep
        /// the file to that shape (no escapes needed for paths).
        void LoadTable(const fg::AssetRegistry &assets)
        {
            static bool loaded = false;
            if(loaded)
            {
                return;
            }
            loaded = true;

            const std::filesystem::path file = assets.ResourcesRoot() / kConfigRelative;
            std::ifstream in(file, std::ios::binary);
            if(!in)
            {
                std::fprintf(stderr, "[pokemon] missing prefab config: %s\n", file.string().c_str());
                return;
            }
            std::stringstream buf;
            buf << in.rdbuf();
            const std::string text = buf.str();

            static const std::regex kPair(R"rx("([^"\\]+)"\s*:\s*"([^"\\]*)")rx");
            for(auto it = std::sregex_iterator(text.begin(), text.end(), kPair);
                it != std::sregex_iterator(); ++it)
            {
                Table()[(*it)[1].str()] = (*it)[2].str();
            }
        }
    } // namespace

    std::string_view Get(const fg::AssetRegistry &assets, std::string_view key)
    {
        LoadTable(assets);
        const auto &table = Table();
        const auto it = table.find(std::string(key));
        if(it == table.end())
        {
            std::fprintf(stderr, "[pokemon] no prefab entry for '%.*s' in %s\n",
                         static_cast<int>(key.size()), key.data(), kConfigRelative);
            return {};
        }
        return it->second;
    }
} // namespace PokemonPrefabs
