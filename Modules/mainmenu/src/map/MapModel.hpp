#pragma once

#include <Freya/Math/Math.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

/// Map logic without any engine dependency: projection, pins, filters, exploration and their
/// on-disk form. World X points east and world Z points south.
namespace map
{
    enum class PinType : std::uint8_t
    {
        Flag,
        Star,
        Danger,
        Item,
        Pokemon,
        Count,
    };

    enum class Category : std::uint8_t
    {
        Place,
        Building,
        Healing,
        Wild,
        Item,
        Pin,
        Count,
    };

    struct Pin
    {
        PinType type = PinType::Flag;
        float   x    = 0.f;
        float   z    = 0.f;
        bool    operator==(const Pin &) const = default;
    };

    /// The destination the player follows: one of the pins, or a place of the world.
    struct Waypoint
    {
        bool        active = false;
        float       x      = 0.f;
        float       z      = 0.f;
        int         pin    = -1; ///< Index into the pins, -1 for a place
        std::string label;
    };

    struct Projection
    {
        fra::Vec2 world {0.f, 0.f};  ///< XZ shown at the centre
        fra::Vec2 screen {0.f, 0.f}; ///< Centre on screen
        float     pixelsPerMeter = 1.f;
        float     angle          = 0.f; ///< Clockwise on screen, radians

        [[nodiscard]] fra::Vec2 ToScreen(fra::Vec2 point) const
        {
            const fra::Vec2 d = (point - world) * pixelsPerMeter;
            const float     c = std::cos(angle), s = std::sin(angle);
            return screen + fra::Vec2 {c * d.x - s * d.y, s * d.x + c * d.y};
        }

        [[nodiscard]] fra::Vec2 ToWorld(fra::Vec2 point) const
        {
            const fra::Vec2 d = point - screen;
            const float     c = std::cos(angle), s = std::sin(angle);
            return world + fra::Vec2 {c * d.x + s * d.y, -s * d.x + c * d.y} / pixelsPerMeter;
        }

        /// Changes the scale keeping the world point under @p anchor in place.
        void ZoomAt(fra::Vec2 anchor, float newPixelsPerMeter)
        {
            const fra::Vec2 before = ToWorld(anchor);
            pixelsPerMeter         = newPixelsPerMeter;
            world += before - ToWorld(anchor);
        }
    };

    /// Rotation that puts the world XZ direction @p forward at the top of the screen.
    [[nodiscard]] inline float HeadingUpAngle(fra::Vec2 forward)
    {
        return -1.57079632679f - std::atan2(forward.y, forward.x);
    }

    /// Keeps @p point within @p radius of @p center. Second value: it was outside.
    [[nodiscard]] inline std::pair<fra::Vec2, bool> ClampToCircle(fra::Vec2 center, fra::Vec2 point,
                                                                  float radius)
    {
        const fra::Vec2 d      = point - center;
        const float     length = std::sqrt(d.x * d.x + d.y * d.y);
        if(length <= radius)
        {
            return {point, false};
        }
        return {center + d * (radius / length), true};
    }

    /// A round 1-2-5 distance close to @p meters, for the scale bar.
    [[nodiscard]] inline float NiceDistance(float meters)
    {
        const float base = std::pow(10.f, std::floor(std::log10(std::max(meters, 1.f))));
        const float n    = meters / base;
        return base * (n >= 5.f ? 5.f : n >= 2.f ? 2.f : 1.f);
    }

    [[nodiscard]] inline std::string FormatDistance(float meters)
    {
        if(meters < 1000.f)
        {
            return std::to_string(static_cast<int>(std::lround(meters))) + " m";
        }
        const int tenths = static_cast<int>(std::lround(meters / 100.f));
        return std::to_string(tenths / 10) + "," + std::to_string(tenths % 10) + " km";
    }

    /// Ground the player has been near, as a set of square world cells.
    class Exploration
    {
      public:
        static constexpr float kCell   = 12.f;
        static constexpr float kRadius = 48.f;

        /// Uncovers the disc around a point. True when something new appeared.
        bool Reveal(float x, float z, float radius = kRadius)
        {
            bool      changed = false;
            const int reach   = static_cast<int>(std::ceil(radius / kCell));
            const int cx = Index(x), cz = Index(z);
            for(int j = cz - reach; j <= cz + reach; ++j)
            {
                for(int i = cx - reach; i <= cx + reach; ++i)
                {
                    const float dx = (i + .5f) * kCell - x, dz = (j + .5f) * kCell - z;
                    if(dx * dx + dz * dz <= radius * radius)
                    {
                        changed |= mCells.insert({j, i}).second;
                    }
                }
            }
            return changed;
        }

        [[nodiscard]] bool Seen(float x, float z) const
        {
            return mCells.contains({Index(z), Index(x)});
        }

        [[nodiscard]] std::size_t Size() const { return mCells.size(); }
        void                      Clear() { mCells.clear(); }

        /// (row, first column, last column) of every contiguous run.
        template <typename Function>
        void ForEachRun(Function &&function) const
        {
            for(auto it = mCells.begin(); it != mCells.end();)
            {
                const auto [row, first] = *it;
                int last                = first;
                for(++it; it != mCells.end() && it->first == row && it->second == last + 1; ++it)
                {
                    ++last;
                }
                function(row, first, last);
            }
        }

        void AddRun(int row, int first, int last)
        {
            // Bounded so a hand-edited file cannot exhaust memory.
            for(int i = first; i <= std::min(last, first + 2000) && mCells.size() < 200000; ++i)
            {
                mCells.insert({row, i});
            }
        }

      private:
        static int Index(float value) { return static_cast<int>(std::floor(value / kCell)); }

        std::set<std::pair<int, int>> mCells; ///< (row, column)
    };

    /// Everything the player chose about the map, saved between sessions.
    struct MapState
    {
        static constexpr std::size_t kMaxPins  = 50;
        static constexpr int         kSteps    = 3;
        static constexpr unsigned    kAllShown = (1u << static_cast<unsigned>(Category::Count)) - 1;

        std::vector<Pin> pins;
        Waypoint         waypoint;
        Exploration      explored;
        bool             visible = true;
        bool             northUp = false;
        bool             fog     = false;
        int              zoom    = 1; ///< Minimap range step
        int              size    = 1; ///< Minimap diameter step
        int              opacity = 2;
        unsigned         filters = kAllShown;

        [[nodiscard]] bool Shows(Category category) const
        {
            return filters & (1u << static_cast<unsigned>(category));
        }
        void Toggle(Category category) { filters ^= 1u << static_cast<unsigned>(category); }

        /// Metres from the centre of the minimap to its rim.
        [[nodiscard]] float MinimapRange() const
        {
            return zoom == 0 ? 35.f : zoom == 1 ? 70.f : 140.f;
        }
        [[nodiscard]] float MinimapDiameter() const
        {
            return size == 0 ? 170.f : size == 1 ? 220.f : 280.f;
        }
        [[nodiscard]] float MinimapOpacity() const
        {
            return opacity == 0 ? .6f : opacity == 1 ? .8f : 1.f;
        }

        bool AddPin(Pin pin)
        {
            if(pins.size() >= kMaxPins)
            {
                return false;
            }
            pins.push_back(pin);
            return true;
        }

        void RemovePin(int index)
        {
            if(index < 0 || index >= static_cast<int>(pins.size()))
            {
                return;
            }
            pins.erase(pins.begin() + index);
            if(waypoint.pin == index)
            {
                waypoint = {};
            }
            else if(waypoint.pin > index)
            {
                --waypoint.pin;
            }
        }

        void Follow(float x, float z, std::string label, int pin = -1)
        {
            waypoint = {true, x, z, pin, std::move(label)};
        }

        /// Stops following once the player is there. The pin itself stays.
        bool Arrive(float x, float z, float radius = 6.f)
        {
            const float dx = waypoint.x - x, dz = waypoint.z - z;
            if(!waypoint.active || dx * dx + dz * dz > radius * radius)
            {
                return false;
            }
            waypoint = {};
            return true;
        }

        [[nodiscard]] std::string Serialize() const
        {
            std::string out;
            auto number = [](auto value) {
                char       buffer[32];
                const auto end = std::to_chars(buffer, buffer + sizeof(buffer), value).ptr;
                return std::string(buffer, end);
            };
            auto add = [&](std::string_view key, std::string_view value) {
                out.append(key).append("=").append(value).append("\n");
            };
            add("visible", number(int {visible}));
            add("northUp", number(int {northUp}));
            add("fog", number(int {fog}));
            add("zoom", number(zoom));
            add("size", number(size));
            add("opacity", number(opacity));
            add("filters", number(filters));
            for(const Pin &pin : pins)
            {
                add("pin", number(static_cast<int>(pin.type)) + "," + number(pin.x) + "," +
                               number(pin.z));
            }
            if(waypoint.active)
            {
                // The label goes last: it is free text.
                add("waypoint", number(waypoint.x) + "," + number(waypoint.z) + "," +
                                    number(waypoint.pin) + "," + waypoint.label);
            }
            explored.ForEachRun([&](int row, int first, int last) {
                add("seen", number(row) + "," + number(first) + "," + number(last));
            });
            return out;
        }

        /// Replaces the state. Unknown keys and malformed lines are ignored.
        void Parse(std::string_view text)
        {
            *this = {};
            while(!text.empty())
            {
                const auto       newline = text.find('\n');
                std::string_view line    = text.substr(0, newline);
                text.remove_prefix(newline == std::string_view::npos ? text.size() : newline + 1);
                const auto equals = line.find('=');
                if(equals == std::string_view::npos)
                {
                    continue;
                }
                const auto key = line.substr(0, equals);
                line.remove_prefix(equals + 1);

                auto next = [&line](float &value) {
                    const auto [ptr, error] =
                        std::from_chars(line.data(), line.data() + line.size(), value);
                    if(error != std::errc {} || !std::isfinite(value) || std::abs(value) > 1e7f)
                    {
                        return false;
                    }
                    line.remove_prefix(static_cast<std::size_t>(ptr - line.data()));
                    if(line.starts_with(','))
                    {
                        line.remove_prefix(1);
                    }
                    return true;
                };
                float a = 0.f, b = 0.f, c = 0.f;
                if(!next(a))
                {
                    continue;
                }
                const int  whole = static_cast<int>(a);
                const auto step  = [whole] { return std::clamp(whole, 0, kSteps - 1); };
                if(key == "visible") visible = whole != 0;
                else if(key == "northUp") northUp = whole != 0;
                else if(key == "fog") fog = whole != 0;
                else if(key == "zoom") zoom = step();
                else if(key == "size") size = step();
                else if(key == "opacity") opacity = step();
                else if(key == "filters") filters = static_cast<unsigned>(whole) & kAllShown;
                else if(key == "pin")
                {
                    if(next(b) && next(c) && whole >= 0 && whole < static_cast<int>(PinType::Count))
                    {
                        AddPin({static_cast<PinType>(whole), b, c});
                    }
                }
                else if(key == "waypoint")
                {
                    if(next(b) && next(c))
                    {
                        const int pin = static_cast<int>(c);
                        Follow(a, b, std::string(line),
                               pin >= 0 && pin < static_cast<int>(pins.size()) ? pin : -1);
                    }
                }
                else if(key == "seen")
                {
                    if(next(b) && next(c))
                    {
                        explored.AddRun(whole, static_cast<int>(b), static_cast<int>(c));
                    }
                }
            }
        }
    };
} // namespace map
