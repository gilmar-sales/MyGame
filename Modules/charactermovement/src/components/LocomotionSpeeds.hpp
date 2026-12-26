#pragma once

/// Ground speeds (units/s) of a controlled body and the speeds its cycles were authored for.
struct LocomotionSpeeds
{
    float walk;
    float run;
    float crouch;
    /// Stride speed of each clip at playback rate 1; movement / clip speed is the playback rate.
    float walkClip;
    float runClip;
    float crouchClip;
    /// Walk <-> Run hysteresis.
    float runEnter;
    float runExit;
    /// Fastest playback of a cycle before the feet are allowed to slide instead.
    float maxRate;
    /// In water (Swim_Forward plays at rate 1 at `swim`).
    float swim;
    float swimSprint;
};

/// CharacterRed.glb as scaled in Scenes/main.json (0.92 * 2.649). Clip speeds were measured
/// from the planted toe; movement / clip speed stays within maxRate so feet do not slide.
inline constexpr LocomotionSpeeds kTrainerSpeeds {
    .walk = 2.1f, .run = 7.0f, .crouch = 1.2f,
    .walkClip = 1.34f, .runClip = 3.46f, .crouchClip = 0.76f,
    .runEnter = 3.5f, .runExit = 3.0f, .maxRate = 1.6f,
    .swim = 2.2f, .swimSprint = 3.5f};

/// Controlled Pokémon (entities with LocomotionClips).
inline constexpr LocomotionSpeeds kPokemonSpeeds {
    .walk = 4.0f, .run = 7.0f, .crouch = 2.0f,
    .walkClip = 4.0f, .runClip = 7.0f, .crouchClip = 2.0f,
    .runEnter = 5.0f, .runExit = 4.5f, .maxRate = 1.35f,
    .swim = 3.0f, .swimSprint = 4.5f};
