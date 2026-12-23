#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace Bag
{
    enum Pocket { Items, KeyItems, Balls, Machines, Berries, PocketCount };
    enum class Id { Empty, Potion, Map, Ball, TM01, Oran, Stamina, SuperPotion, GreatBall, UltraBall, Count };
    enum class Mode { Browse, Actions, Move, Split, Discard };

    enum class Control { None, Toggle, Pocket, Slot, Action, Confirm, Options };
    struct Target
    {
        Control control = Control::None;
        int index = 0;
        bool operator==(const Target &) const = default;
    };

    struct Pointer
    {
        Target pressed {};
        Target released {};
        bool pending = false;
    };

    struct Stack
    {
        Id id = Id::Empty;
        int count = 0;
    };

    inline constexpr int capacity = 12;
    using Slots = std::array<Stack, capacity>;
}

struct PokemonInventory
{
    std::array<Bag::Slots, Bag::PocketCount> slots = [] {
        std::array<Bag::Slots, Bag::PocketCount> initial {};
        initial[Bag::Items][0] = {Bag::Id::Potion, 3};
        initial[Bag::Berries][0] = {Bag::Id::Oran, 2};
        initial[Bag::Berries][1] = {Bag::Id::Stamina, 3};
        initial[Bag::Balls][0] = {Bag::Id::Ball, 20};
        initial[Bag::Balls][1] = {Bag::Id::GreatBall, 10};
        initial[Bag::Balls][2] = {Bag::Id::UltraBall, 5};
        return initial;
    }();
    Bag::Id selectedBall = Bag::Id::Ball;
    Bag::Pointer pointer {};
    bool restoreCursorLock = false;
    bool open = false;
    int pocket = 0;
    int cursor = 0;
    int source = 0;
    int action = 0;
    Bag::Mode mode = Bag::Mode::Browse;
    std::string feedback;
};

/// Place on a dedicated world entity with a transform and a visible model.
struct ItemPickup
{
    std::int64_t item = 1;
    std::int64_t quantity = 1;
    float radius = 1.5f;
};
