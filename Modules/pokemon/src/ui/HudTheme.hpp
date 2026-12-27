#pragma once

#include <Freya/Asset/FontAtlas.hpp>
#include <Freya/Core/UiStyle.hpp>
#include <string_view>

#include <algorithm>

/// Look shared by the HUD and the menus: colours, surfaces and thresholds.
namespace HudTheme
{
    // Modern light surfaces: white fading into a soft grey, hairline borders, short shadows.
    inline constexpr fra::Vec4 kInk        {0.11f, 0.13f, 0.19f, 1.f};
    inline constexpr fra::Vec4 kMuted      {0.34f, 0.37f, 0.45f, 1.f};
    inline constexpr fra::Vec4 kSurface    {1.f, 1.f, 1.f, 1.f};
    inline constexpr fra::Vec4 kSurfaceEnd {0.85f, 0.87f, 0.91f, 1.f};
    inline constexpr fra::Vec4 kBorder     {0.66f, 0.69f, 0.76f, 1.f};
    inline constexpr fra::Vec4 kTrack      {0.76f, 0.79f, 0.84f, 1.f};
    inline constexpr fra::Vec4 kShadow     {0.04f, 0.06f, 0.12f, .20f};
    inline constexpr fra::Vec4 kWhite      {1.f};
    inline constexpr fra::Vec4 kAccent     {0.05f, 0.50f, 0.40f, 1.f};
    inline constexpr fra::Vec4 kAccentSoft {0.76f, 0.93f, 0.88f, 1.f};
    inline constexpr fra::Vec4 kGold       {1.f, 0.81f, 0.24f, 1.f};
    inline constexpr fra::Vec4 kBlue       {0.25f, 0.66f, 1.f, 1.f};
    inline constexpr fra::Vec4 kGreen      {0.19f, 0.86f, 0.54f, 1.f};
    inline constexpr fra::Vec4 kYellow     {1.f, 0.76f, 0.12f, 1.f};
    inline constexpr fra::Vec4 kRed        {1.f, 0.31f, 0.32f, 1.f};
    inline constexpr fra::Vec4 kGrey       {0.42f, 0.49f, 0.54f, 1.f};
    inline constexpr fra::Vec4 kFaintedTint {0.52f, 0.55f, 0.61f, 1.f};
    /// Dark rim of the round portraits and balls.
    inline constexpr fra::Vec4 kRim        {0.075f, 0.13f, 0.21f, 1.f};

    /// Outline in the glyph's own colour: keeps thin strokes from vanishing on light surfaces.
    inline constexpr float kTextWeight     = 0.6f;

    /// Rounded surface with a 1px border. @p face fades to @p end from top to bottom.
    inline void Surface(fra::UiDraw &draw, fra::UiRect rect, float rounding,
                        fra::Vec4 face = kSurface, fra::Vec4 end = kSurfaceEnd,
                        fra::Vec4 edge = kBorder, float border = 1.f)
    {
        draw.Rect(rect, edge, rounding);
        draw.Fill({rect.x + border, rect.y + border, rect.w - 2.f * border, rect.h - 2.f * border},
                  {face, end, fra::UiGradient::Vertical, std::max(0.f, rounding - border)});
    }

    /// Floating surface: the same, lifted by a small shadow.
    inline void Card(fra::UiDraw &draw, fra::UiRect rect, float rounding = 18.f)
    {
        draw.Shadow(rect, rounding, 8.f, kShadow, {0.f, 3.f});
        Surface(draw, rect, rounding);
    }

    // Fit one line, clipping unusually long nicknames at the column boundary.
    inline void Text(fra::UiDraw &draw, const fra::UiStyle &style, fra::UiRect box,
                     std::string_view label, float size, fra::Vec4 color)
    {
        if(!style.font || label.empty()) return;
        while(size > 14.f && fra::UiDraw::MeasureLines(label, *style.font, size, box.w) > 1)
            size -= 1.f;
        draw.PushClip(box);
        draw.Text({box.x, box.y, 0.f, box.h}, label, *style.font, size, color, 0.f, kTextWeight, color);
        draw.PopClip();
    }

    inline void Meter(fra::UiDraw &draw, fra::UiRect rect, float fill, fra::Vec4 color)
    {
        draw.Rect(rect, kTrack, rect.h / 2.f);
        const float width = (rect.w - 6.f) * std::clamp(fill, 0.f, 1.f);
        if(width <= 0.f) return;
        const float radius = std::min(width, rect.h - 6.f) / 2.f;
        draw.Fill({rect.x + 3.f, rect.y + 3.f, width, rect.h - 6.f},
                  {fra::Mix(color, kWhite, .32f), color, fra::UiGradient::Vertical, radius});
    }

    /// Width of one line of @p label at @p size.
    [[nodiscard]] inline float TextWidth(const fra::FontAtlas &font, std::string_view label, float size)
    {
        float width = 0.f;
        for(std::size_t i = 0; i < label.size();)
        {
            const auto lead = static_cast<unsigned char>(label[i]);
            const int  length = lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
            char32_t   code = length == 1 ? lead : lead & (0x7F >> length);
            for(int j = 1; j < length && i + j < label.size(); ++j)
                code = (code << 6) | (static_cast<unsigned char>(label[i + j]) & 0x3F);
            if(const auto *glyph = font.Find(code)) width += glyph->advance * size;
            i += length;
        }
        return width;
    }

    inline bool PaintWidget(const fra::UiPaintContext &p)
    {
        auto &draw = p.draw;
        const auto r = p.rect;
        if(p.widget == fra::UiWidget::Button)
        {
            const bool  primary = p.variant == "primary";
            const bool  hot = p.hovered || p.focused;
            const float rounding = std::min(14.f, r.h / 2.f);
            draw.Shadow(r, rounding, hot ? 8.f : 5.f, kShadow, {0.f, hot ? 3.f : 2.f});
            if(primary)
                Surface(draw, r, rounding, fra::Mix(kAccent, kWhite, hot ? .28f : .14f), kAccent, kAccent);
            else
                Surface(draw, r, rounding, kSurface, hot ? kAccentSoft : kSurfaceEnd,
                        hot ? kAccent : kBorder);
            if(const auto *font = p.style.font)
            {
                const float size = std::min(p.style.Var(fra::UiVar::FontSizeSmall), r.h * .6f);
                const auto *cap = font->Find(U'H');
                const float mid = cap ? (cap->planeTop + cap->planeBottom) * .5f : .5f;
                draw.Text({r.x + (r.w - TextWidth(*font, p.label, size)) / 2.f,
                           r.y + r.h / 2.f + (mid - 1.f) * size, 0.f, size},
                          p.label, *font, size, primary ? kWhite : kInk, 0.f, kTextWeight,
                          primary ? kWhite : kInk);
            }
            return true;
        }
        if(p.widget == fra::UiWidget::Slider)
        {
            const float knob = std::min(r.h, 20.f);
            const float x = r.x + p.progress * (r.w - knob);
            const float y = r.y + r.h / 2.f;
            draw.Rect({r.x, y - 3.f, r.w, 6.f}, kTrack, 3.f);
            draw.Rect({r.x, y - 3.f, x - r.x + knob / 2.f, 6.f}, kAccent, 3.f);
            draw.Shadow({x, y - knob / 2.f, knob, knob}, knob / 2.f, 5.f, kShadow, {0.f, 2.f});
            Surface(draw, {x, y - knob / 2.f, knob, knob}, knob / 2.f, kSurface, kSurfaceEnd,
                    p.hovered ? kAccent : kBorder);
            return true;
        }
        return false;
    }

    /// Light theme for the stock Freya widgets. The caller restores the previous style.
    inline void ApplyWidgetTheme(fra::UiStyle &style)
    {
        const auto color = [&style](fra::UiCol slot, fra::Vec4 value) { style.Color(slot) = value; };
        color(fra::UiCol::Button, kSurface);
        color(fra::UiCol::ButtonHovered, kAccentSoft);
        color(fra::UiCol::ButtonActive, kSurfaceEnd);
        color(fra::UiCol::FrameBg, kSurface);
        color(fra::UiCol::PanelBg, kSurface);
        color(fra::UiCol::Border, kBorder);
        color(fra::UiCol::Text, kInk);
        color(fra::UiCol::TextDisabled, kMuted);
        color(fra::UiCol::TextOutline, {0.f, 0.f, 0.f, 0.f});
        color(fra::UiCol::SliderGrab, kAccent);
        color(fra::UiCol::CheckMark, kAccent);
        color(fra::UiCol::ListSelected, kAccentSoft);
        color(fra::UiCol::FocusRing, kAccent);
        style.Var(fra::UiVar::Rounding) = 10.f;
        style.painter = PaintWidget;
    }

    /// Bar colour by remaining HP: >50% green, >20% yellow, >0% red, 0 grey.
    [[nodiscard]] inline fra::Vec4 HealthColor(float fill01)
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
