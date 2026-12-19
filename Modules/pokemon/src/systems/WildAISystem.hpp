#pragma once

#include "systems/WildBehavior.hpp"

#include <Frigga/Animation/AnimationController.hpp>
#include <Frigga/Physics/Physics.hpp>

#include <Freyr/Concurrency/UnboundedMPMCQueue.hpp>
#include <Freyr/Freyr.hpp>
#include <Skirnir/Skirnir.hpp>

#include <utility>

class WildAISystem: public fr::System
{
  public:
    WildAISystem(const skr::Arc<fr::Registry> &registry, const skr::Arc<fg::Physics> &physics,
                 const skr::Arc<fg::AnimationController> &animation);

    void Update(float deltaTime) override;
    void PostUpdate(float deltaTime) override;

  private:
    void drainPendingDestroys();

    /// Serial pre-pass: neighbour snapshot + obstacle/line-of-sight probes (physics queries
    /// stay out of the parallel phase).
    void buildSnapshot(float deltaTime, bool hasPlayer, const glm::vec3 &playerPos);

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
