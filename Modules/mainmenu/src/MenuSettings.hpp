#pragma once

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <string>
#include <string_view>

/// What the options screen edits, plus its on-disk form (one `key=value` per line).
struct MenuSettings
{
    /// Quality levels, ordered for the UI (the engine enums put Off last).
    enum Level : int
    {
        Off = 0,
        Low,
        Medium,
        High,
        Ultra,
    };

    struct Resolution
    {
        int width;
        int height;
    };

    static constexpr std::array<Resolution, 5> kResolutions {
        {{1280, 720}, {1366, 768}, {1600, 900}, {1920, 1080}, {2560, 1440}}};

    static constexpr float kMinDrawDistance = 50.f;
    static constexpr float kMaxDrawDistance = 2000.f;
    static constexpr float kMinSensitivity  = 0.25f;
    static constexpr float kMaxSensitivity  = 3.f;

    bool  fullscreen   = false;
    int   width        = 1280;
    int   height       = 720;
    bool  vsync        = true;
    int   shadows      = High;
    int   ssao         = High;
    int   bloom        = High;
    bool  fxaa         = false;
    float drawDistance = 1000.f;
    float masterVolume = 1.f;
    float sfxVolume    = 1.f;
    float sensitivity  = 1.f;
    bool  invertY      = false;

    bool operator==(const MenuSettings &) const = default;

    /// Fog and sky fade that follow the draw distance, so geometry dissolves into the sky
    /// before the far plane cuts it.
    struct Haze
    {
        float fogStart;
        float fogDensity;
        float skyFadeStart;
        float skyFadeEnd;
    };

    [[nodiscard]] Haze DistanceHaze() const
    {
        const float start = drawDistance * 0.35f;
        const float end   = drawDistance * 0.95f;
        // One optical depth over the fogged range, whatever its length.
        return {start, 1.f / (end - start), drawDistance * 0.6f, end};
    }

    /// Index of the listed resolution closest in area to the current one.
    [[nodiscard]] int ResolutionIndex() const
    {
        int  best     = 0;
        long bestDiff = -1;
        for(int i = 0; i < static_cast<int>(kResolutions.size()); ++i)
        {
            const long diff = std::abs(static_cast<long>(kResolutions[i].width) * kResolutions[i].height -
                                       static_cast<long>(width) * height);
            if(bestDiff < 0 || diff < bestDiff)
            {
                best     = i;
                bestDiff = diff;
            }
        }
        return best;
    }

    /// Sets the graphics fields from an overall preset (Low..Ultra). Screen, audio and controls stay.
    void ApplyPreset(int level)
    {
        level   = std::clamp<int>(level, Low, Ultra);
        shadows = level;
        ssao    = level - 1; // Low turns ambient occlusion off.
        bloom   = level - 1;
        if(level >= High)
        {
            ssao = bloom = level;
        }
        fxaa = level <= Medium;
        constexpr std::array<float, 4> kDistance {300.f, 600.f, 1000.f, 1500.f};
        drawDistance = kDistance[level - Low];
    }

    /// The preset matching the graphics fields, or 0 when they were customised.
    [[nodiscard]] int Preset() const
    {
        for(int level = Low; level <= Ultra; ++level)
        {
            MenuSettings candidate = *this;
            candidate.ApplyPreset(level);
            if(candidate == *this)
            {
                return level;
            }
        }
        return 0;
    }

    [[nodiscard]] std::string Serialize() const
    {
        std::string out;
        auto add = [&out](std::string_view key, auto value) {
            char       buffer[32];
            const auto end = std::to_chars(buffer, buffer + sizeof(buffer), value).ptr;
            out.append(key).append("=").append(buffer, end).append("\n");
        };
        add("fullscreen", int {fullscreen});
        add("width", width);
        add("height", height);
        add("vsync", int {vsync});
        add("shadows", shadows);
        add("ssao", ssao);
        add("bloom", bloom);
        add("fxaa", int {fxaa});
        add("drawDistance", drawDistance);
        add("masterVolume", masterVolume);
        add("sfxVolume", sfxVolume);
        add("sensitivity", sensitivity);
        add("invertY", int {invertY});
        return out;
    }

    /// Overlays @p text on the current values. Unknown keys and bad values are ignored and
    /// out-of-range numbers are clamped, so a hand-edited file cannot break the game.
    void Parse(std::string_view text)
    {
        while(!text.empty())
        {
            const auto             newline = text.find('\n');
            const std::string_view line    = text.substr(0, newline);
            text.remove_prefix(newline == std::string_view::npos ? text.size() : newline + 1);

            const auto equals = line.find('=');
            if(equals == std::string_view::npos)
            {
                continue;
            }
            const auto key = line.substr(0, equals);
            float      value {};
            const auto [ptr, error] =
                std::from_chars(line.data() + equals + 1, line.data() + line.size(), value);
            if(error != std::errc {} || !std::isfinite(value))
            {
                continue;
            }

            auto level = [value] { return static_cast<int>(std::clamp(value, 0.f, 4.f)); };
            if(key == "fullscreen") fullscreen = value != 0.f;
            else if(key == "width") width = static_cast<int>(std::clamp(value, 640.f, 7680.f));
            else if(key == "height") height = static_cast<int>(std::clamp(value, 360.f, 4320.f));
            else if(key == "vsync") vsync = value != 0.f;
            else if(key == "shadows") shadows = level();
            else if(key == "ssao") ssao = level();
            else if(key == "bloom") bloom = level();
            else if(key == "fxaa") fxaa = value != 0.f;
            else if(key == "drawDistance")
                drawDistance = std::clamp(value, kMinDrawDistance, kMaxDrawDistance);
            else if(key == "masterVolume") masterVolume = std::clamp(value, 0.f, 1.f);
            else if(key == "sfxVolume") sfxVolume = std::clamp(value, 0.f, 1.f);
            else if(key == "sensitivity")
                sensitivity = std::clamp(value, kMinSensitivity, kMaxSensitivity);
            else if(key == "invertY") invertY = value != 0.f;
        }
    }
};
