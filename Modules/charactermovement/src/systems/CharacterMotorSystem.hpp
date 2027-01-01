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
#include "components/CharacterControllerComponent.hpp"
#include "components/LocomotionClips.hpp"
#include "components/LocomotionSpeeds.hpp"
#include "components/Swimming.hpp"
#include "OceanStyle.hpp"

#include <Frigga/ECS/Components/NameComponent.hpp>
#include <Frigga/ECS/Components/RigidBodyComponent.hpp>
#include <Frigga/Scene/Scene.hpp>

#include <cstdint>
#include <optional>
#include <random>
#include <string>
#include <vector>

/// Locomotion states. Each one maps to a clip (CharacterRed.glb names by default).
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
    SwimIdle,
    SwimForward,
};

/// Shared body motor: physics movement, swimming and the animation state machine. It is not
/// registered by itself; TrainerMovementSystem and PokemonMovementSystem decide which bodies
/// they drive, with which controls, and keep separate state.
class CharacterMotorSystem: public fr::System
{
  public:
    CharacterMotorSystem(const skr::Arc<fr::Registry> &registry,
                         const skr::Arc<fg::Input> &input,
                         const skr::Arc<fg::Physics> &physics,
                         const skr::Arc<fg::AnimationController> &animation,
                         const skr::Arc<fg::AssetRegistry> &assets,
                         const skr::Arc<fg::Scene> &scene);

    void Update(float deltaTime) override;

  protected:
    /// What one body is asked to do this frame. The default is "stand still".
    struct Command
    {
        float horizontal    = 0.0f;
        float vertical      = 0.0f;
        bool  jump          = false;
        bool  crouch        = false;
        bool  sprint        = false;
        bool  sprintPressed = false; ///< Press edge of the sprint button, for the dash.
        bool  freeSprint    = false; ///< Runs without spending stamina.
        /// World XZ direction for bodies that steer themselves; replaces the camera-relative axes.
        std::optional<fra::Vec2> heading {};
        float speedScale = 1.0f; ///< Slows a self-steered body that is giving way.
    };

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
        bool  swimming      = false;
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

    // --- Control scheme, one per derived system ------------------------------------------

    /// Command for @p entity, or nothing if this system does not drive it. Called once for
    /// every character body each frame.
    [[nodiscard]] virtual std::optional<Command>
    CommandFor(fr::Entity entity, const fg::NameComponent &name, const Command &input) = 0;
    /// Adds this scheme's own buttons to the movement / jump / sprint already read.
    virtual void ReadExtraInput(Command &) {}

    [[nodiscard]] virtual const LocomotionSpeeds  &Speeds() const = 0;
    [[nodiscard]] virtual const Swimming::Proportions &SwimProportions() const = 0;
    [[nodiscard]] virtual bool                     CanDash() const { return false; }
    /// Species limits, throw facing and other per-scheme tweaks before the locomotion step.
    virtual void ShapeStep(fr::Entity, const CharacterControllerComponent &,
                           Locomotion::Settings &, Locomotion::Input &)
    {
    }
    /// Extra animation layers on top of locomotion.
    virtual void UpdateOverlay(fr::Entity, const Frame &) {}
    virtual void StopOverlay() {}

    skr::Arc<fg::Input>               mInput;
    skr::Arc<fg::Physics>             mPhysics;
    skr::Arc<fg::AnimationController> mAnimation;

  private:
    [[nodiscard]] Command ReadInput();
    /// First enabled ocean in the scene.
    [[nodiscard]] std::optional<ocean::OceanParams> FindOcean() const;
    void Drive(fr::Entity entity, CharacterControllerComponent &controller,
               const fg::RigidBodyComponent &body, const Command &command,
               const fra::Quat *cameraRotation, const std::optional<ocean::OceanParams> &sea,
               float deltaTime);

    /// Height of the collider's top above the entity origin, before the entity scale.
    [[nodiscard]] static float BodyTop(const fg::RigidBodyComponent &body);

    [[nodiscard]] fr::Entity FindAnimator(fr::Entity player) const;
    [[nodiscard]] float      ClipDuration(const std::string &modelSource,
                                          const std::string &clipName) const;
    [[nodiscard]] float      RollIdleBreakerDelay();
    [[nodiscard]] LocoState  PickGroundedState(const Frame &frame,
                                               const LocomotionClips *clips) const;

    void UpdateAnimation(fr::Entity animator, const Frame &frame, float deltaTime,
                         const LocomotionClips *clips);
    void EnterState(fr::Entity animator, LocoState next, const LocomotionClips *clips);
    /// True if the optional transition @p state has a clip that has not failed to start.
    [[nodiscard]] bool TransitionAvailable(LocoState state, const LocomotionClips *clips) const;
    /// Where a running Turn/Start/Stop transition goes this frame (self = keep playing).
    [[nodiscard]] LocoState ContinueTransition(const Frame &frame, bool finished,
                                               const LocomotionClips *clips) const;
    /// Drops every timer / cached clip tied to the previous model or control owner.
    void ResetAnimationState();

    skr::Arc<fg::AssetRegistry>       mAssets;
    skr::Arc<fg::Scene>               mScene;

    bool        mSwimming = false;
    bool        mSprintToggled = false;
    bool        mSprintButtonHeld = false;
    bool        mSprintHeld = false;
    Locomotion::SprintDash mDash {};
    LocoState   mState           = LocoState::Idle;
    std::string mCurrentClip;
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
