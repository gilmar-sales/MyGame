#pragma once

#include "components/PokemonParty.hpp"

#include <Frigga/Asset/AssetRegistry.hpp>
#include <Frigga/Physics/Physics.hpp>
#include <Frigga/Scene/Scene.hpp>

#include <Freyr/Freyr.hpp>
#include <Skirnir/Skirnir.hpp>

#include <Freya/Math/Math.hpp>

#include <string>
#include <string_view>

/// Services the party operations need. Held by reference from the calling system.
struct PartyServices
{
    fr::Registry                      &registry;
    const skr::Arc<fg::Physics>       &physics;
    const skr::Arc<fg::AssetRegistry> &assets;
    const skr::Arc<fg::Scene>         &scene;
};

/// Summon, switch and recall for the trainer's party. Everything here is synchronous, so the
/// party is loaded into a local copy, changed, and stored back by the caller. Nothing holds a
/// component reference across a call that may flush tasks.
namespace PartyOps
{
    /// Name of the entity the player controls. Only one entity carries it at a time.
    inline constexpr std::string_view kControlledName = "Player";
    /// Trainer name while a Pokémon is on the field (the trainer is not controlled then).
    inline constexpr std::string_view kTrainerIdleName = "Red";
    /// Temporary names so two entities never share kControlledName in the same frame.
    inline constexpr std::string_view kPendingName  = "PlayerPending";
    inline constexpr std::string_view kRetiringName = "PlayerRetiring";

    [[nodiscard]] fr::Entity FindTrainer(fr::Registry &registry);
    [[nodiscard]] fr::Entity FindActive(fr::Registry &registry);

    [[nodiscard]] bool LoadParty(fr::Registry &registry, fr::Entity trainer, PokemonParty &out);
    void               StoreParty(fr::Registry &registry, fr::Entity trainer,
                                  const PokemonParty &party);

    /// Fills the starter positions (Bulbasaur, Charmander, Squirtle). Requires the species
    /// catalog to be loaded.
    void SeedStarterTeam(PokemonParty &party);

    /// Display name for notices: nickname, then the species display name, then the id.
    [[nodiscard]] std::string DisplayName(const PartyMember &member);

    void Capture(const PartyServices &svc, PokemonParty &party, fr::Entity target);

    /// Commits a landing or recall. Sets the notice and the switch cooldown. Returns the
    /// released Pokémon, or NullEntity. With `faceToward` it lands looking at that point.
    fr::Entity HandleSlotRequest(const PartyServices &svc, PokemonParty &party, fr::Entity trainer,
                                 int slot, const fra::Vec3 &landing,
                                 const fra::Vec3 *faceToward = nullptr);

    /// Frozen KO handling for the field Pokémon: keeps it on the ground and steady.
    void HoldFallen(const PartyServices &svc, fr::Entity pokemon);

    /// Recalls the field Pokémon (if any) and gives control back to the trainer. The entity is
    /// removed at the end of the frame. Returns the recalled slot, or -1 if none was on field.
    int RecallActive(const PartyServices &svc, PokemonParty &party, fr::Entity trainer);

    /// Moves the player between the trainer and the field Pokémon, which follows when left.
    void SetControl(const PartyServices &svc, PokemonParty &party, fr::Entity trainer,
                    bool pokemon);

    /// Puts control back on the trainer when the field entity has disappeared unexpectedly.
    void RepairControl(const PartyServices &svc, PokemonParty &party, fr::Entity trainer);
} // namespace PartyOps
