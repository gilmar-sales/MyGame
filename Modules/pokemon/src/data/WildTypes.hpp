#pragma once

#include "components/PokemonComponents.hpp"
#include "data/ElementType.hpp"

#include <string>

namespace WildPersonality
{
    inline constexpr std::int64_t kAggressive = 0;
    inline constexpr std::int64_t kPeaceful   = 1;
    inline constexpr std::int64_t kSkittish   = 2;
    inline constexpr std::int64_t kCowardly   = 3;

    [[nodiscard]] inline constexpr bool IsValid(std::int64_t value)
    {
        return value >= kAggressive && value <= kCowardly;
    }

    [[nodiscard]] inline constexpr const char *Name(std::int64_t value)
    {
        switch(value)
        {
            case kAggressive: return "Aggressive";
            case kPeaceful: return "Peaceful";
            case kSkittish: return "Skittish";
            case kCowardly: return "Cowardly";
            default: return "Invalid";
        }
    }

    /// Case-insensitive enum name ("Aggressive", "peaceful", ...). False if unknown.
    [[nodiscard]] inline bool Parse(const std::string &name, std::int64_t &out)
    {
        std::string lower;
        for(const char c : name)
        {
            lower.push_back(static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c));
        }
        for(std::int64_t v = kAggressive; v <= kCowardly; ++v)
        {
            std::string candidate = Name(v);
            for(char &c : candidate)
            {
                c = static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
            }
            if(candidate == lower)
            {
                out = v;
                return true;
            }
        }
        return false;
    }
} // namespace WildPersonality

namespace WildAIState
{
    inline constexpr std::int64_t kPassive  = 0;
    inline constexpr std::int64_t kCombat   = 1;
    inline constexpr std::int64_t kFleeing  = 2;
    inline constexpr std::int64_t kFainted  = 3;
    /// Walking back into the territory; proximity cannot re-engage until it is reached.
    inline constexpr std::int64_t kReturning = 4;
} // namespace WildAIState

namespace PokemonTeamId
{
    inline constexpr std::int64_t kPlayer = 0;
    inline constexpr std::int64_t kWild   = 1;
} // namespace PokemonTeamId
