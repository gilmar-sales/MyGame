#pragma once

#include <Frigga/Macro.hpp>
#include <Frigga/Animation/AnimationController.hpp>
#include <Frigga/Asset/AssetRegistry.hpp>
#include <Frigga/Input/Input.hpp>
#include <Frigga/Physics/Physics.hpp>

#include <Freyr/Freyr.hpp>
#include <Skirnir/Skirnir.hpp>

#include "components/Locomotion.hpp"
#include "components/LocomotionClips.hpp"

#include <cstdint>
#include <random>
#include <string>

/// Player locomotion states. Each one maps to a clip on Models/CharacterRed.glb.
enum class LocoState : std::uint8_t
{
    Idle,
    IdleBreaker,
    Walk,
    Run,
    CrouchIdle,
    CrouchWalk,
    JumpStart,
    JumpRise,
    JumpApex,
    JumpFall,
    JumpLand,
};

class CharacterMovementSystem: public fr::System
{
  public:
    CharacterMovementSystem(const skr::Arc<fr::Registry> &registry,
                            const skr::Arc<fg::Input> &input,
                            const skr::Arc<fg::Physics> &physics,
                            const skr::Arc<fg::AnimationController> &animation,
                            const skr::Arc<fg::AssetRegistry> &assets);

    void Update(float deltaTime) override;

  private:
    /// Per-frame facts the animation state machine decides from.
    struct Frame
    {
        /// Airborne, or still inside the takeoff grace window after a jump.
        bool  airborne      = false;
        bool  crouch        = false;
        bool  moving        = false;
        bool  running       = false;
        float planarSpeed   = 0.0f;
        float verticalSpeed = 0.0f;
    };

    [[nodiscard]] fr::Entity FindAnimator(fr::Entity player) const;
    [[nodiscard]] float      ClipDuration(const std::string &modelSource,
                                          const std::string &clipName) const;
    [[nodiscard]] float      RollIdleBreakerDelay();
    [[nodiscard]] LocoState  PickGroundedState(const Frame &frame,
                                               const LocomotionClips *clips) const;

    void UpdateAnimation(fr::Entity animator, const Frame &frame, float deltaTime,
                         const LocomotionClips *clips);
    void EnterState(fr::Entity animator, LocoState next, const LocomotionClips *clips);

    skr::Arc<fg::Input>               mInput;
    skr::Arc<fg::Physics>             mPhysics;
    skr::Arc<fg::AnimationController> mAnimation;
    skr::Arc<fg::AssetRegistry>       mAssets;

    /// Set when a Ctrl + party-number combo fired; blocks crouch until Crouch is released.
    bool        mCrouchBlockedByCombo = false;
    LocoState   mState           = LocoState::Idle;
    std::string mCurrentClip;
    float       mJumpStartTimer  = 0.0f;
    float       mIdleTimer       = 0.0f;

    // Smooth locomotion (shared math in components/Locomotion.hpp).
    Locomotion::Settings mLocomotion {};
    Locomotion::State    mLoco {};
    fr::Entity           mLocoEntity = fr::NullEntity;
    glm::vec2            mLastPosXZ {0.0f};
    bool                 mMoving  = false;
    bool                 mRunning = false;
    std::mt19937 mRng;
};
