#pragma once

#include <Freyr/Freyr.hpp>

#include <Freya/Math/Math.hpp>

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

/// Moment of a combat action that the visuals must show. Simulation pushes these where the
/// outcome is decided (ApplyDamage, ResolveHit, TryStartMove, ...); MoveFxSystem drains them.
enum class MoveFxPhase : std::uint8_t
{
    Start,   ///< Move accepted: wind-up begins. origin/dir = caster and aim.
    Contact, ///< Damage or link resolved on a target. end = contact point, normal = impact dir.
    Miss,    ///< Resolved without a target. end = the far point of the attack.
    Expire,  ///< Projectile ran out of life in the air. end = where it dissolved.
    Pulse,   ///< Periodic damage tick on target. moveId = "burn"/"poison"/"leech_seed", value = dmg.
    Heal,    ///< Healing applied to target. value = effective HP restored (> 0 only).
};

struct MoveFxEvent
{
    MoveFxPhase phase    = MoveFxPhase::Start;
    std::string moveId;
    fr::Entity  author   = fr::NullEntity;
    fr::Entity  target   = fr::NullEntity;
    fra::Vec3   origin {};
    fra::Vec3   dir {0.0f, 0.0f, 1.0f};
    fra::Vec3   end {};
    fra::Vec3   normal {0.0f, 1.0f, 0.0f};
    float       value = 0.0f;
    bool        critical = false;
    float       beamWidth = 0.0f;
};

/// Thread-safe FIFO between the combat simulation and the combat FX system.
namespace MoveFxBus
{
    /// Upper bound so a stalled consumer cannot grow the queue without limit.
    inline constexpr std::size_t kMaxPending = 4096;

    inline std::mutex &Mutex()
    {
        static std::mutex mutex;
        return mutex;
    }

    inline std::vector<MoveFxEvent> &Queue()
    {
        static std::vector<MoveFxEvent> queue;
        return queue;
    }

    inline void Push(MoveFxEvent event)
    {
        std::lock_guard lock(Mutex());
        if(Queue().size() < kMaxPending)
        {
            Queue().push_back(std::move(event));
        }
    }

    [[nodiscard]] inline std::vector<MoveFxEvent> Drain()
    {
        std::lock_guard lock(Mutex());
        std::vector<MoveFxEvent> out;
        out.swap(Queue());
        return out;
    }
} // namespace MoveFxBus
