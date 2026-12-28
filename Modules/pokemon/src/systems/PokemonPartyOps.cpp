#include "systems/PokemonPartyOps.hpp"

#include "components/PokemonComponents.hpp"
#include "components/StatusEffectComponents.hpp"
#include "components/TrainerComponents.hpp"
#include "data/Experience.hpp"
#include "data/PokemonCatalog.hpp"
#include "data/StatFormulas.hpp"
#include "systems/PokemonCombatUtil.hpp"
#include "systems/PokemonMovesetUtil.hpp"
#include "systems/PokemonStatCalc.hpp"
#include "systems/WildPhysicsUtil.hpp"

#include "CharacterControllerComponent.hpp"
#include "LocomotionClips.hpp"
#include "LocomotionTuning.hpp"
#include "PartyFollow.hpp"
#include "ThirdPersonCameraComponent.hpp"

#include <Frigga/ECS/Components/AnimatorComponent.hpp>
#include <Frigga/ECS/Components/NameComponent.hpp>
#include <Frigga/ECS/Components/TransformComponent.hpp>
#include <Frigga/ECS/TransformUtil.hpp>
#include <Frigga/Scene/Prefab.hpp>

#include <algorithm>
#include <cstdint>
#include <iterator>

namespace
{
    constexpr float kNoticeSeconds  = 2.5f;

    /// Locomotion clip overrides for a species, taken from its catalog clips. Crouch falls back
    /// to idle/walk and the idle fidget is disabled: the Gen1 GLBs have no matching clips.
    LocomotionClips LocomotionFor(std::string_view speciesId)
    {
        LocomotionClips clips;
        clips.idle      = std::string(ClipFor(speciesId, ClipRole::Idle));
        clips.walk      = std::string(ClipFor(speciesId, ClipRole::Walk));
        clips.run       = std::string(ClipFor(speciesId, ClipRole::Run));
        clips.jumpStart = std::string(ClipFor(speciesId, ClipRole::JumpStart));
        clips.jumpRise  = std::string(ClipFor(speciesId, ClipRole::JumpRise));
        clips.jumpApex  = std::string(ClipFor(speciesId, ClipRole::JumpApex));
        clips.jumpFall  = std::string(ClipFor(speciesId, ClipRole::JumpFall));
        clips.jumpLand  = std::string(ClipFor(speciesId, ClipRole::JumpLand));
        clips.turnLeft  = std::string(ClipFor(speciesId, ClipRole::TurnLeft));
        clips.turnRight = std::string(ClipFor(speciesId, ClipRole::TurnRight));
        clips.startWalk = std::string(ClipFor(speciesId, ClipRole::StartWalk));
        clips.startRun  = std::string(ClipFor(speciesId, ClipRole::StartRun));
        clips.stopWalk  = std::string(ClipFor(speciesId, ClipRole::StopWalk));
        clips.stopRun   = std::string(ClipFor(speciesId, ClipRole::StopRun));
        return clips;
    }

    /// Physical limits only; the AI preferences of the species do not apply to direct control.
    LocomotionTuning TuningFor(const SpeciesDef &species)
    {
        return {species.locomotion.accelMul, species.locomotion.brakeMul,
                species.locomotion.turnMul};
    }

    void Rename(fr::Registry &registry, fr::Entity entity, std::string_view name)
    {
        registry.TryGetComponents<fg::NameComponent>(
            entity, [&](fg::NameComponent &n) { n.name = std::string(name); });
    }

    void SetCameraTarget(fr::Registry &registry, fr::Entity target)
    {
        registry.CreateMutation()->Each([&](fr::Entity, ThirdPersonCameraComponent &camera) {
            camera.target.id = target;
        });
    }

    void SetNotice(PokemonParty &party, std::string text)
    {
        party.notice      = std::move(text);
        party.noticeTimer = kNoticeSeconds;
    }

    /// The trainer is the one the player drives when no Pokémon is out.
    void GiveControlToPokemon(const PartyServices &svc, fr::Entity trainer, fr::Entity pokemon)
    {
        Rename(svc.registry, trainer, PartyOps::kTrainerIdleName);
        Rename(svc.registry, pokemon, PartyOps::kControlledName);
        SetCameraTarget(svc.registry, pokemon);
    }

    void GiveControlToTrainer(const PartyServices &svc, fr::Entity trainer)
    {
        Rename(svc.registry, trainer, PartyOps::kControlledName);
        SetCameraTarget(svc.registry, trainer);
        PokemonCombat::ZeroPlanarVelocity(svc.physics, trainer);
    }

    /// Removes the entity and its physics body. The entity itself goes at the end of the frame,
    /// so it is renamed and stripped of PlayerTag first.
    void Retire(const PartyServices &svc, fr::Entity entity)
    {
        Rename(svc.registry, entity, PartyOps::kRetiringName);
        if(svc.registry.HasComponent<PlayerTag>(entity)) svc.registry.RemoveComponent<PlayerTag>(entity);
        WildPhysics::DestroyCharacter(svc.registry, svc.physics, entity);
        svc.registry.DestroyEntity(entity);
    }

    /// Creates a field entity from a stored member. Prefab and physics are validated; on failure
    /// everything created here is removed and the caller's state is untouched.
    bool SpawnPokemon(const PartyServices &svc, const PartyMember &member, const fra::Vec3 &pos,
                      const fra::Quat &rot, std::string_view name, fr::Entity &out,
                      std::string &error)
    {
        const SpeciesDef *species = FindSpecies(member.identity.speciesId);
        if(species == nullptr)
        {
            error = "Espécie desconhecida.";
            return false;
        }
        if(!svc.assets || !svc.scene || !svc.physics)
        {
            error = "Recursos indisponíveis.";
            return false;
        }

        // Party data saved before a species gained default moves may have empty slots.
        PokemonMoveset moveset = member.moveset;
        PokemonMovesets::FillEmpty(moveset, member.identity.speciesId);

        const fr::Entity pokemon = svc.registry.CreateEntity(
            fg::NameComponent {.name = std::string(name)},
            fg::TransformComponent {.position = pos, .rotation = rot}, member.identity, member.ivs,
            member.stats, member.types, member.vitals, moveset, PokemonCombatState {},
            PokemonStatus {}, member.effects, PokemonTeam {.team = PokemonTeamId::kPlayer},
            PlayerTag {}, LocomotionFor(member.identity.speciesId),
            TuningFor(*species));
        svc.registry.ExecuteTasks();

        fr::Entity visual = fr::NullEntity;
        if(!fg::Prefab::Load(*svc.assets, *svc.scene, species->prefab, pokemon, visual) ||
           visual == fr::NullEntity)
        {
            svc.registry.DestroyEntity(pokemon);
            error = "Modelo indisponível.";
            return false;
        }

        // Keep the prefab's authored scale (per-species size).
        svc.registry.TryGetComponents<fg::TransformComponent>(visual, [&](fg::TransformComponent &t) {
            t.position = {};
            t.rotation = fra::Quat(0, 0, 0, 1);
        });
        fg::TransformUtil::MarkDirty(svc.registry, visual);
        svc.registry.TryGetComponents<fg::AnimatorComponent>(visual, [&](fg::AnimatorComponent &a) {
            a.useGpu   = true;
            a.playing  = true;
            a.loop     = true;
            a.clipName = std::string(ClipFor(member.identity.speciesId, ClipRole::Idle));
        });

        if(!WildPhysics::AttachCharacter(svc.registry, svc.physics, pokemon,
                                         PartyFollow::kLayer))
        {
            WildPhysics::DestroyCharacter(svc.registry, svc.physics, pokemon);
            svc.registry.DestroyEntity(pokemon);
            error = "Física indisponível.";
            return false;
        }

        out = pokemon;
        return true;
    }

    /// Clears every leech link that touches @p entity, in both directions.
    void ClearLinks(fr::Registry &registry, fr::Entity entity)
    {
        const auto id = static_cast<std::int64_t>(entity);
        registry.CreateMutation()->Each([&](fr::Entity other, PokemonStatus &status) {
            if(other == entity)
            {
                status = PokemonStatus {};
                return;
            }
            if(status.leechSeedSource == id)
            {
                status.leechSeeded     = false;
                status.leechSeedTimer  = 0.0f;
                status.leechSeedTick   = 0.0f;
                status.leechSeedSource = -1;
            }
            if(status.leechSeedTarget == id)
            {
                status.leechSeeding      = false;
                status.leechSeedingTimer = 0.0f;
                status.leechSeedTarget   = -1;
            }
        });
    }

    void StoreMember(const PartyServices &svc, PartyMember &member, fr::Entity pokemon)
    {
        auto &registry = svc.registry;

        registry.TryGetComponents<PokemonIdentity>(pokemon,
                                                   [&](PokemonIdentity &v) { member.identity = v; });
        registry.TryGetComponents<PokemonIVs>(pokemon, [&](PokemonIVs &v) { member.ivs = v; });
        registry.TryGetComponents<PokemonStats>(pokemon, [&](PokemonStats &v) { member.stats = v; });
        registry.TryGetComponents<PokemonTypes>(pokemon, [&](PokemonTypes &v) { member.types = v; });
        registry.TryGetComponents<PokemonVitals>(pokemon, [&](PokemonVitals &v) { member.vitals = v; });
        registry.TryGetComponents<PokemonMoveset>(pokemon,
                                                  [&](PokemonMoveset &v) { member.moveset = v; });
        registry.TryGetComponents<PokemonEffects>(pokemon, [&](PokemonEffects &fx) {
            member.effects.active.clear();
            for(const StatusEffectInstance &effect : fx.active)
            {
                if(!StatusEffectInfoFor(effect.kind).clearsOnSwitch)
                {
                    member.effects.active.push_back(effect);
                }
            }
        });
        ClearLinks(registry, pokemon);

        const bool fainted = member.vitals.knockedOut || member.vitals.hp <= 0.0f;
        member.vitals.knockedOut = fainted;
        if(fainted)
        {
            member.vitals.hp = 0.0f;
            member.state     = PartySlotState::KnockedOut;
        }
        else
        {
            member.state = PartySlotState::Available;
        }
    }

    /// Copies the live field entity into the slot it came from, then clears the field state.
    void StoreActive(const PartyServices &svc, PokemonParty &party, fr::Entity pokemon)
    {
        if(party.activeSlot < 0 || party.activeSlot >= static_cast<std::int64_t>(PokemonParty::kSlotCount))
        {
            return;
        }
        PartyMember &member = party.slots[static_cast<std::size_t>(party.activeSlot)];
        StoreMember(svc, member, pokemon);
        party.activeSlot = -1;
        party.koTimer    = 0.0f;
    }

    /// Releases @p slot, replacing any Pokémon already out. Released at a wild it is handed to
    /// the player for the battle; otherwise it follows the trainer.
    bool Summon(const PartyServices &svc, PokemonParty &party, fr::Entity trainer, int slot,
                const fra::Vec3 &pos, const fra::Vec3 *faceToward, fr::Entity &pokemon,
                std::string &error)
    {
        PartyMember &member = party.slots[static_cast<std::size_t>(slot)];
        if(member.state != PartySlotState::Available)
        {
            error = "Esse Pokémon não está disponível.";
            return false;
        }

        const auto       pose = fg::TransformUtil::GetWorldPose(svc.registry, trainer);
        fra::Quat        facing = pose.rotation;
        if(faceToward)
        {
            const fra::Vec3 to {faceToward->x - pos.x, 0.0f, faceToward->z - pos.z};
            if(fra::Length(to) > 0.001f)
                facing = fra::AngleAxis(std::atan2(to.x, to.z), fra::Vec3(0.0f, 1.0f, 0.0f));
        }
        const fr::Entity previous =
            party.pokemonOut() ? PartyOps::FindActive(svc.registry) : fr::NullEntity;
        pokemon                = fr::NullEntity;
        member.state           = PartySlotState::Switching;
        if(!SpawnPokemon(svc, member, pos, facing, PartyOps::kPendingName, pokemon, error))
        {
            member.state = PartySlotState::Available;
            return false;
        }

        if(previous != fr::NullEntity)
        {
            StoreActive(svc, party, previous);
            Retire(svc, previous);
        }
        member.state     = PartySlotState::Active;
        party.activeSlot = slot;
        party.koTimer    = 0.0f;
        party.controllingPokemon = faceToward != nullptr;
        if(party.controllingPokemon)
        {
            svc.physics->MoveCharacter(trainer, fra::Vec3(0.0f));
            GiveControlToPokemon(svc, trainer, pokemon);
        }
        else
        {
            Rename(svc.registry, pokemon, PartyFollow::kName);
        }
        return true;
    }

} // namespace

namespace PartyOps
{
    fr::Entity FindTrainer(fr::Registry &registry)
    {
        const auto trainer = registry.CreateQuery()->First<TrainerTag>();
        return trainer.has_value() ? trainer.value() : fr::NullEntity;
    }

    fr::Entity FindActive(fr::Registry &registry)
    {
        const auto active = registry.CreateQuery()->First<PlayerTag>();
        return active.has_value() ? active.value() : fr::NullEntity;
    }

    bool LoadParty(fr::Registry &registry, fr::Entity trainer, PokemonParty &out)
    {
        bool found = false;
        registry.TryGetComponents<PokemonParty>(trainer, [&](PokemonParty &party) {
            out   = party;
            found = true;
        });
        return found;
    }

    void StoreParty(fr::Registry &registry, fr::Entity trainer, const PokemonParty &party)
    {
        registry.TryGetComponents<PokemonParty>(trainer, [&](PokemonParty &stored) { stored = party; });
    }

    void SeedStarterTeam(PokemonParty &party)
    {
        struct Starter
        {
            std::string_view species;
            std::int64_t     level;
        };
        // Moves come from each species' "moves" list in pokemon.json.
        static const Starter kStarters[] = {
            {"bulbasaur", 10},
            {"charmander", 12},
            {"squirtle", 8},
            {"pidgey", 9},
        };

        for(std::size_t i = 0; i < std::size(kStarters) && i < PokemonParty::kSlotCount; ++i)
        {
            const Starter &starter = kStarters[i];
            PartyMember   &member  = party.slots[i];
            member                 = PartyMember {};
            member.identity.speciesId = std::string(starter.species);
            member.identity.level     = starter.level;
            member.identity.experience = Experience::ForLevel(starter.level);
            member.moveset            = PokemonMovesets::ForSpecies(starter.species);

            const SpeciesDef *species =
                PokemonStatCalc::Recalculate(member.identity, member.ivs, member.stats, member.types);
            if(species == nullptr)
            {
                member.state = PartySlotState::Empty;
                continue;
            }

            const int level            = static_cast<int>(member.identity.level);
            member.vitals.maxHp        = static_cast<float>(member.stats.hp);
            member.vitals.hp           = member.vitals.maxHp;
            member.vitals.maxStamina   = CalcMaxStamina(species->baseStamina, level);
            member.vitals.stamina      = member.vitals.maxStamina;
            member.vitals.initialized  = true;
            member.vitals.knockedOut   = false;
            member.state               = PartySlotState::Available;
        }
    }

    std::string DisplayName(const PartyMember &member)
    {
        if(!member.identity.nickname.empty())
        {
            return member.identity.nickname;
        }
        if(const SpeciesDef *species = FindSpecies(member.identity.speciesId))
        {
            if(!species->displayName.empty())
            {
                return species->displayName;
            }
        }
        return member.identity.speciesId;
    }

    static bool EmptySlot(const PartyMember &member) { return member.state == PartySlotState::Empty; }

    void Capture(const PartyServices &svc, PokemonParty &party, fr::Entity target)
    {
        if(!party.trainerControlled()) return;
        auto slot = std::ranges::find_if(party.slots, EmptySlot);
        if(slot == party.slots.end()) return SetNotice(party, "Equipe cheia.");
        if(target == fr::NullEntity || !svc.registry.HasComponent<WildPokemonAI>(target))
            return SetNotice(party, "A bola não acertou nenhum Pokémon.");
        PokemonVitals vitals;
        svc.registry.TryGetComponents<PokemonVitals>(target, [&](PokemonVitals &v) { vitals = v; });
        if(vitals.knockedOut || vitals.hp <= 0.f) return SetNotice(party, "Pokémon desmaiado.");
        StoreMember(svc, *slot, target);
        if(slot->identity.nickname.starts_with("Wild ")) slot->identity.nickname.clear();
        Retire(svc, target);
        SetNotice(party, DisplayName(*slot) + " entrou para a equipe!");
    }

    fr::Entity HandleSlotRequest(const PartyServices &svc, PokemonParty &party, fr::Entity trainer,
                                 int slot, const fra::Vec3 &landing, const fra::Vec3 *faceToward)
    {
        if(!party.trainerControlled() || slot < 0 || slot >= static_cast<int>(PokemonParty::kSlotCount))
        {
            return fr::NullEntity;
        }
        if(party.switchTimer > 0.0f)
        {
            SetNotice(party, "Aguarde antes de trocar novamente.");
            return fr::NullEntity;
        }

        const PartyMember &member = party.slots[static_cast<std::size_t>(slot)];
        const std::string  name   = DisplayName(member);
        switch(member.state)
        {
        case PartySlotState::Empty:
            SetNotice(party, "Posição vazia.");
            return fr::NullEntity;
        case PartySlotState::KnockedOut:
            SetNotice(party, "K.O. Use a máquina de cura.");
            return fr::NullEntity;
        case PartySlotState::Switching:
            return fr::NullEntity;
        case PartySlotState::Active:
            RecallActive(svc, party, trainer);
            party.switchTimer = party.switchCooldown;
            SetNotice(party, "Recolhido: " + name);
            return fr::NullEntity;
        default:
            break;
        }

        std::string error;
        fr::Entity  pokemon = fr::NullEntity;
        if(Summon(svc, party, trainer, slot, landing, faceToward, pokemon, error))
        {
            party.switchTimer = party.switchCooldown;
            SetNotice(party, "Liberado: " + name);
            return pokemon;
        }
        SetNotice(party, error.empty() ? "Não foi possível trocar." : error);
        return fr::NullEntity;
    }

    void HoldFallen(const PartyServices &svc, fr::Entity pokemon)
    {
        PokemonCombat::SetLocomotionLocked(svc.registry, pokemon, true);
        PokemonCombat::ZeroPlanarVelocity(svc.physics, pokemon);
    }

    int RecallActive(const PartyServices &svc, PokemonParty &party, fr::Entity trainer)
    {
        const int           slot   = static_cast<int>(party.activeSlot);
        const fr::Entity    active = FindActive(svc.registry);
        if(active != fr::NullEntity)
        {
            StoreActive(svc, party, active);
            Retire(svc, active);
        }
        else if(slot >= 0)
        {
            party.slots[static_cast<std::size_t>(slot)].state = PartySlotState::Available;
            party.activeSlot = -1;
            party.koTimer    = 0.0f;
        }
        party.controllingPokemon = false;
        GiveControlToTrainer(svc, trainer);
        return slot;
    }

    void SetControl(const PartyServices &svc, PokemonParty &party, fr::Entity trainer,
                    bool pokemon)
    {
        const fr::Entity active = party.pokemonOut() ? FindActive(svc.registry) : fr::NullEntity;
        if(active == fr::NullEntity || pokemon == party.controllingPokemon) return;
        if(pokemon)
        {
            bool fainted = false;
            svc.registry.TryGetComponents<PokemonVitals>(
                active, [&](PokemonVitals &v) { fainted = v.knockedOut || v.hp <= 0.f; });
            if(fainted) return SetNotice(party, "Pokémon desmaiado.");
            svc.physics->MoveCharacter(trainer, fra::Vec3(0.0f));
            GiveControlToPokemon(svc, trainer, active);
        }
        else
        {
            Rename(svc.registry, active, PartyFollow::kName);
            PokemonCombat::ZeroPlanarVelocity(svc.physics, active);
            GiveControlToTrainer(svc, trainer);
        }
        party.controllingPokemon = pokemon;
    }

    void RepairControl(const PartyServices &svc, PokemonParty &party, fr::Entity trainer)
    {
        if(party.activeSlot >= 0 && FindActive(svc.registry) == fr::NullEntity)
        {
            RecallActive(svc, party, trainer);
        }
    }
} // namespace PartyOps
