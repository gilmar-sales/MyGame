#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace portrait
{
    constexpr int Size = 192;

    // CPU only. Empty on failure, otherwise Size x Size tightly packed RGBA.
    std::vector<std::uint8_t> Render(const std::filesystem::path &root, const std::string &model,
                                     const std::string &prefab);
} // namespace portrait
