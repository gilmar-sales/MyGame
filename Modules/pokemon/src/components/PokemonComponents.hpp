#pragma once

#include <Frigga/ECS/Components/EntityRef.hpp>
#include <Freyr/Freyr.hpp>

#include <Freya/Math/Math.hpp>
#include "components/Inventory.hpp"
#include <cstdint>
#include <string>

struct PokemonIdentity
{
    std::string speciesId = "bulbasaur";
    std::string nickname;
    std::int64_t level = 10;
    /// Total battle experience (see Experience.hpp). Below the level's floor = not yet seeded.
    std::int64_t experience = 0;
};

struct PokemonIVs
{
    std::int64_t hp        = 15;
    std::int64_t attack    = 15;
    std::int64_t defense   = 15;
    std::int64_t spAttack  = 15;
    std::int64_t spDefense = 15;
    std::int64_t speed     = 15;
};

struct PokemonStats
{
    std::int64_t hp        = 0;
    std::int64_t attack    = 0;
    std::int64_t defense   = 0;
    std::int64_t spAttack  = 0;
    std::int64_t spDefense = 0;
    std::int64_t speed     = 0;
    /// When true, PokemonStatsSystem recalculates from identity/IVs/species.
    bool dirty = true;
};

struct PokemonTypes
{
    /// See ElementType (Grass=3, Poison=7, Fire=1, Water=2, None=-1).
    std::int64_t primary   = 3;
    std::int64_t secondary = 7;
};

struct PokemonVitals
{
    float hp                 = 0.0f;
    float maxHp              = 0.0f;
    float stamina            = 0.0f;
    float maxStamina         = 100.0f;
    float staminaRegenPerSec = 10.0f;
    bool  initialized        = false;
    bool  knockedOut         = false;
};

/// Empty slots are filled from the species defaults (see PokemonMovesets::FillEmpty).
/// Slots that already name a move are kept as authored.
struct PokemonMoveset
{
    std::string move0;
    std::string move1;
    std::string move2;
    std::string move3;
    float       cd0   = 0.0f;
    float       cd1   = 0.0f;
    float       cd2   = 0.0f;
    float       cd3   = 0.0f;
};

/// phase: 0 idle, 1 charging, 2 recovering, 3 lunging, 4 recoiling
struct PokemonCombatState
{
    std::int64_t phase       = 0;
    std::string  activeMove;
    float        phaseTimer  = 0.0f;
    float        busyTimer   = 0.0f;
    std::int64_t pendingSlot = -1;

    float        forwardX    = 0.0f;
    float        forwardZ    = 1.0f;
    float        originX     = 0.0f;
    float        originY     = 0.0f;
    float        originZ     = 0.0f;
    float        motionT     = 0.0f;
    std::int64_t hitTarget   = -1;
    bool         damageApplied = false;
    /// Sentinel while a physics charge is active (cleanup / interrupt bookkeeping).
    float        savedMaxStrength = -1.0f;
    /// Player-only: countdown after KO before respawn (0 = not counting).
    float        koRespawnTimer = 0.0f;
    // Transient player preview. No move is committed until the button goes up.
    int          aimSlot = -1;
    float        aimCharge = 0.0f;
    float        castCharge = 0.0f; // frozen on release, including delayed hits
};

struct PokemonStatus
{
    bool         leechSeeded     = false;
    float        leechSeedTimer  = 0.0f;
    float        leechSeedTick   = 0.0f;
    float        leechSeedDps    = 0.0f;
    float        leechSeedHeal   = 1.0f;
    std::int64_t leechSeedSource = -1;

    /// Caster side of an active Leech Seed link.
    bool         leechSeeding      = false;
    float        leechSeedingTimer = 0.0f;
    std::int64_t leechSeedTarget   = -1;

    /// Headbutt (and similar): brief lock so physics repulsion is not overridden by loco/AI.
    float        stunTimer = 0.0f;
};

/// Runtime damaging / status orbs (razor leaf flakes, leech seed).
struct PokemonProjectile
{
    std::int64_t owner       = -1;
    std::string  moveId;
    float        velX        = 0.0f;
    float        velY        = 0.0f;
    float        velZ        = 0.0f;
    float        life        = 1.0f;
    float        radius      = 0.2f;
    float        damageScale = 1.0f;
    float        castCharge = 0.0f;
    /// 0 = razor leaf flake, 1 = leech seed orb
    std::int64_t kind        = 0;
    bool         consumed    = false;
    /// Spin (razor leaf): axis + speed (rad/s) + current angle.
    float spinAxisX = 0.0f;
    float spinAxisY = 1.0f;
    float spinAxisZ = 0.0f;
    float spinSpeed = 0.0f;
    float spinAngle = 0.0f;
    float flightTime = 0.0f;
    float wavePhase = 0.0f;
    bool grounded = false;
    bool deflected = false;
    std::int64_t struck = -1;
    fra::Vec3 groundNormal {0.0f, 1.0f, 0.0f};
};

/// 0 = player, 1 = wild (same-team entities do not target each other).
struct PokemonTeam
{
    std::int64_t team = 0;
};

/// Marks the unique controllable player entity (WildAI and future systems).
struct PlayerTag
{
};

/// Personality: 0 aggressive, 1 peaceful, 2 skittish, 3 cowardly
/// AI state: 0 passive, 1 combat, 2 fleeing, 3 fainted, 4 returning
struct WildPokemonAI
{
    std::int64_t spawnArea   = -1;
    std::int64_t personality = 1;
    std::int64_t state       = 0;
    std::int64_t target      = -1;
    std::int64_t lastAttacker = -1;
    /// A party Pokémon thrown onto this wild: it must fight it, whatever its personality.
    std::int64_t challenger = -1;
    /// Last entity that hurt this Pokémon. Unlike lastAttacker it survives the AI tick, so the
    /// knockout (even from a lingering status) credits the right attacker with experience.
    std::int64_t expCredit = -1;
    float        wanderTimer = 0.0f;
    float        wanderDirX  = 1.0f;
    float        wanderDirZ  = 0.0f;
    float        faintTimer  = 0.0f;
    /// Remaining seconds of the spot reaction (Alert clip) after noticing the player.
    float        alertTimer  = 0.0f;
    float        homeX       = 0.0f;
    float        homeZ       = 0.0f;
    float        alertRadius = 5.0f;
    float        spawnRadius = 8.0f;
    float        moveSpeed   = 2.2f;
    /// Last locomotion clip name (avoids restarting CrossFade every frame).
    std::string  locoClip;
    /// Stride reference speed (units/s) of `locoClip` when it is a Walk/Run cycle, else 0. The
    /// per-frame WildLocomotionSystem scales the playback rate by speed / reference.
    float        locoRefSpeed = 0.0f;
    /// True while the animator runs at a non-authored rate set by that system.
    bool         locoRateOn = false;
    /// Cached animator entity for loco CrossFade (-1 = unresolved).
    std::int64_t animatorEntity = -1;
    /// Last applied planar facing (unit XZ); skip SetCharacterFacing when unchanged.
    float        faceDirX = 0.0f;
    float        faceDirZ = 0.0f;
    /// Smooth locomotion state (see Locomotion.hpp): commanded XZ velocity, applied yaw and
    /// last turn sign. `locoInit` false = re-seed from the real pose on the next drive.
    float        locoVelX = 0.0f;
    float        locoVelZ = 0.0f;
    float        locoCmdSpeed = 0.0f;
    float        locoYaw  = 0.0f;
    float        locoTurnSign = 1.0f;
    bool         locoInit = false;
    /// Species locomotion profile, resolved once at spawn (never read from JSON per tick).
    /// Physical: multipliers on the shared limits. AI: rest range (s), exploration reach
    /// multiplier and extra neighbour spacing.
    float        profAccel = 1.0f;
    float        profBrake = 1.0f;
    float        profTurn  = 1.0f;
    float        restMin   = 1.0f;
    float        restMax   = 3.5f;
    float        wanderRange = 1.0f;
    float        personalMargin = 0.0f;
    /// Counts exploration decisions; drives the deterministic sequence independent of FPS.
    std::int64_t decisionCount = 0;
    /// Stopped at the destination; leaves only beyond the (larger) resume radius.
    bool         holding = false;
    /// Latest AI command (written at AI rate, integrated every frame by WildLocomotionSystem).
    bool         cmdActive  = false;
    bool         cmdHasVel  = false;
    float        cmdVelX    = 0.0f;
    float        cmdVelZ    = 0.0f;
    bool         cmdHasFace = false;
    float        cmdFaceX   = 0.0f;
    float        cmdFaceZ   = 0.0f;

    // --- Runtime decision state (not authored; safe to reset) ---
    /// Per-entity seed so tie-breaks and noise are reproducible.
    std::int64_t seed        = 0;
    /// Seconds since the threat was last inside the exit-alert radius.
    float        loseTimer   = 0.0f;
    /// True after leaving combat until the agent is back inside its territory.
    bool         reengageLocked = false;
    /// 0 rest, 1 look around, 2 walk (passive activity).
    std::int64_t activity    = 0;
    float        activityTimer = 0.0f;
    float        destX       = 0.0f;
    float        destZ       = 0.0f;
    bool         hasDest     = false;
    /// Last planar direction commanded (unit XZ), used by the obstacle probes.
    float        cmdDirX     = 0.0f;
    float        cmdDirZ     = 0.0f;
    /// Free distance ahead / 45° left / 45° right (filled by the serial probe pass).
    float        clearF      = 9.0f;
    float        clearL      = 9.0f;
    float        clearR      = 9.0f;
    float        probeTimer  = 0.0f;
    /// +1 / -1: lateral side kept while avoiding; flips only after detourTimer expires.
    float        sideSign    = 1.0f;
    float        detourTimer = 0.0f;
    float        backoffTimer = 0.0f;
    /// Progress window (0.8 s): where it started and how far it should have moved.
    float        progressTimer = 0.0f;
    float        progressX   = 0.0f;
    float        progressZ   = 0.0f;
    float        progressExpected = 0.0f;
    std::int64_t stuckCount  = 0;
    /// Combat decision cadence / commitment.
    float        decisionTimer = 0.0f;
    float        commitTimer = 0.0f;
    std::int64_t chosenSlot  = -1;
    std::int64_t lastSlot    = -1;
    /// Bit per slot: move failed to start; cleared when slotBlockTimer expires.
    std::int64_t slotBlockMask = 0;
    float        slotBlockTimer = 0.0f;
    /// Line of sight to the target (filled by the serial probe pass).
    bool         losClear    = true;
    float        strafeSign  = 1.0f;
    /// 0 attack, 1 approach, 2 hold/strafe (recover), 3 retreat from pressure.
    std::int64_t intent      = 1;
    /// Distance at which the preferred move connects (approach target).
    float        desiredReach = 1.5f;
    /// Seconds with no usable move; abandons the fight when it grows long.
    float        noMoveTime  = 0.0f;
    /// Seconds spent waiting safely after fleeing without a shelter.
    float        safeTimer   = 0.0f;
};

struct WildSpawnArea
{
    /// Comma-separated species pool ("bulbasaur,charmander"); each spawn picks one at random.
    /// Edited through the multi-select in the inspector (see DrawSpeciesPicker).
    std::string  speciesId         = "bulbasaur";
    float        spawnRadius       = 8.0f;
    std::int64_t maxCount          = 8;
    float        faintRespawnDelay = 30.0f;
    float        alertRadius       = 5.0f;
    std::int64_t levelMin          = 8;
    std::int64_t levelMax          = 12;
    fg::EntityRef escapeArea {};
    /// Runtime bookkeeping so deferred CreateEntity cannot overshoot maxCount.
    std::int64_t pendingSpawns     = 0;
    std::int64_t lastLiveCount     = 0;
    /// Filled each spawn tick (reset + counted from WildPokemonAI.spawnArea).
    std::int64_t liveCount         = 0;
};

struct WildEscapeArea
{
    float radius = 3.0f;
};
