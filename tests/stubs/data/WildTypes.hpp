#pragma once
// Test-only stand-in for Modules/pokemon/src/data/WildTypes.hpp, which pulls in the engine
// (C++26 reflection). Keep the constants in sync with the real header.
#include <cstdint>

namespace WildPersonality
{
    inline constexpr std::int64_t kAggressive = 0;
    inline constexpr std::int64_t kPeaceful   = 1;
    inline constexpr std::int64_t kSkittish   = 2;
    inline constexpr std::int64_t kCowardly   = 3;
} // namespace WildPersonality

namespace WildAIState
{
    inline constexpr std::int64_t kPassive   = 0;
    inline constexpr std::int64_t kCombat    = 1;
    inline constexpr std::int64_t kFleeing   = 2;
    inline constexpr std::int64_t kFainted   = 3;
    inline constexpr std::int64_t kReturning = 4;
} // namespace WildAIState
