#pragma once

#include "data/ElementType.hpp"
#include "data/StatusEffectKind.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

/// Visual / flight profile of a projectile move. Drives mesh, material, spin and spread in
/// PokemonProjectileUtil::SpawnForMove. Leaf and Seed keep their original look.
enum class ProjectileStyle : std::uint8_t
{
    Leaf,
    Seed,
    Bubble,
    Ember,
    Sand,
    Gust,
    /// Straight, floor-hugging sphere tinted with the move's element color.
    Orb,
};

struct MoveDef
{
    std::string_view id;
    std::string_view name;
    std::string_view description;
    ElementType      element   = ElementType::Normal;
    MoveCategory     category  = MoveCategory::Physical;
    MoveDelivery     delivery  = MoveDelivery::Melee;
    float            power     = 0.0f;
    float            stamina   = 10.0f;
    float            cooldown  = 0.5f;
    float            range     = 1.5f;
    float            radius    = 0.6f;
    float            chargeSec = 0.0f;
    float            statusDuration = 0.0f;
    float            statusDps = 0.0f; // fraction of the target max HP per second
    float            healRatio = 0.0f; // portion of status dps healed to caster
    /// Dash toward facing before the hit resolves (melee body blows).
    float            lungeDistance   = 0.0f;
    float            lungeDuration   = 0.0f;
    /// After hit: pull attacker back (tackle).
    float            recoilDistance  = 0.0f;
    float            recoilDuration  = 0.0f;
    /// Physics charge (headbutt): drive CharacterController velocity into the target.
    float            chargeSpeed       = 0.0f;
    /// On hit: lock target movement/moves so knockback can resolve.
    float            stunDuration      = 0.0f;
    /// Planar knockback speed on confirmed physics collision with the target (headbutt).
    float            knockbackSpeed    = 0.0f;
    /// Homing/ballistic projectiles (razor leaf burst / leech seed orb).
    int              projectileCount = 0;
    float            projectileSpeed = 0.0f;
    float            projectileLife  = 0.0f;
    float            projectileRadius = 0.15f;
    float            projectileSpread = 0.0f; // radians cone half-angle
    float            projectileScale  = 0.12f;
    ProjectileStyle  projectileStyle  = ProjectileStyle::Leaf;
    /// Beam delivery: the first obstacle ends the beam. Only the hit physics body can be
    /// struck; no geometric search runs when physics is present (water gun, flamethrower).
    bool             stopsAtObstacle  = false;
    /// Status applied to the target on a damaging hit. Count = the move inflicts nothing.
    StatusEffectKind inflict          = StatusEffectKind::Count;
    float            inflictDuration  = 0.0f;
    /// Fraction of max HP per periodic application (per second for interval = 1).
    float            inflictIntensity = 0.0f;
    float            inflictInterval  = 1.0f;
    /// Id of an existing move whose visuals this one reuses. Empty = its own id.
    std::string_view fxId {};
};

/// What a species is doing; resolved to that species' own clip name (see ClipFor).
enum class ClipRole : std::uint8_t
{
    Idle,
    Walk,
    Run,
    Ko,
    Physical,
    Special,
    Status,
    BattleIdle,
    Sleep,
    Alert,
    JumpStart,
    JumpRise,
    JumpApex,
    JumpFall,
    JumpLand,
    // Optional transitions (phase 3). Unlike the roles above they never fall back to idle:
    // an empty clip means the transition is simply not played.
    TurnLeft,
    TurnRight,
    StartWalk,
    StartRun,
    StopWalk,
    StopRun,
};

/// Default animation clip names (the Gen1 GLB naming). A species' "clips" object in
/// Resources/Config/pokemon.json overrides only the roles it lists. Empty = not provided.
struct SpeciesClips
{
    std::string idle       = "Idle";
    std::string walk       = "Walk";
    std::string run        = "Run";
    std::string ko         = "Faint";
    std::string physical   = "Physical Attack";
    std::string special    = "Special / Ranged Attack";
    std::string status     = "Status / Buff";
    std::string battleIdle = "Battle Idle";
    std::string sleep      = ""; // not in the Gen1 GLBs yet; falls back to idle
    std::string alert      = "Alert / Spot Player";
    std::string jumpStart  = "Jump Start";
    std::string jumpRise   = "Jump Rise";
    std::string jumpApex   = "Jump Apex";
    std::string jumpFall   = "Jump Fall";
    std::string jumpLand   = "Jump Land";
    // Optional transitions; empty (no such clip in the Gen1 GLBs) disables them.
    std::string turnLeft;
    std::string turnRight;
    std::string startWalk;
    std::string startRun;
    std::string stopWalk;
    std::string stopRun;
};

/// Optional "locomotion" block of a species. Defaults reproduce the shared phase-1 values, so
/// an absent block (or an invalid field, which is reported and ignored) changes nothing.
struct SpeciesLocomotion
{
    // Physical limits (also applied to the player while controlling this species).
    float accelMul = 1.0f; ///< Multiplier on ground acceleration.
    float brakeMul = 1.0f; ///< Multiplier on braking deceleration.
    float turnMul  = 1.0f; ///< Multiplier on every turn rate.
    // Wild AI preferences.
    float restMin        = 1.0f; ///< Seconds of resting between walks (min).
    float restMax        = 3.5f; ///< ... (max).
    float wanderRange    = 1.0f; ///< Multiplier on how far an exploration step reaches.
    float personalMargin = 0.0f; ///< Extra spacing kept from neighbours, in units.
};

/// Loaded from the "species" array of Resources/Config/pokemon.json (see LoadSpeciesCatalog).
struct SpeciesDef
{
    std::string      id;
    ElementType      primary   = ElementType::Normal;
    ElementType      secondary = ElementType::None;
    int              baseHp    = 45;
    int              baseAtk   = 45;
    int              baseDef   = 45;
    int              baseSpAtk = 45;
    int              baseSpDef = 45;
    int              baseSpeed = 45;
    float            baseStamina = 100.0f;
    /// Base experience yield when this species is defeated (see Experience::Yield).
    int              baseExp   = 64;
    /// 0 aggressive, 1 peaceful, 2 skittish, 3 cowardly
    int              defaultPersonality = 1;
    /// Label shown in the inspector and over the monster; empty means use `id`.
    std::string      displayName;
    /// Resources-relative prefab for the visual; empty means the capsule placeholder.
    std::string      prefab;
    /// Resources-relative 2D portrait for the HUD. Empty or missing = placeholder.
    std::string      portrait;
    /// Resources-relative GLB rendered into a portrait snapshot when no portrait file exists.
    std::string      model;
    /// World height (meters) the portrait snapshot shows around the face. 0 = automatic, from
    /// the head-to-jaw distance. Wide heads (Bulbasaur) need a larger window than that gives.
    float            portraitFrame = 0.0f;
    SpeciesClips     clips;
    SpeciesLocomotion locomotion;
    /// Default attack slots 1–4 as catalog ids. Empty entries are allowed.
    std::array<std::string, 4> moves;
};

[[nodiscard]] const MoveDef *FindMove(std::string_view id);
/// Id that selects the visuals of @p moveId: the move's fxId, else moveId itself
/// (also for non-move event ids such as "burn").
[[nodiscard]] std::string_view FxId(std::string_view moveId);
[[nodiscard]] const SpeciesDef *FindSpecies(std::string_view id);

[[nodiscard]] inline std::size_t MoveCatalogSize();
[[nodiscard]] const MoveDef *MoveAt(std::size_t index);

/// Reads Resources/Config/pokemon.json under @p resourcesRoot and replaces the species table.
/// Idempotent: later calls return true without re-reading. On failure returns false, fills
/// @p error, and keeps the table empty. Must run before FindSpecies is useful.
[[nodiscard]] bool LoadSpeciesCatalog(const std::filesystem::path &resourcesRoot,
                                      std::string *error = nullptr);
[[nodiscard]] std::size_t SpeciesCatalogSize();
[[nodiscard]] const SpeciesDef *SpeciesAt(std::size_t index);

/// Clip name for @p role on species @p speciesId. A missing role falls back to the species'
/// idle clip, except the optional transition roles (TurnLeft..StopRun), which return empty
/// when not configured. Returns empty if the species is unknown or has no idle clip.
[[nodiscard]] std::string_view ClipFor(std::string_view speciesId, ClipRole role);
/// Attack role for a move's category (physical / special / status animation).
[[nodiscard]] ClipRole ClipRoleForMove(MoveCategory category);

/// Splits a comma-separated species list ("bulbasaur, charmander"). Trims blanks, drops
/// empties and duplicates, keeps unknown ids (so hand-edited scenes survive the inspector).
[[nodiscard]] std::vector<std::string> ParseSpeciesList(std::string_view csv);
[[nodiscard]] std::string JoinSpeciesList(const std::vector<std::string> &ids);
