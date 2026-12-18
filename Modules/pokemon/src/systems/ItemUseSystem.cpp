#include "ThirdPersonCameraComponent.hpp"
#include "systems/ItemUseSystem.hpp"
#include "systems/Inventory.hpp"
#include "systems/PokemonPartyOps.hpp"

ItemUseSystem::ItemUseSystem(const skr::Arc<fr::Registry> &registry,
                             const skr::Arc<fg::Input> &input)
    : fr::System(registry), mInput(input)
{
}

void ItemUseSystem::Update(float)
{
    if(!mInput)
    {
        return;
    }

    const auto trainer = PartyOps::FindTrainer(*mRegistry);
    if(trainer == fr::NullEntity) return;

    const bool modifier = mInput->IsDown("ReleaseModifier");
    mRegistry->TryGetComponents<PokemonInventory>(trainer, [&](PokemonInventory &bag) {
        Bag::Request request = Bag::Request::None;
        if(bag.pointer.pending)
        {
            request = Bag::Click(bag, bag.pointer.pressed, bag.pointer.released);
            bag.pointer = {};
        }
        if(mInput->WasPressed("Bag") || request == Bag::Request::Toggle)
        {
            if(!bag.open) bag.restoreCursorLock = mInput->IsCursorLocked();
            bag.open = !bag.open;
            mInput->SetCursorLocked(!bag.open && bag.restoreCursorLock);
            mRegistry->CreateMutation()->Each([&](fr::Entity, ThirdPersonCameraComponent &camera) {
                camera.inputBlocked = bag.open;
            });
            bag.pointer = {};
            bag.feedback.clear();
            bag.mode = Bag::Mode::Browse;
            return;
        }

        Bag::Stack *item = nullptr;
        if(bag.open)
        {
            if(request == Bag::Request::Use)
                item = &bag.slots[bag.pocket][bag.cursor];
            else if(modifier || bag.pointer.pressed.control != Bag::Control::None) return;
            else
            {
                if(mInput->WasPressed("BagOptions"))
                {
                    Bag::Options(bag);
                    return;
                }
                Bag::Navigate(bag, mInput->WasPressed("BagRight") - mInput->WasPressed("BagLeft"),
                                   mInput->WasPressed("BagDown") - mInput->WasPressed("BagUp"));
                if(!mInput->WasPressed("BagUse")) return;
                if(bag.mode != Bag::Mode::Browse)
                {
                    Bag::ConfirmAction(bag);
                    return;
                }
                item = &bag.slots[bag.pocket][bag.cursor];
            }
        }
        else if(mInput->WasPressed("UsePotion"))
            item = Bag::Find(bag, Bag::Id::Potion);
        else if(mInput->WasPressed("UseOranBerry") || (!modifier && mInput->WasPressed("OranShortcut")))
            item = Bag::Find(bag, Bag::Id::Oran);
        else if(mInput->WasPressed("UseStaminaBerry") || (!modifier && mInput->WasPressed("StaminaShortcut")))
            item = Bag::Find(bag, Bag::Id::Stamina);

        if(!item) return;
        const auto active = PartyOps::FindActive(*mRegistry);
        if(active == fr::NullEntity ||
           !mRegistry->TryGetComponents<PokemonVitals>(active, [&](PokemonVitals &vitals) {
               bag.feedback = Bag::Use(*item, &vitals);
           }))
        {
            bag.feedback = Bag::Use(*item, nullptr);
        }
    });
}
