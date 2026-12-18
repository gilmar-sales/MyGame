#include <gtest/gtest.h>
#include "systems/HealingMachine.hpp"

TEST(HealingMachineSpec, RestoresReservesAndRevivesFaintedMembers)
{
    PokemonParty party;
    auto &injured = party.slots.front();
    injured.state = PartySlotState::Available;
    injured.vitals.hp = 8.f;
    injured.vitals.maxHp = 65.f;
    injured.vitals.maxStamina = 81.f;
    injured.effects.active.emplace_back();

    auto &fallen = party.slots.back();
    fallen.state = PartySlotState::KnockedOut;
    fallen.vitals.knockedOut = true;
    fallen.vitals.maxHp = 44.f;
    fallen.identity.nickname = "Lua";

    HealParty(party);

    EXPECT_EQ(injured.vitals.hp, 65.f);
    EXPECT_EQ(injured.vitals.stamina, 81.f);
    EXPECT_TRUE(injured.effects.active.empty());
    EXPECT_EQ(fallen.state, PartySlotState::Available);
    EXPECT_FALSE(fallen.vitals.knockedOut);
    EXPECT_EQ(fallen.vitals.hp, 44.f);
    EXPECT_EQ(fallen.identity.nickname, "Lua");
    EXPECT_EQ(party.slots[1].state, PartySlotState::Empty);
}
