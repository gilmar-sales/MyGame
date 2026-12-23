#pragma once

#include <Frigga/Macro.hpp>
#include <Frigga/Animation/AnimationController.hpp>
#include <Frigga/Asset/AssetRegistry.hpp>
#include <Frigga/Input/Input.hpp>
#include <Frigga/Physics/Physics.hpp>

#include <Freyr/Freyr.hpp>
#include <Skirnir/Skirnir.hpp>

#include "components/Locomotion.hpp"
#include "components/SprintDash.hpp"
#include "components/LocomotionClips.hpp"

#include <cstdint>
#include <random>
#include <string>
#include <vector>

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
    // Optional ground transitions: only entered when the model has the clip (LocomotionClips).
    TurnLeft,  ///< Positive heading error (yaw increasing).
    TurnRight,
    StartWalk,
    StartRun,
    StopWalk,
    StopRun,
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
        bool  throwAiming    = false;
        bool  throwReleasing = false;
        bool  moving        = false;
        bool  running       = false;
        float planarSpeed   = 0.0f;
        float verticalSpeed = 0.0f;
        /// Movement command is non-zero this frame, and for how long it has been held / released.
        bool  hasIntent     = false;
        float intentTime    = 0.0f;
        float noIntentTime  = 0.0f;
        /// Signed heading error (rad) from the body yaw before this frame's step to the intent.
        float turnError     = 0.0f;
        int   turnSide      = 0; ///< Resolved in UpdateAnimation: 0 none, +1 positive error, -1 negative.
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
    /// Throw poses run on an upper-body layer, so the legs keep following the locomotion.
    void UpdateThrowLayer(fr::Entity animator, const Frame &frame);
    void StopThrowLayer();
    /// True if the optional transition @p state has a clip that has not failed to start.
    [[nodiscard]] bool TransitionAvailable(LocoState state, const LocomotionClips *clips) const;
    /// Where a running Turn/Start/Stop transition goes this frame (self = keep playing).
    [[nodiscard]] LocoState ContinueTransition(const Frame &frame, bool finished,
                                               const LocomotionClips *clips) const;
    /// Drops every timer / cached clip tied to the previous model or control owner.
    void ResetAnimationState();

    skr::Arc<fg::Input>               mInput;
    skr::Arc<fg::Physics>             mPhysics;
    skr::Arc<fg::AnimationController> mAnimation;
    skr::Arc<fg::AssetRegistry>       mAssets;

    bool        mSprintToggled = false;
    bool        mSprintButtonHeld = false;
    bool        mSprintHeld = false;
    Locomotion::SprintDash mDash {};
    LocoState   mState           = LocoState::Idle;
    std::string mCurrentClip;
    fr::Entity  mThrowAnimator   = fr::NullEntity; ///< Owner of the active throw layer.
    std::string mThrowClip;
    float       mJumpStartTimer  = 0.0f;
    float       mIdleTimer       = 0.0f;
    float       mIntentTime      = 0.0f;
    float       mNoIntentTime    = 0.0f;
    /// Optional clips that failed to start on the current model; never retried.
    std::vector<std::string> mFailedClips;

    // Smooth locomotion (shared math in components/Locomotion.hpp).
    Locomotion::Settings mLocomotion {};
    Locomotion::State    mLoco {};
    fr::Entity           mLocoEntity = fr::NullEntity;
    fra::Vec2            mLastPosXZ {0.0f};
    bool                 mMoving  = false;
    bool                 mRunning = false;
    std::mt19937 mRng;
};
