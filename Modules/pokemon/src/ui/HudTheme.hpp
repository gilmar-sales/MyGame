#pragma once

#include <glm/glm.hpp>

#include <algorithm>

/// Colours and thresholds shared by the trainer panel, the party list and the field panel.
namespace HudTheme
{
    inline const glm::vec4 kGold     {0.95f, 0.78f, 0.25f, 1.0f};
    inline const glm::vec4 kBlue     {0.35f, 0.62f, 1.00f, 1.0f};
    inline const glm::vec4 kGreen    {0.30f, 0.80f, 0.35f, 1.0f};
    inline const glm::vec4 kYellow   {0.95f, 0.80f, 0.25f, 1.0f};
    inline const glm::vec4 kRed      {0.90f, 0.25f, 0.22f, 1.0f};
    inline const glm::vec4 kGrey     {0.42f, 0.42f, 0.44f, 1.0f};
    inline const glm::vec4 kMuted    {0.70f, 0.72f, 0.76f, 1.0f};
    inline const glm::vec4 kPanel    {0.06f, 0.07f, 0.09f, 0.72f};
    inline const glm::vec4 kPanelOn  {0.12f, 0.14f, 0.20f, 0.85f};
    inline const glm::vec4 kWhite    {1.0f, 1.0f, 1.0f, 1.0f};
    /// Portraits of fainted Pokémon are drawn dimmed instead of greyscale.
    inline const glm::vec4 kFaintedTint {0.35f, 0.35f, 0.38f, 1.0f};

    /// Bar colour by remaining HP: >50% green, >20% yellow, >0% red, 0 grey.
    [[nodiscard]] inline glm::vec4 HealthColor(float fill01)
    {
        if(fill01 <= 0.0f)
        {
            return kGrey;
        }
        if(fill01 > 0.5f)
        {
            return kGreen;
        }
        if(fill01 > 0.2f)
        {
            return kYellow;
        }
        return kRed;
    }

    [[nodiscard]] inline float Fraction(float value, float max)
    {
        return max > 0.0f ? std::clamp(value / max, 0.0f, 1.0f) : 0.0f;
    }
} // namespace HudTheme
