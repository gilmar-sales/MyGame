#pragma once

#include "systems/WildBehavior.hpp"
#include "systems/WildNav.hpp"

#include <Frigga/Animation/AnimationController.hpp>
#include <Frigga/Navigation/NavigationController.hpp>
#include <Frigga/Physics/Physics.hpp>

#include <Freyr/Concurrency/UnboundedMPMCQueue.hpp>
#include <Freyr/Freyr.hpp>
#include <Skirnir/Skirnir.hpp>

#include <unordered_map>
#include <utility>

class WildAISystem: public fr::System
{
  public:
    WildAISystem(const skr::Arc<fr::Registry> &registry, const skr::Arc<fg::Physics> &physics,
                 const skr::Arc<fg::AnimationController> &animation,
                 const skr::Arc<fg::NavigationController> &navigation);

    void Update(float deltaTime) override;
    void PostUpdate(float deltaTime) override;

  private:
    void drainPendingDestroys();

    /// Serial pre-pass: neighbour snapshot + obstacle/line-of-sight probes (physics queries
    /// stay out of the parallel phase).
    void buildSnapshot(float deltaTime, bool hasPlayer, const fra::Vec3 &playerPos);

    /// Serial: creates each wild's route and (re)plans the ones asked for on the last tick.
    void planRoutes(float deltaTime);

    skr::Arc<fg::NavigationController> mNavigation;
    /// Only planRoutes inserts/erases; the parallel phase mutates each wild's own entry.
    std::unordered_map<fr::Entity, WildNav::Route> mRoutes;
    float                                          mBakeRetryTimer = 0.0f;

    WildBehavior::AgentGrid           mGrid;
    float                             mTime = 0.0f;
    skr::Arc<fg::Physics>             mPhysics;
    skr::Arc<fg::AnimationController> mAnimation;
    fr::Entity                        mPlayer = fr::NullEntity;

    /// Filled from EachAsync workers; drained serially after ExecuteTasks.
    rigtorp::UnboundedMPMCQueue<fr::Entity> mPendingDestroy;
    /// Knockouts (defeated, credited attacker) waiting to grant experience serially.
    rigtorp::UnboundedMPMCQueue<std::pair<fr::Entity, fr::Entity>> mPendingKnockouts;
};
