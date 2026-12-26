#pragma once

#include <string>

/// Per-entity clip names for the locomotion state machine (CharacterMotorSystem).
/// Without this component the entity uses the CharacterRed.glb defaults. With it, each
/// empty field falls back to `idle`, and to the Red default if `idle` is empty too.
/// `idleBreaker` is the exception: empty disables the idle fidget entirely.
struct LocomotionClips
{
    std::string idle;
    std::string walk;
    std::string run;
    std::string crouchIdle;
    std::string crouchWalk;
    std::string idleBreaker;
    std::string jumpStart;
    std::string jumpRise;
    std::string jumpApex;
    std::string jumpFall;
    std::string jumpLand;
    /// Empty falls back to idle / walk (the Gen1 GLBs have no swim clips).
    std::string swimIdle;
    std::string swimForward;

    /// Optional ground transitions. Empty = not available: the state machine skips the
    /// transition and keeps the plain Idle/Walk/Run behaviour (physics never waits for them).
    /// Without this component (CharacterRed defaults) they are all disabled: that model has
    /// no such clips. Turn clips are played in place; the physical turn is not delayed.
    std::string turnLeft;   ///< Played while the heading error is positive (yaw increasing).
    std::string turnRight;
    std::string startWalk;
    std::string startRun;
    std::string stopWalk;
    std::string stopRun;
    /// Swaps which turn clip plays for which side, for rigs authored mirrored.
    bool invertTurn = false;
};
