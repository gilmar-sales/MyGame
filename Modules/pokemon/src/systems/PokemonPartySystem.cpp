#include "systems/Inventory.hpp"
#include "systems/PokemonPartySystem.hpp"

#include "components/PokemonComponents.hpp"
#include "components/PokemonParty.hpp"
#include "components/TrainerComponents.hpp"
#include "data/PokemonCatalog.hpp"
#include "systems/PokemonPartyOps.hpp"
#include "systems/HealingMachine.hpp"
#include <Frigga/ECS/TransformUtil.hpp>

#include "CharacterControllerComponent.hpp"

#include <Frigga/ECS/Components/NameComponent.hpp>

#include <algorithm>
#include <cstdio>
#include <cstdint>
#include <string>

namespace
{
    constexpr float kNoticeSeconds = 2.5f;

    void Notify(PokemonParty &party, std::string text)
    {
        party.notice      = std::move(text);
        party.noticeTimer = kNoticeSeconds;
    }

    void CollectItems(fr::Registry &registry, fr::Entity trainer, PokemonParty &party)
    {
        const auto position = fg::TransformUtil::GetWorldPose(registry, trainer).position;
        registry.CreateMutation()->Each([&](fr::Entity entity, ItemPickup &pickup) {
            if(entity == trainer || pickup.item <= 0 || pickup.item >= static_cast<int>(Bag::Id::Count)
               || pickup.quantity <= 0 || pickup.quantity > 99) return;
            const auto center = fg::TransformUtil::GetWorldPose(registry, entity).position;
            if(fra::Distance(position, center) > pickup.radius) return;
            registry.TryGetComponents<PokemonInventory>(trainer, [&](PokemonInventory &bag) {
                if(bag.open) return;
                const auto id = static_cast<Bag::Id>(pickup.item);
                const int left = Bag::Add(bag, id, pickup.quantity);
                if(left == pickup.quantity)
                {
                    if(!party.noticeTimer)
                        Notify(party, Bag::Info(id).pocket == Bag::KeyItems ? "Item já guardado." : "Bolso cheio.");
                    return;
                }
                Notify(party, "+" + std::to_string(pickup.quantity - left) + " " + Bag::Info(id).name);
                pickup.quantity = left;
                if(!left) registry.DestroyEntity(entity);
            });
        });
    }

    bool InRange(fr::Registry &registry, fr::Entity trainer)
    {
        const auto position = fg::TransformUtil::GetWorldPose(registry, trainer).position;
        bool nearby = false;
        registry.CreateMutation()->Each([&](fr::Entity entity, HealingMachine &machine) {
            const auto center = fg::TransformUtil::GetWorldPose(registry, entity).position;
            nearby |= fra::Distance(position, center) <= machine.radius;
        });
        return nearby;
    }
} // namespace

PokemonPartySystem::PokemonPartySystem(const skr::Arc<fr::Registry>& registry,
                                       const skr::Arc<fg::Input>& input,
                                       const skr::Arc<fg::AssetRegistry>& assets,
                                       const skr::Arc<fg::Scene>& scene,
                                       const skr::Arc<fg::Physics>& physics)
    : fr::System(registry), mInput(input), mAssets(assets), mScene(scene), mPhysics(physics)
{
    if(assets)
    {
        std::string error;
        if(!LoadSpeciesCatalog(assets->ResourcesRoot(), &error))
        {
            std::fprintf(stderr, "[pokemon] species catalog: %s\n", error.c_str());
        }
    }
}

void PokemonPartySystem::attachTrainer()
{
    // The trainer is the character that starts in control, before any Pokémon exists.
    fr::Entity trainer = fr::NullEntity;
    mRegistry->CreateMutation()->Each([&](fr::Entity entity, fg::NameComponent &name,
                                          CharacterControllerComponent &) {
        if(trainer == fr::NullEntity && (name.name == "Player" || name.name == "Red") &&
           !mRegistry->HasComponent<PokemonVitals>(entity))
        {
            trainer = entity;
        }
    });
    if(trainer == fr::NullEntity)
    {
        return;
    }

    PokemonParty party;
    PartyOps::SeedStarterTeam(party);
    mRegistry->AddComponents(trainer, TrainerTag {}, TrainerIdentity {}, TrainerVitals {},
                             PokemonInventory {}, party);
    mRegistry->ExecuteTasks();
}

void PokemonPartySystem::Update(float deltaTime)
{
    if(deltaTime <= 0.0f || !mPhysics)
    {
        return;
    }

    if(PartyOps::FindTrainer(*mRegistry) == fr::NullEntity)
    {
        attachTrainer();
        return;
    }

    const fr::Entity trainer = PartyOps::FindTrainer(*mRegistry);
    PokemonParty     party;
    if(!PartyOps::LoadParty(*mRegistry, trainer, party))
    {
        return;
    }

    const PartyServices services {*mRegistry, mPhysics, mAssets, mScene};

    party.switchTimer = std::max(0.0f, party.switchTimer - deltaTime);
    if(party.noticeTimer > 0.0f)
    {
        party.noticeTimer = std::max(0.0f, party.noticeTimer - deltaTime);
        if(party.noticeTimer <= 0.0f)
        {
            party.notice.clear();
        }
    }

    // If the field entity vanished, return control to the trainer instead of leaving it stuck.
    PartyOps::RepairControl(services, party, trainer);

    if(party.activeSlot >= 0)
    {
        const fr::Entity active = PartyOps::FindActive(*mRegistry);
        bool              fainted = false;
        mRegistry->TryGetComponents<PokemonVitals>(
            active, [&](PokemonVitals &vitals) { fainted = vitals.knockedOut; });

        if(fainted)
        {
            // Hold the fallen Pokémon on the ground while the countdown runs, then recall it.
            if(party.koTimer <= 0.0f)
            {
                party.koTimer = party.koRecallDelay;
            }
            PartyOps::HoldFallen(services, active);
            party.koTimer -= deltaTime;
            if(party.koTimer <= 0.0f)
            {
                party.koTimer  = 0.0f;
                const auto &member = party.slots[static_cast<std::size_t>(party.activeSlot)];
                const std::string name = PartyOps::DisplayName(member);
                PartyOps::RecallActive(services, party, trainer);
                Notify(party, name + " desmaiou e voltou à equipe.");
            }
        }
        else
        {
            party.koTimer = 0.0f;
        }
    }

    if(party.trainerControlled()) CollectItems(*mRegistry, trainer, party);
    party.nearHealingMachine = party.trainerControlled() && InRange(*mRegistry, trainer);
    if(party.nearHealingMachine && mInput && mInput->WasPressed("HealParty"))
    {
        // The one following goes back to its ball to be healed with the rest.
        if(party.pokemonOut()) PartyOps::RecallActive(services, party, trainer);
        HealParty(party);
        Notify(party, "Equipe curada!");
    }

    PartyOps::StoreParty(*mRegistry, trainer, party);
}
