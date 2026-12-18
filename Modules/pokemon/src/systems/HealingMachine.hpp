#pragma once

#include "components/PokemonParty.hpp"

struct HealingMachine
{
    float radius = 2.5f;
};

inline void HealParty(PokemonParty &party)
{
    for(auto &member : party.slots)
    {
        if(member.state != PartySlotState::Available && member.state != PartySlotState::KnockedOut)
        {
            continue;
        }
        member.state = PartySlotState::Available;
        member.vitals.knockedOut = false;
        member.vitals.hp = member.vitals.maxHp;
        member.vitals.stamina = member.vitals.maxStamina;
        member.effects.active.clear();
    }
}
