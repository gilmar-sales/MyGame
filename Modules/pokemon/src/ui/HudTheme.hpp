#pragma once

#include <Freya/Core/UiStyle.hpp>
#include <string_view>

#include <algorithm>

/// Colours and thresholds shared by the trainer panel, the party list and the field panel.
namespace HudTheme
{
    // Ink outlines and warm paper faces echo the battle menu.
    inline constexpr glm::vec4 kInk    {0.075f, 0.13f, 0.21f, 1.f};
    inline constexpr glm::vec4 kPanel  {0.13f, 0.22f, 0.32f, 0.97f};
    inline constexpr glm::vec4 kPaper  {1.f, 0.98f, 0.88f, 1.f};
    inline constexpr glm::vec4 kWhite  {1.f};
    inline constexpr glm::vec4 kMuted  {0.74f, 0.84f, 0.9f, 1.f};
    inline constexpr glm::vec4 kGold   {1.f, 0.81f, 0.24f, 1.f};
    inline constexpr glm::vec4 kBlue   {0.25f, 0.78f, 1.f, 1.f};
    inline constexpr glm::vec4 kGreen  {0.19f, 0.86f, 0.54f, 1.f};
    inline constexpr glm::vec4 kYellow {1.f, 0.76f, 0.12f, 1.f};
    inline constexpr glm::vec4 kRed    {1.f, 0.31f, 0.32f, 1.f};
    inline constexpr glm::vec4 kGrey   {0.42f, 0.49f, 0.54f, 1.f};
    inline constexpr glm::vec4 kFaintedTint {0.52f, 0.55f, 0.61f, 1.f};

    inline void Card(fra::UiDraw &draw, fra::UiRect rect, glm::vec4 face, glm::vec4 edge)
    {
        draw.Shadow(rect, 16.f, 6.f, {0.f, 0.f, 0.f, .42f}, {0.f, 4.f});
        draw.Rect(rect, face, 16.f, 3.f, edge);
    }

    // Fit one line, clipping unusually long nicknames at the column boundary.
    inline void Text(fra::UiDraw &draw, const fra::UiStyle &style, fra::UiRect box,
                     std::string_view label, float size, glm::vec4 color)
    {
        if(!style.font || label.empty()) return;
        while(size > 14.f && fra::UiDraw::MeasureLines(label, *style.font, size, box.w) > 1)
            size -= 1.f;
        draw.PushClip(box);
        draw.Text({box.x, box.y, 0.f, box.h}, label, *style.font, size, color);
        draw.PopClip();
    }

    inline void Meter(fra::UiDraw &draw, fra::UiRect rect, float fill, glm::vec4 color)
    {
        draw.Rect(rect, kInk, rect.h / 2.f);
        const float width = (rect.w - 6.f) * std::clamp(fill, 0.f, 1.f);
        if(width <= 0.f) return;
        const float radius = std::min(width, rect.h - 6.f) / 2.f;
        draw.Fill({rect.x + 3.f, rect.y + 3.f, width, rect.h - 6.f},
                  {glm::mix(color, kWhite, .32f), color, fra::UiGradient::Vertical, radius});
    }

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
