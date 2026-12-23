#include "systems/StaminaRegenSystem.hpp"

#include "components/PokemonComponents.hpp"

#include "components/TrainerComponents.hpp"
#include <CharacterControllerComponent.hpp>
#include <algorithm>

StaminaRegenSystem::StaminaRegenSystem(const skr::Arc<fr::Registry> &registry)
    : fr::System(registry)
{
}

void StaminaRegenSystem::Update(float deltaTime)
{
    if(deltaTime <= 0.0f)
    {
        return;
    }

    mRegistry->CreateMutation()->Each(
        [&](fr::Entity, TrainerVitals &trainer, CharacterControllerComponent &controller) {
            controller.movementStamina.Settle(trainer.stamina, trainer.maxStamina, 10.f, deltaTime);
        });

    mRegistry->CreateMutation()->Each(
        [&](fr::Entity entity, PokemonVitals &vitals, PokemonCombatState &combat) {
            if(vitals.knockedOut)
                return;
            const float regen = combat.phase == 0 ? vitals.staminaRegenPerSec : 0.f;
            if(mRegistry->HasComponent<CharacterControllerComponent>(entity))
            {
                mRegistry->TryGetComponents<CharacterControllerComponent>(
                    entity, [&](CharacterControllerComponent &controller) {
                        controller.movementStamina.Settle(vitals.stamina, vitals.maxStamina, regen, deltaTime);
                    });
            }
            else
                vitals.stamina = std::min(vitals.maxStamina, vitals.stamina + regen * deltaTime);
        });
}
