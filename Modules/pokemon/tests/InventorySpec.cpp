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
    EXPECT_EQ(bag.slots[Balls][0].count, 21);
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

TEST(InventorySpec, StarterBallsCycleAcrossTypesAndSkipEmptyStacks)
{
    PokemonInventory bag;
    EXPECT_EQ(SelectBall(bag, 0).count, 20);
    EXPECT_EQ(SelectBall(bag, 1).id, Id::GreatBall);
    EXPECT_EQ(SelectBall(bag, 0).count, 10);
    EXPECT_EQ(SelectBall(bag, 1).id, Id::UltraBall);
    EXPECT_EQ(SelectBall(bag, 0).count, 5);
    EXPECT_EQ(SelectBall(bag, 1).id, Id::Ball);
    EXPECT_EQ(SelectBall(bag, -1).id, Id::UltraBall);
    // Scrolling back over a depleted Great Ball continues to the Poké Ball.
    bag.slots[Balls][1] = {};
    EXPECT_EQ(SelectBall(bag, -1).id, Id::Ball);
    bag.slots[Balls][1] = {Id::GreatBall, 10};
    ASSERT_TRUE(SpendBall(bag, Id::UltraBall));
    bag.slots[Balls][2] = {};
    EXPECT_FALSE(SpendBall(bag, Id::UltraBall));
    bag.slots[Balls][0].count = 1;
    bag.slots[Balls][4] = {Id::Ball, 19};
    EXPECT_EQ(SelectBall(bag, 0).count, 20);
    EXPECT_TRUE(SpendBall(bag, Id::Ball));
    EXPECT_EQ(SelectBall(bag, 0).count, 19);
    for(int i = 0; i < 19; ++i) ASSERT_TRUE(SpendBall(bag, Id::Ball));
    EXPECT_FALSE(SpendBall(bag, Id::Ball));
    EXPECT_EQ(SelectBall(bag, 0).id, Id::GreatBall);
    EXPECT_EQ(SelectBall(bag, 1).id, Id::GreatBall);
    EXPECT_EQ(SelectBall(bag, -1).count, 10);
    bag.slots[Balls] = {};
    EXPECT_EQ(SelectBall(bag, 1).id, Id::Empty);
    EXPECT_FALSE(SpendBall(bag, Id::Empty));
    EXPECT_FALSE(SpendBall(bag, Id::Potion));
}

TEST(InventorySpec, BetterBallsAndLowerHealthImproveCatchChance)
{
    EXPECT_GT(CatchChance(Id::GreatBall, 80, 100), CatchChance(Id::Ball, 80, 100));
    EXPECT_GT(CatchChance(Id::UltraBall, 80, 100), CatchChance(Id::GreatBall, 80, 100));
    EXPECT_GT(CatchChance(Id::Ball, 10, 100), CatchChance(Id::Ball, 100, 100));
    EXPECT_LE(CatchChance(Id::GreatBall, 1, 100), 1.f);
}

TEST(InventorySpec, CaptureBalancesHealthLevelAndStrongestActiveStatus)
{
    EXPECT_FLOAT_EQ(CatchChance(Id::Ball, 100, 100), .15f);
    EXPECT_FLOAT_EQ(CatchChance(Id::GreatBall, 100, 100), .225f);
    EXPECT_FLOAT_EQ(CatchChance(Id::UltraBall, 100, 100), .3f);
    EXPECT_FLOAT_EQ(CatchChance(Id::Ball, 50, 100), .5f);
    EXPECT_FLOAT_EQ(CatchChance(Id::Ball, 0, 100), 0.f);
    EXPECT_FLOAT_EQ(CatchChance(Id::GreatBall, 1, 100, 10, 1.5f), .97f);
    EXPECT_LT(CatchChance(Id::Ball, 50, 100, 50), CatchChance(Id::Ball, 50, 100, 10));
    PokemonEffects effects;
    effects.active.push_back({.kind = StatusEffectKind::Poison, .remaining = 1.f});
    EXPECT_FLOAT_EQ(StatusBonus(effects, true), 1.25f);
    effects.active.push_back({.kind = StatusEffectKind::Sleep, .remaining = 2.f});
    EXPECT_FLOAT_EQ(StatusBonus(effects, false), 1.5f);
    effects.active[0].remaining = effects.active[1].remaining = 0.f;
    EXPECT_FLOAT_EQ(StatusBonus(effects, false), 1.f);
}
