#include <gtest/gtest.h>
#include "systems/Inventory.hpp"

using namespace Bag;

TEST(InventorySpec, WrapsAcrossEmptySlotsAndPockets)
{
    PokemonInventory bag;
    Navigate(bag, -1, 0);
    EXPECT_EQ(bag.pocket, Berries);
    Navigate(bag, 0, -1);
    EXPECT_EQ(bag.cursor, capacity - 1);
    Navigate(bag, 1, 0);
    EXPECT_EQ(bag.pocket, Items);
    EXPECT_EQ(bag.cursor, 0);
}

TEST(InventorySpec, StacksBeforeUsingEmptySlotsAndReturnsOverflow)
{
    PokemonInventory bag;
    auto &slots = bag.slots[Items];
    std::swap(slots[0], slots[2]);
    EXPECT_EQ(Add(bag, Id::Potion, 100), 0);
    EXPECT_EQ(slots[2].count, 99);
    EXPECT_EQ(slots[0].count, 4);
    EXPECT_EQ(Add(bag, Id::SuperPotion, 99 * (capacity - 2) + 3), 3);
    EXPECT_EQ(Add(bag, Id::Potion, 100), 5);
    EXPECT_EQ(Add(bag, Id::Ball, 1), 0);
    EXPECT_EQ(bag.slots[Balls][0].count, 1);
}

TEST(InventorySpec, SplitMoveSwapCombineAndOrganize)
{
    PokemonInventory bag;
    auto &slots = bag.slots[Items];
    Options(bag);
    Navigate(bag, 0, 1);
    ConfirmAction(bag);
    ASSERT_EQ(bag.mode, Mode::Split);
    ConfirmAction(bag);
    EXPECT_EQ(slots[0].count, 3);
    Navigate(bag, 0, 1);
    ConfirmAction(bag);
    EXPECT_EQ(slots[0].count, 2);
    EXPECT_EQ(slots[1].count, 1);
    Options(bag);
    ConfirmAction(bag);
    Navigate(bag, 0, -1);
    ConfirmAction(bag);
    EXPECT_EQ(slots[0].count, 3);
    EXPECT_EQ(slots[1].id, Id::Empty);
    Add(bag, Id::SuperPotion, 2);
    Options(bag);
    ConfirmAction(bag);
    Navigate(bag, 0, 1);
    ConfirmAction(bag);
    EXPECT_EQ(slots[0].id, Id::SuperPotion);
    EXPECT_EQ(Find(bag, Id::Potion), &slots[1]);
    Organize(bag);
    EXPECT_EQ(slots[0].id, Id::Potion);
    EXPECT_EQ(slots[1].count, 2);
}

TEST(InventorySpec, DiscardRequiresConfirmationAndProtectsKeyItems)
{
    PokemonInventory bag;
    Options(bag);
    Navigate(bag, 0, -1);
    ConfirmAction(bag);
    ASSERT_EQ(bag.mode, Mode::Discard);
    Options(bag);
    EXPECT_NE(Find(bag, Id::Potion), nullptr);
    Options(bag);
    Navigate(bag, 0, -1);
    ConfirmAction(bag);
    ConfirmAction(bag);
    EXPECT_EQ(Find(bag, Id::Potion), nullptr);
    EXPECT_EQ(Add(bag, Id::Map, 2), 1);
    EXPECT_EQ(Add(bag, Id::Map, 1), 1);
    Navigate(bag, 1, 0);
    Options(bag);
    Navigate(bag, 0, -1);
    ConfirmAction(bag);
    EXPECT_EQ(bag.mode, Mode::Actions);
    EXPECT_EQ(bag.slots[KeyItems][0].count, 1);
}

TEST(InventorySpec, OnlyConsumesEffectiveItemsAndFreesLastSlot)
{
    PokemonVitals target;
    target.maxHp = target.hp = 100;
    Stack stack {Id::SuperPotion, 1};
    Use(stack, nullptr);
    Use(stack, &target);
    target.hp = 5;
    target.knockedOut = true;
    Use(stack, &target);
    EXPECT_EQ(stack.count, 1);
    target.knockedOut = false;
    Use(stack, &target);
    EXPECT_EQ(target.hp, 85);
    EXPECT_EQ(stack.id, Id::Empty);
    EXPECT_EQ(stack.count, 0);
    Stack berry {Id::Stamina, 2};
    target.stamina = 90;
    Use(berry, &target);
    EXPECT_EQ(target.stamina, 100);
    EXPECT_EQ(berry.count, 1);
}

TEST(InventorySpec, MouseSelectsWithoutUsingAndDragsWithinPocket)
{
    PokemonInventory bag;
    bag.open = true;
    const Target fruit {Control::Pocket, Berries};
    const Target first {Control::Slot, 0};
    const Target second {Control::Slot, 1};
    const Target empty {Control::Slot, 11};
    const Target use {Control::Confirm};
    Click(bag, fruit, fruit);
    EXPECT_EQ(bag.pocket, Berries);
    EXPECT_EQ(Click(bag, second, second), Request::None);
    EXPECT_EQ(bag.cursor, 1);
    EXPECT_EQ(Click(bag, use, use), Request::Use);
    Click(bag, first, {});
    EXPECT_EQ(bag.slots[Berries][0].count, 2);
    Click(bag, first, second);
    EXPECT_EQ(bag.slots[Berries][0].id, Id::Stamina);
    Click(bag, second, empty);
    EXPECT_EQ(bag.slots[Berries][11].id, Id::Oran);
    EXPECT_EQ(bag.slots[Berries][1].id, Id::Empty);
    Click(bag, empty, fruit);
    EXPECT_EQ(bag.slots[Berries][11].count, 2);
}

TEST(InventorySpec, MouseSplitMergeAndDiscardConfirmation)
{
    PokemonInventory bag;
    bag.open = true;
    const Target options {Control::Options};
    const Target split {Control::Action, 1};
    const Target discard {Control::Action, 3};
    const Target confirm {Control::Confirm};
    const Target first {Control::Slot, 0};
    const Target last {Control::Slot, 11};
    Click(bag, options, options);
    Click(bag, split, split);
    Click(bag, last, last);
    EXPECT_EQ(bag.slots[Items][11].count, 1);
    Click(bag, last, first);
    EXPECT_EQ(bag.slots[Items][0].count, 3);
    Click(bag, options, options);
    Click(bag, discard, discard);
    Click(bag, last, last);
    Click(bag, confirm, {});
    EXPECT_EQ(bag.mode, Mode::Discard);
    EXPECT_EQ(bag.slots[Items][0].count, 3);
    Click(bag, options, options);
    EXPECT_EQ(bag.mode, Mode::Browse);
    Click(bag, options, options);
    Click(bag, discard, discard);
    Click(bag, confirm, confirm);
    EXPECT_EQ(bag.slots[Items][0].id, Id::Empty);
}
