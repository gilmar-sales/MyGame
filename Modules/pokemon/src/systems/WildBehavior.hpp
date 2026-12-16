#pragma once

// Pure decision helpers for wild Pokémon (no registry / physics access), so they can be
// exercised with fixed inputs. WildAISystem owns the side effects.

#include "data/WildTypes.hpp"

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace WildBehavior
{
    // --- Tunables (starting values from plans/ia-selvagens.md; validate in game) ---
    /// Leaving the alert needs this multiple of the entry radius (hysteresis).
    inline constexpr float kExitAlertFactor = 1.3f;
    inline constexpr float kProgressWindow  = 0.8f;
    inline constexpr float kProgressMinimum = 0.15f;
    inline constexpr float kBodyRadius      = 0.5f;

    [[nodiscard]] inline float LoseContactSeconds(std::int64_t personality)
    {
        switch(personality)
        {
            case WildPersonality::kAggressive: return 3.0f; // searches a little longer
            case WildPersonality::kPeaceful: return 1.0f;   // gives up early
            default: return 2.0f;
        }
    }

    /// How far past the territory edge (in alert radii) a chase may go.
    [[nodiscard]] inline float LeashAlertFactor(std::int64_t personality)
    {
        switch(personality)
        {
            case WildPersonality::kAggressive: return 2.0f;
            case WildPersonality::kPeaceful: return 0.75f;
            default: return 1.0f;
        }
    }

    [[nodiscard]] inline float SafeWaitSeconds(std::int64_t personality)
    {
        return personality == WildPersonality::kCowardly ? 4.0f : 1.5f;
    }

    struct Reaction
    {
        bool         change = false;
        std::int64_t state  = WildAIState::kPassive;
        /// Play the stand-still spot reaction before acting.
        bool         alert  = false;
    };

    /// The player (or any foe) entered the alert radius of a passive, unlocked agent.
    [[nodiscard]] inline Reaction OnProximity(std::int64_t personality)
    {
        switch(personality)
        {
            case WildPersonality::kAggressive: return {true, WildAIState::kCombat, true};
            case WildPersonality::kSkittish: return {true, WildAIState::kFleeing, true};
            default: return {}; // peaceful observes, cowardly keeps its distance
        }
    }

    /// A valid attacker hurt the agent, however far away it is.
    [[nodiscard]] inline Reaction OnDamage(std::int64_t personality)
    {
        switch(personality)
        {
            case WildPersonality::kSkittish:
            case WildPersonality::kCowardly: return {true, WildAIState::kFleeing, false};
            default: return {true, WildAIState::kCombat, false};
        }
    }

    [[nodiscard]] inline std::uint32_t Hash(std::uint64_t a, std::uint64_t b = 0)
    {
        std::uint64_t x = a * 0x9E3779B97F4A7C15ull ^ (b + 0x7F4A7C15ull + (a << 6) + (a >> 2));
        x ^= x >> 33;
        x *= 0xff51afd7ed558ccdull;
        x ^= x >> 33;
        x *= 0xc4ceb9fe1a85ec53ull;
        x ^= x >> 33;
        return static_cast<std::uint32_t>(x);
    }

    /// Deterministic [0,1) from a seed and a counter.
    [[nodiscard]] inline float Unit(std::uint64_t seed, std::uint64_t counter = 0)
    {
        return static_cast<float>(Hash(seed, counter) & 0xffffffu) / 16777216.0f;
    }

    [[nodiscard]] inline glm::vec3 Flat(const glm::vec3 &v)
    {
        return {v.x, 0.0f, v.z};
    }

    [[nodiscard]] inline glm::vec3 SafeNormalize(const glm::vec3 &v, const glm::vec3 &fallback = {})
    {
        const float len2 = v.x * v.x + v.y * v.y + v.z * v.z;
        return len2 > 1e-10f ? v / std::sqrt(len2) : fallback;
    }

    [[nodiscard]] inline glm::vec3 RotateY(const glm::vec3 &v, float radians)
    {
        const float c = std::cos(radians);
        const float s = std::sin(radians);
        return {v.x * c + v.z * s, v.y, -v.x * s + v.z * c};
    }

    // --- Read-only neighbourhood snapshot -------------------------------------------------

    struct Agent
    {
        std::uint64_t id = 0;
        glm::vec3     pos {};
        float         radius = kBodyRadius;
    };

    /// Uniform hash grid, built serially before the parallel update and only read afterwards.
    class AgentGrid
    {
      public:
        void Clear()
        {
            mAgents.clear();
            mCells.clear();
        }

        void Add(const Agent &agent)
        {
            mAgents.push_back(agent);
        }

        void Build()
        {
            mCells.clear();
            for(std::size_t i = 0; i < mAgents.size(); ++i)
            {
                mCells[Key(Cell(mAgents[i].pos.x), Cell(mAgents[i].pos.z))].push_back(i);
            }
        }

        template <typename Fn>
        void ForEachNear(const glm::vec3 &pos, float radius, Fn &&fn) const
        {
            const int x0 = Cell(pos.x - radius);
            const int x1 = Cell(pos.x + radius);
            const int z0 = Cell(pos.z - radius);
            const int z1 = Cell(pos.z + radius);
            for(int cx = x0; cx <= x1; ++cx)
            {
                for(int cz = z0; cz <= z1; ++cz)
                {
                    const auto it = mCells.find(Key(cx, cz));
                    if(it == mCells.end())
                    {
                        continue;
                    }
                    for(const std::size_t index : it->second)
                    {
                        fn(mAgents[index]);
                    }
                }
            }
        }

        [[nodiscard]] const Agent *Find(std::uint64_t id) const
        {
            for(const Agent &agent : mAgents)
            {
                if(agent.id == id)
                {
                    return &agent;
                }
            }
            return nullptr;
        }

      private:
        static constexpr float kCellSize = 2.0f;

        [[nodiscard]] static int Cell(float v)
        {
            return static_cast<int>(std::floor(v / kCellSize));
        }

        [[nodiscard]] static std::int64_t Key(int x, int z)
        {
            return (static_cast<std::int64_t>(x) << 32) ^ static_cast<std::uint32_t>(z);
        }

        std::vector<Agent>                                    mAgents;
        std::unordered_map<std::int64_t, std::vector<std::size_t>> mCells;
    };

    // --- Steering --------------------------------------------------------------------------

    struct SteerInput
    {
        glm::vec3     pos {};
        glm::vec3     desired {};  ///< Unit planar direction toward the goal.
        std::uint64_t selfId = 0;
        std::uint64_t ignoreId = 0; ///< e.g. the combat target: approached, never dodged.
        float         selfRadius = kBodyRadius;
        float         clearForward = 9.0f;
        float         clearLeft    = 9.0f;
        float         clearRight   = 9.0f;
        float         sideSign     = 1.0f; ///< +1 = prefer the right-hand side.
        float         distToGoal   = 1e9f;
    };

    struct SteerOutput
    {
        glm::vec3 dir {};
        float     speedScale = 1.0f;
        /// Neither side nor forward is free: caller should back off and re-plan.
        bool      boxedIn = false;
        /// A higher-priority agent is in the way and this one should give way.
        bool      yielding = false;
    };

    inline constexpr float kBrakeDistance = 1.1f;

    [[nodiscard]] inline SteerOutput Steer(const SteerInput &in, const AgentGrid &grid)
    {
        SteerOutput out;
        out.dir = in.desired;
        if(glm::dot(in.desired, in.desired) < 1e-8f)
        {
            out.speedScale = 0.0f;
            return out;
        }

        // Right-hand perpendicular of the desired heading (y up, -z forward convention is
        // irrelevant: only the consistent choice of side matters).
        const glm::vec3 perp {-in.desired.z, 0.0f, in.desired.x};
        glm::vec3       lateral {};
        float           scale = 1.0f;

        grid.ForEachNear(in.pos, 3.0f, [&](const Agent &other) {
            if(other.id == in.selfId || other.id == in.ignoreId)
            {
                return;
            }
            const glm::vec3 rel   = Flat(other.pos - in.pos);
            const float     dist  = std::sqrt(rel.x * rel.x + rel.z * rel.z);
            const float     reach = in.selfRadius + other.radius;
            if(dist < 1e-4f || dist > reach + 0.9f)
            {
                return;
            }
            const glm::vec3 relDir = rel / dist;
            const float     ahead  = glm::dot(relDir, in.desired);

            // Personal space: always push apart when touching.
            if(dist < reach + 0.15f)
            {
                lateral -= relDir * (1.0f - (dist - reach) / 0.15f);
            }
            if(ahead < 0.5f)
            {
                return; // beside or behind
            }
            // Stable priority: the lower id keeps its line, the other gives way.
            const bool iYield = in.selfId > other.id;
            const float gap   = dist - reach;
            if(iYield)
            {
                const float side = glm::dot(relDir, perp);
                // Pass on the stored side; if the other is already on that side, flip locally.
                const float pass = (side * in.sideSign > 0.35f) ? -in.sideSign : in.sideSign;
                lateral += perp * pass * ahead * std::clamp(0.9f - gap, 0.0f, 0.9f);
                scale = std::min(scale, std::clamp(0.4f + gap / 0.5f, 0.4f, 1.0f));
                out.yielding = true;
            }
            else
            {
                scale = std::min(scale, std::clamp(0.7f + gap / 1.0f, 0.7f, 1.0f));
            }
        });

        // Scenery ahead: bend toward the freer side, remembering the preferred one.
        if(in.clearForward < kBrakeDistance)
        {
            const bool leftBetter  = in.clearLeft > in.clearRight + 0.2f;
            const bool rightBetter = in.clearRight > in.clearLeft + 0.2f;
            float      pass        = in.sideSign;
            if(leftBetter)
            {
                pass = -1.0f;
            }
            else if(rightBetter)
            {
                pass = 1.0f;
            }
            const float sideClear = pass > 0.0f ? in.clearRight : in.clearLeft;
            if(sideClear < 0.6f && in.clearForward < 0.6f)
            {
                out.boxedIn = true;
                scale       = std::min(scale, 0.5f); // keep creeping; the progress watchdog decides if it is really stuck
            }
            else
            {
                const float urgency = 1.0f - std::clamp(in.clearForward / kBrakeDistance, 0.0f, 1.0f);
                lateral += perp * pass * (0.6f + 1.4f * urgency);
                scale = std::min(scale, std::clamp(0.6f + in.clearForward / kBrakeDistance, 0.6f, 1.0f));
            }
        }

        glm::vec3 steered = SafeNormalize(in.desired + lateral, in.desired);
        out.dir           = steered;
        out.speedScale    = scale;

        // Brake into the destination.
        if(in.distToGoal < 1.0f)
        {
            out.speedScale = std::min(out.speedScale, std::clamp(in.distToGoal / 1.0f, 0.25f, 1.0f));
        }
        return out;
    }

    // --- Progress watchdog -----------------------------------------------------------------

    /// True when the agent covered less than kProgressMinimum of what it should have.
    [[nodiscard]] inline bool IsStuck(float movedDistance, float expectedDistance)
    {
        return expectedDistance > 0.2f && movedDistance < expectedDistance * kProgressMinimum;
    }
} // namespace WildBehavior
