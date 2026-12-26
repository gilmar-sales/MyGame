#pragma once

// Pure decision helpers for wild Pokémon (no registry / physics access), so they can be
// exercised with fixed inputs. WildAISystem owns the side effects.

#include "data/WildTypes.hpp"

#include <Freya/Math/Math.hpp>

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
    /// Combat only: target distance (in alert radii) past which contact starts to drop.
    inline constexpr float kChaseAlertFactor = 2.6f;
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
            case WildPersonality::kAggressive: return 4.0f;
            case WildPersonality::kPeaceful: return 1.5f;
            default: return 2.0f;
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

    [[nodiscard]] inline fra::Vec3 Flat(const fra::Vec3 &v)
    {
        return {v.x, 0.0f, v.z};
    }

    [[nodiscard]] inline fra::Vec3 SafeNormalize(const fra::Vec3 &v, const fra::Vec3 &fallback = {})
    {
        const float len2 = v.x * v.x + v.y * v.y + v.z * v.z;
        return len2 > 1e-10f ? v / std::sqrt(len2) : fallback;
    }

    [[nodiscard]] inline fra::Vec3 RotateY(const fra::Vec3 &v, float radians)
    {
        const float c = std::cos(radians);
        const float s = std::sin(radians);
        return {v.x * c + v.z * s, v.y, -v.x * s + v.z * c};
    }

    // --- Read-only neighbourhood snapshot -------------------------------------------------

    struct Agent
    {
        std::uint64_t id = 0;
        fra::Vec3     pos {};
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
            mMaxRadius = kBodyRadius;
        }

        void Add(const Agent &agent)
        {
            mAgents.push_back(agent);
            mMaxRadius = std::max(mMaxRadius, agent.radius);
        }

        /// Largest body in the snapshot: sizes the neighbour search so big bodies are not missed.
        [[nodiscard]] float MaxRadius() const
        {
            return mMaxRadius;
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
        void ForEachNear(const fra::Vec3 &pos, float radius, Fn &&fn) const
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

        float                                                 mMaxRadius = kBodyRadius;
        std::vector<Agent>                                    mAgents;
        std::unordered_map<std::int64_t, std::vector<std::size_t>> mCells;
    };

    // --- Steering --------------------------------------------------------------------------

    struct SteerInput
    {
        fra::Vec3     pos {};
        fra::Vec3     desired {};  ///< Unit planar direction toward the goal.
        std::uint64_t selfId = 0;
        std::uint64_t ignoreId = 0; ///< e.g. the combat target: approached, never dodged.
        float         selfRadius = kBodyRadius;
        float         clearForward = 9.0f;
        float         clearLeft    = 9.0f;
        float         clearRight   = 9.0f;
        float         sideSign     = 1.0f; ///< +1 = prefer the right-hand side.
        float         distToGoal   = 1e9f;
        /// Finite goal (wander, return, approach): stop explicitly instead of creeping. Not
        /// for flee, where the goal is only a direction.
        bool          finiteGoal   = false;
        float         arriveRadius = 0.0f; ///< Stop distance, subtracted from distToGoal once.
        float         speed        = 0.0f; ///< Speed the state wants (units/s).
        float         brakeDecel   = 24.0f;
        float         stepSeconds  = 0.1f; ///< Reaction margin (AI tick).
        float         extraMargin  = 0.0f; ///< Personal spacing added to the body radii.
        /// Scenery look-ahead (see LookAhead); 0 = kBrakeDistance. Capped by the probe length.
        float         lookAhead    = 0.0f;
    };

    struct SteerOutput
    {
        fra::Vec3 dir {};
        float     speedScale = 1.0f;
        /// Neither side nor forward is free: caller should back off and re-plan.
        bool      boxedIn = false;
        /// A higher-priority agent is in the way and this one should give way.
        bool      yielding = false;
    };

    inline constexpr float kBrakeDistance = 1.1f;

    /// Largest speed from which `decel` still stops within `remaining` units when the command
    /// only reacts after `step` seconds: solves d = v*step + v^2/(2a). It reduces to
    /// sqrt(2 a d) for step = 0, is continuous, and is 0 only at d = 0 (no stall short of it).
    [[nodiscard]] inline float ArrivalSpeed(float speed, float remaining, float decel, float step)
    {
        if(!(speed > 0.0f) || !(decel > 0.0f) || !(remaining > 0.0f))
        {
            return 0.0f;
        }
        const float lag = decel * std::max(step, 0.0f);
        return std::min(speed, std::sqrt(lag * lag + 2.0f * decel * remaining) - lag);
    }

    /// Distance to start slowing for obstacles: v^2/(2a) + body radius + one reading interval.
    [[nodiscard]] inline float LookAhead(float speed, float decel, float bodyRadius, float interval)
    {
        const float brake = decel > 0.0f ? speed * speed / (2.0f * decel) : 0.0f;
        return brake + bodyRadius + speed * std::max(interval, 0.0f);
    }

    /// Resume radius is larger than the stop radius so a target jittering around the tolerance
    /// does not toggle between walking and stopping.
    inline constexpr float kResumeMargin = 0.2f;

    /// Applies the stop/resume hysteresis. `holding` is the persistent flag.
    [[nodiscard]] inline bool UpdateHolding(bool holding, float dist, float arrive)
    {
        return holding ? dist <= arrive + kResumeMargin : dist <= arrive;
    }

    inline constexpr float kExploreDeviation = 0.6108652f; // 35 degrees

    /// Direction of the next exploration walk. `base` is the current heading, `toHome` points to
    /// the origin, `edge` in [0,1] grows near the territory limit and blends the return in.
    /// `deviation` in [-1,1] scales the bounded turn (+-kExploreDeviation).
    [[nodiscard]] inline fra::Vec3 ExploreHeading(const fra::Vec3 &base, const fra::Vec3 &toHome,
                                                  float edge, float deviation)
    {
        const fra::Vec3 b = SafeNormalize(Flat(base), fra::Vec3 {0.0f, 0.0f, 1.0f});
        const fra::Vec3 h = SafeNormalize(Flat(toHome), b);
        const float     w = std::clamp(edge, 0.0f, 1.0f);
        const fra::Vec3 blended = SafeNormalize(b * (1.0f - w) + h * w, b);
        return RotateY(blended, std::clamp(deviation, -1.0f, 1.0f) * kExploreDeviation);
    }

    /// Weight of the return direction: 0 inside 60% of the limit, 1 at the limit.
    [[nodiscard]] inline float EdgeWeight(float distFromHome, float limit)
    {
        if(!(limit > 0.0f))
        {
            return 1.0f;
        }
        return std::clamp((distFromHome / limit - 0.6f) / 0.4f, 0.0f, 1.0f);
    }

    inline constexpr float kMaxLateral = 1.6f; ///< Cap on summed side corrections (dense groups).

    [[nodiscard]] inline SteerOutput Steer(const SteerInput &in, const AgentGrid &grid)
    {
        SteerOutput out;
        out.dir = in.desired;
        if(fra::Dot(in.desired, in.desired) < 1e-8f)
        {
            out.speedScale = 0.0f;
            return out;
        }

        // Right-hand perpendicular of the desired heading (y up, -z forward convention is
        // irrelevant: only the consistent choice of side matters).
        const fra::Vec3 perp {-in.desired.z, 0.0f, in.desired.x};
        fra::Vec3       lateral {};
        float           scale = 1.0f;

        const float searchRadius = std::max(3.0f, in.selfRadius + grid.MaxRadius() + in.extraMargin + 1.0f);
        grid.ForEachNear(in.pos, searchRadius, [&](const Agent &other) {
            if(other.id == in.selfId || other.id == in.ignoreId)
            {
                return;
            }
            const fra::Vec3 rel   = Flat(other.pos - in.pos);
            const float     dist  = std::sqrt(rel.x * rel.x + rel.z * rel.z);
            const float     reach = in.selfRadius + other.radius + in.extraMargin;
            if(dist < 1e-4f)
            {
                // Coincident: opposite, stable directions chosen from the id pair.
                const float a = static_cast<float>(Hash(std::min(in.selfId, other.id),
                                                        std::max(in.selfId, other.id)) & 0xffffu) /
                                65536.0f * 6.2831853f;
                const float s = in.selfId < other.id ? 1.0f : -1.0f;
                lateral += fra::Vec3 {std::cos(a), 0.0f, std::sin(a)} * s;
                return;
            }
            if(dist > reach + 0.9f)
            {
                return;
            }
            const fra::Vec3 relDir = rel / dist;
            const float     ahead  = fra::Dot(relDir, in.desired);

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
                const float side = fra::Dot(relDir, perp);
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
        const float look = in.lookAhead > 0.0f ? std::clamp(in.lookAhead, kBrakeDistance, 1.6f)
                                               : kBrakeDistance;
        if(in.clearForward < look)
        {
            // Only abandon the stored side when the other one is clearly freer.
            const bool leftBetter  = in.clearLeft > in.clearRight + 0.3f;
            const bool rightBetter = in.clearRight > in.clearLeft + 0.3f;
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
                const float urgency = 1.0f - std::clamp(in.clearForward / look, 0.0f, 1.0f);
                lateral += perp * pass * (0.6f + 1.4f * urgency);
                scale = std::min(scale, std::clamp(0.6f + in.clearForward / look, 0.6f, 1.0f));
            }
        }

        const float lateralLen = fra::Length(lateral);
        if(lateralLen > kMaxLateral)
        {
            lateral *= kMaxLateral / lateralLen;
        }
        fra::Vec3 steered = SafeNormalize(in.desired + lateral, in.desired);
        out.dir           = steered;
        out.speedScale    = scale;

        // Brake into the destination. Finite goals stop explicitly; the reduction combines with
        // the neighbour/obstacle ones by minimum, never by product.
        if(in.finiteGoal)
        {
            const float remaining = in.distToGoal - in.arriveRadius;
            if(in.speed > 0.0f)
            {
                const float cap = ArrivalSpeed(in.speed, remaining, in.brakeDecel, in.stepSeconds);
                out.speedScale  = std::min(out.speedScale, cap / in.speed);
            }
            else if(remaining <= 0.0f)
            {
                out.speedScale = 0.0f;
            }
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
