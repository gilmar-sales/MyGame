#pragma once

#include "components/PokemonComponents.hpp"
#include "components/StatusEffectComponents.hpp"

#include <algorithm>
#include <array>

namespace Bag
{
    inline constexpr std::array pockets {"Itens", "Itens-chave", "Poké Bolas", "TMs e HMs", "Frutas"};
    inline constexpr std::array actions {"Mover", "Dividir", "Organizar", "Descartar"};
    enum Effect { None, Health, Energy };
    struct Item
    {
        Pocket pocket;
        const char *name;
        const char *description;
        Effect effect = None;
        float amount = 0;
    };

    inline constexpr std::array catalog {
        Item {Items, "Slot vazio", "Espaço livre para guardar itens."},
        Item {Items, "Poção", "Restaura 40 HP.", Health, 40},
        Item {KeyItems, "Mapa", "Mapa da região."},
        Item {Balls, "Poké Bola", "Para capturar Pokémon."},
        Item {Machines, "TM01", "Ensina um golpe."},
        Item {Berries, "Fruta Oran", "Restaura 20 HP.", Health, 20},
        Item {Berries, "Fruta de energia", "Restaura 35 de energia.", Energy, 35},
        Item {Items, "Superpoção", "Restaura 80 HP.", Health, 80},
        Item {Balls, "Great Ball", "Maior chance de capturar Pokémon."},
        Item {Balls, "Ultra Ball", "Chance muito maior de capturar Pokémon."}
    };
    static_assert(catalog.size() == static_cast<int>(Id::Count));
    static_assert(pockets.size() == PocketCount);

    inline const Item &Info(Id id) { return catalog[static_cast<int>(id)]; }
    inline int Limit(Id id) { return Info(id).pocket == KeyItems ? 1 : 99; }

    inline Stack *Find(PokemonInventory &bag, Id id)
    {
        for(auto &stack : bag.slots[Info(id).pocket])
            if(stack.id == id && stack.count) return &stack;
        return nullptr;
    }

    // Return the uncollected quantity so a partially collected pickup stays in the world.
    inline int Add(PokemonInventory &bag, Id id, int quantity)
    {
        if(id <= Id::Empty || id >= Id::Count || quantity <= 0) return quantity;
        auto &slots = bag.slots[Info(id).pocket];
        if(Info(id).pocket == KeyItems)
        {
            if(Find(bag, id)) return quantity;
            for(auto &stack : slots)
                if(!stack.count)
                {
                    stack = {id, 1};
                    return quantity - 1;
                }
            return quantity;
        }
        for(auto match : {id, Id::Empty})
            for(auto &stack : slots)
                if(stack.id == match)
                {
                    const int take = std::min(quantity, Limit(id) - stack.count);
                    stack = {id, stack.count + take};
                    quantity -= take;
                    if(!quantity) return 0;
                }
        return quantity;
    }

    inline void Remove(Stack &stack, int quantity)
    {
        stack.count -= quantity;
        if(stack.count <= 0) stack = {};
    }

    struct BallType
    {
        Id id;
        float catchBonus;
        const char *prefab;
    };

    // Selection order. The prefabs share node and clip names, which BallAnimation relies on.
    inline constexpr std::array ballTypes {
        BallType {Id::Ball, 1.f, "Prefabs/Items/Pokeball.prefab"},
        BallType {Id::GreatBall, 1.5f, "Prefabs/Items/GreatBall.prefab"},
        BallType {Id::UltraBall, 2.f, "Prefabs/Items/UltraBall.prefab"}
    };

    inline const BallType *FindBall(Id id)
    {
        const auto type = std::ranges::find(ballTypes, id, &BallType::id);
        return type == ballTypes.end() ? nullptr : &*type;
    }

    inline int BallCount(const PokemonInventory &bag, Id id)
    {
        int count = 0;
        for(const auto &stack : bag.slots[Balls])
            if(stack.id == id) count += stack.count;
        return count;
    }

    // Count split stacks together and skip depleted types.
    inline Stack SelectBall(PokemonInventory &bag, int step)
    {
        const auto *selected = FindBall(bag.selectedBall);
        const int current = selected ? int(selected - ballTypes.data()) : 0;
        const int size = int(ballTypes.size());
        // Search in the scroll direction so an empty type is skipped, not bounced back from.
        const int direction = step < 0 ? -1 : 1;
        for(int i = 0; i < size; ++i)
        {
            const auto id = ballTypes[(current + step + direction * i + 2 * size) % size].id;
            if(const int count = BallCount(bag, id))
            {
                bag.selectedBall = id;
                return {id, count};
            }
        }
        return {};
    }

    inline bool SpendBall(PokemonInventory &bag, Id id)
    {
        if(!FindBall(id)) return false;
        auto *stack = Find(bag, id);
        if(!stack) return false;
        Remove(*stack, 1);
        return true;
    }

    inline float CatchChance(Id id, float hp, float maxHp, int level = 10, float bonus = 1.f)
    {
        const auto *ball = FindBall(id);
        if(hp <= 0.f || maxHp <= 0.f || !ball) return 0.f;
        const float damage = 1.f - std::clamp(hp / maxHp, 0.f, 1.f);
        const float base = .15f + .70f * damage;
        const float difficulty = 1.f + .015f * std::max(0, level - 10);
        return std::min(.97f, base * bonus * ball->catchBonus / difficulty);
    }

    inline float StatusBonus(const PokemonEffects &effects, bool stunned)
    {
        float bonus = stunned ? 1.25f : 1.f;
        for(const auto &effect : effects.active)
        {
            if(effect.remaining <= 0.f) continue;
            switch(effect.kind)
            {
            case StatusEffectKind::Freeze:
            case StatusEffectKind::Sleep: return 1.5f;
            case StatusEffectKind::Stun:
            case StatusEffectKind::Poison:
            case StatusEffectKind::Burn:
            case StatusEffectKind::Paralysis: bonus = 1.25f; break;
            default: break;
            }
        }
        return bonus;
    }

    inline void Organize(PokemonInventory &bag)
    {
        auto &slots = bag.slots[bag.pocket];
        auto previous = slots;
        slots = {};
        std::ranges::sort(previous, {}, &Stack::id);
        for(auto stack : previous)
            if(stack.count) Add(bag, stack.id, stack.count);
        bag.cursor = 0;
    }

    inline void Navigate(PokemonInventory &bag, int horizontal, int vertical)
    {
        if(!horizontal && !vertical) return;
        bag.feedback.clear();
        if(bag.mode == Mode::Actions)
        {
            constexpr int size = actions.size();
            bag.action = (bag.action + horizontal + vertical + size) % size;
            return;
        }
        if(bag.mode == Mode::Discard) return;
        if(horizontal && bag.mode == Mode::Browse)
        {
            bag.pocket = (bag.pocket + horizontal + PocketCount) % PocketCount;
            bag.cursor = 0;
        }
        bag.cursor = (bag.cursor + vertical + capacity) % capacity;
    }

    inline void Options(PokemonInventory &bag)
    {
        bag.feedback.clear();
        if(bag.mode != Mode::Browse)
        {
            bag.mode = Mode::Browse;
            bag.cursor = bag.source;
            return;
        }
        bag.source = bag.cursor;
        bag.action = 0;
        bag.mode = Mode::Actions;
    }

    inline void ConfirmAction(PokemonInventory &bag)
    {
        auto &slots = bag.slots[bag.pocket];
        auto &from = slots[bag.source];
        auto &to = slots[bag.cursor];
        bag.feedback.clear();
        if(bag.mode == Mode::Actions)
        {
            if(bag.action == 2)
            {
                Organize(bag);
                bag.mode = Mode::Browse;
                bag.feedback = "Bolso organizado.";
            }
            else if(!from.count) bag.feedback = "Selecione um item.";
            else if(bag.action == 0) bag.mode = Mode::Move;
            else if(bag.action == 1)
            {
                if(from.count < 2) bag.feedback = "São necessárias duas unidades.";
                else bag.mode = Mode::Split;
            }
            else if(bag.pocket == KeyItems) bag.feedback = "Item-chave protegido.";
            else bag.mode = Mode::Discard;
            return;
        }
        if(bag.mode == Mode::Discard)
        {
            from = {};
            bag.feedback = "Pilha descartada.";
        }
        else if(bag.mode == Mode::Split)
        {
            if(to.count || from.count < 2)
            {
                bag.feedback = "Escolha um slot vazio.";
                return;
            }
            to = {from.id, from.count / 2};
            Remove(from, to.count);
        }
        else if(bag.mode == Mode::Move && &from != &to)
        {
            if(from.id == to.id)
            {
                const int moved = std::min(from.count, Limit(from.id) - to.count);
                to.count += moved;
                Remove(from, moved);
                if(!moved) bag.feedback = "Pilha cheia.";
            }
            else std::swap(from, to);
        }
        bag.mode = Mode::Browse;
    }

    enum class Request { None, Toggle, Use };

    // A release outside the pressed control cancels, except for a slot-to-slot drag.
    inline Request Click(PokemonInventory &bag, Target start, Target end)
    {
        if(start == end && end.control == Control::Toggle) return Request::Toggle;
        if(!bag.open) return Request::None;
        if(start.control == Control::Slot && end.control == Control::Slot)
        {
            if(bag.mode == Mode::Actions || bag.mode == Mode::Discard) return Request::None;
            bag.feedback.clear();
            if(start != end && bag.mode == Mode::Browse)
            {
                if(!bag.slots[bag.pocket][start.index].count) return Request::None;
                bag.source = start.index;
                bag.mode = Mode::Move;
            }
            bag.cursor = end.index;
            if(bag.mode == Mode::Move || bag.mode == Mode::Split) ConfirmAction(bag);
            return Request::None;
        }
        if(start != end) return Request::None;
        if(end.control == Control::Pocket && bag.mode == Mode::Browse)
        {
            bag.pocket = end.index;
            bag.cursor = 0;
            bag.feedback.clear();
        }
        else if(end.control == Control::Options) Options(bag);
        else if(end.control == Control::Action && bag.mode == Mode::Actions)
        {
            bag.action = end.index;
            ConfirmAction(bag);
        }
        else if(end.control == Control::Confirm)
        {
            if(bag.mode == Mode::Browse) return Request::Use;
            ConfirmAction(bag);
        }
        return Request::None;
    }

    inline const char *Use(Stack &stack, PokemonVitals *target)
    {
        if(!stack.count) return "Slot vazio.";
        const auto &item = Info(stack.id);
        if(item.effect == None) return "Uso indisponível.";
        if(!target) return "Envie um Pokémon para o campo.";
        if(target->knockedOut || target->hp <= 0) return "Pokémon fora de combate.";
        const bool heal = item.effect == Health;
        float &value = heal ? target->hp : target->stamina;
        const float limit = heal ? target->maxHp : target->maxStamina;
        if(value >= limit) return heal ? "HP cheio." : "Energia cheia.";
        value = std::min(value + item.amount, limit);
        Remove(stack, 1);
        return heal ? "HP recuperado!" : "Energia recuperada!";
    }
}
