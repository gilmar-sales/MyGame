#include "systems/PokemonHudSystem.hpp"

#include "components/PokemonComponents.hpp"
#include "components/PokemonParty.hpp"
#include "components/StatusEffectComponents.hpp"
#include "components/TrainerComponents.hpp"
#include "data/PokemonCatalog.hpp"
#include "systems/PokemonCombatUtil.hpp"
#include "systems/PokemonPartyOps.hpp"
#include "systems/Inventory.hpp"
#include "ui/HudTheme.hpp"

#include <Frigga/ECS/Components/HealthBarComponent.hpp>
#include <Frigga/ECS/Components/NameComponent.hpp>

#include <Freya/Advanced.hpp>
#include <Freya/Core/UiContext.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
    /// Accent shared by portraits and move cards.
    glm::vec4 ElementColor(ElementType type)
    {
        switch(type)
        {
        case ElementType::Fire:
            return {0.86f, 0.27f, 0.12f, 1.0f};
        case ElementType::Water:
            return {0.24f, 0.47f, 0.86f, 1.0f};
        case ElementType::Grass:
            return {0.27f, 0.71f, 0.31f, 1.0f};
        case ElementType::Electric:
            return {0.90f, 0.78f, 0.16f, 1.0f};
        case ElementType::Ice:
            return {0.47f, 0.78f, 0.90f, 1.0f};
        case ElementType::Poison:
            return {0.63f, 0.31f, 0.78f, 1.0f};
        case ElementType::Fighting:
            return {0.71f, 0.27f, 0.20f, 1.0f};
        case ElementType::Psychic:
            return {0.86f, 0.35f, 0.63f, 1.0f};
        case ElementType::Ground:
            return {0.71f, 0.55f, 0.27f, 1.0f};
        case ElementType::Flying:
            return {0.55f, 0.67f, 0.86f, 1.0f};
        case ElementType::Bug:
            return {0.55f, 0.71f, 0.16f, 1.0f};
        case ElementType::Rock:
            return {0.63f, 0.55f, 0.35f, 1.0f};
        case ElementType::Ghost:
            return {0.39f, 0.31f, 0.55f, 1.0f};
        case ElementType::Dragon:
            return {0.35f, 0.24f, 0.78f, 1.0f};
        case ElementType::Normal:
        default:
            return {0.70f, 0.67f, 0.59f, 1.0f};
        }
    }

    constexpr float kNoticeFadeSec  = 0.6f;

    /// What the trainer panel needs, copied out of the trainer entity each frame.
    struct TrainerView
    {
        std::string  name;
        std::string  portrait;
        fra::TextureHandle image {};
        std::int64_t level = 1;
        float        hp    = 0.0f;
        float        maxHp = 0.0f;
    };

    /// What the field panel and ability bar need from the Pokémon on the field.
    struct FieldView
    {
        bool                              present = false;
        fr::Entity                        entity  = fr::NullEntity;
        std::string                       title;
        std::string                       speciesId;
        glm::vec4                         color   {0.7f, 0.7f, 0.7f, 1.0f};
        std::int64_t                      level   = 1;
        float                             hp      = 0.0f;
        float                             maxHp   = 0.0f;
        float                             stamina = 0.0f;
        float                             maxStamina = 0.0f;
        bool                              fainted = false;
        std::vector<StatusEffectInstance> effects;
        PokemonMoveset                    moves;
        int                               aimSlot = -1;
        float                             aimCharge = 0.f;
    };

    /// One row of the party list, filled from the stored member or from the live field entity.
    struct SlotView
    {
        PartySlotState                    state   = PartySlotState::Empty;
        std::string                       title;
        std::string                       speciesId;
        glm::vec4                         color   {0.7f, 0.7f, 0.7f, 1.0f};
        fra::TextureHandle                image {};
        std::int64_t                      level   = 0;
        float                             hp      = 0.0f;
        float                             maxHp   = 0.0f;
        bool                              fainted = false;
        std::vector<StatusEffectInstance> effects;
    };

    glm::vec4 SpeciesColor(std::string_view speciesId)
    {
        const SpeciesDef *species = FindSpecies(speciesId);
        return species ? ElementColor(species->primary) : glm::vec4 {0.7f, 0.7f, 0.7f, 1.0f};
    }

    TrainerView ReadTrainer(fr::Registry &registry, fr::Entity trainer)
    {
        TrainerView view;
        if(trainer == fr::NullEntity)
        {
            return view;
        }

        registry.TryGetComponents<TrainerIdentity>(trainer, [&](TrainerIdentity &identity) {
            view.name     = identity.name;
            view.portrait = identity.portrait;
            view.level    = identity.level;
        });
        registry.TryGetComponents<TrainerVitals>(trainer, [&](TrainerVitals &vitals) {
            view.hp    = vitals.hp;
            view.maxHp = vitals.maxHp;
        });
        return view;
    }

    FieldView ReadField(fr::Registry &registry, fr::Entity entity)
    {
        FieldView view;
        if(entity == fr::NullEntity)
        {
            return view;
        }
        view.present = true;
        view.entity  = entity;
        registry.TryGetComponents<PokemonIdentity>(entity, [&](PokemonIdentity &identity) {
            view.level    = identity.level;
            view.color     = SpeciesColor(identity.speciesId);
            view.speciesId = identity.speciesId;
            if(!identity.nickname.empty())
            {
                view.title = identity.nickname;
            }
            else if(const SpeciesDef *species = FindSpecies(identity.speciesId))
            {
                view.title = species->displayName.empty() ? identity.speciesId
                                                          : species->displayName;
            }
            else
            {
                view.title = identity.speciesId;
            }
        });
        registry.TryGetComponents<PokemonVitals>(entity, [&](PokemonVitals &vitals) {
            view.hp         = vitals.hp;
            view.maxHp      = vitals.maxHp;
            view.stamina    = vitals.stamina;
            view.maxStamina = vitals.maxStamina;
            view.fainted    = vitals.knockedOut;
        });
        registry.TryGetComponents<PokemonMoveset>(entity,
                                                  [&](PokemonMoveset &moves) { view.moves = moves; });
        registry.TryGetComponents<PokemonCombatState>(entity, [&](PokemonCombatState &combat) {
            view.aimSlot = combat.aimSlot;
            view.aimCharge = combat.aimCharge;
        });
        registry.TryGetComponents<PokemonEffects>(entity, [&](PokemonEffects &effects) {
            view.effects = effects.active;
        });
        // Leech Seed lives in PokemonStatus; show it as one more chip with its remaining time.
        registry.TryGetComponents<PokemonStatus>(entity, [&](PokemonStatus &status) {
            if(!status.leechSeeded)
            {
                return;
            }
            StatusEffectInstance leech;
            leech.kind      = StatusEffectKind::LeechSeed;
            leech.remaining = status.leechSeedTimer;
            const MoveDef *move = FindMove("leech_seed");
            leech.duration  = move ? move->statusDuration : status.leechSeedTimer;
            leech.interval  = 0.0f;
            view.effects.push_back(leech);
        });
        return view;
    }

    SlotView SlotFromMember(const PartyMember &member)
    {
        SlotView slot;
        slot.state   = member.state;
        slot.title   = PartyOps::DisplayName(member);
        slot.color     = SpeciesColor(member.identity.speciesId);
        slot.speciesId = member.identity.speciesId;
        slot.level   = member.identity.level;
        slot.hp      = member.vitals.hp;
        slot.maxHp   = member.vitals.maxHp;
        slot.fainted = member.state == PartySlotState::KnockedOut;
        slot.effects = member.effects.active;
        return slot;
    }

    std::string Seconds(float seconds)
    {
        return std::to_string(static_cast<int>(std::ceil(std::max(0.0f, seconds)))) + "s";
    }

    /// Compact text summary for the party list: "BRN 5s  PSN 8s".
    std::string EffectSummary(const std::vector<StatusEffectInstance> &effects)
    {
        std::string out;
        for(const StatusEffectInstance &effect : effects)
        {
            if(!out.empty())
            {
                out += "  ";
            }
            out += std::string(StatusEffectInfoFor(effect.kind).abbrev) + " " + Seconds(effect.remaining);
        }
        return out;
    }

    using namespace HudTheme;

    std::string Vitals(float value, float max)
    {
        return std::to_string(static_cast<int>(value)) + " / " + std::to_string(static_cast<int>(max));
    }

    void Portrait(fra::UiDraw &draw, float x, float y, float size, fra::TextureHandle image,
                  glm::vec4 color, bool fainted)
    {
        draw.Rect({x, y, size, size}, glm::mix(color, kWhite, .55f), size / 2, 3.f, kInk);
        fra::UiImageOpts opts;
        opts.tint = fainted ? kFaintedTint : kWhite;
        opts.rounding = (size - 6) / 2;
        draw.Image({x + 3, y + 3, size - 6, size - 6}, image, opts);
    }

    void DrawItemIcon(fra::UiDraw &draw, float x, float y, Bag::Id id)
    {
        using Bag::Id;
        if(id == Id::Empty)
        {
            draw.Rect({x - 4, y - 4, 8, 8}, kGrey, 4);
        }
        else if(id == Id::Potion || id == Id::SuperPotion)
        {
            draw.Rect({x - 9, y - 21, 18, 12}, kWhite, 3, 2, kInk);
            draw.Rect({x - 16, y - 13, 32, 34}, id == Id::Potion ? kBlue : kRed, 9, 2, kInk);
            draw.Rect({x - 3, y - 5, 6, 18}, kWhite, 1);
            draw.Rect({x - 9, y + 1, 18, 6}, kWhite, 1);
        }
        else if(id == Id::Oran || id == Id::Stamina)
        {
            draw.Rect({x, y - 22, 17, 10}, kGreen, 5, 2, kInk);
            draw.Rect({x - 18, y - 14, 36, 35}, id == Id::Oran ? kBlue : kYellow, 17, 2, kInk);
            draw.Rect({x - 10, y - 7, 8, 8}, kWhite, 4);
        }
        else if(id == Id::Map)
        {
            draw.Rect({x - 18, y - 16, 36, 32}, kGreen, 4, 2, kInk);
            draw.Rect({x - 6, y - 15, 12, 30}, kPaper, 1);
            draw.Rect({x - 5, y - 6, 10, 10}, kRed, 5);
        }
        else
        {
            draw.Rect({x - 18, y - 18, 36, 36}, id == Id::Ball ? kRed : kBlue, 18, 2, kInk);
            if(id == Id::Ball) draw.Rect({x - 17, y - 2, 34, 4}, kInk, 1);
            draw.Rect({x - 7, y - 7, 14, 14}, kWhite, 7, 3, kInk);
        }
    }

    Bag::Target DrawBag(fra::UiContext &ui, const PokemonInventory &bag, bool cursorFree)
    {
        auto &draw = *ui.GetDraw();
        const auto &style = ui.Style();
        using Bag::Control;
        Bag::Target hovered {};
        // Let Freya hit-test in logical coordinates, including the editor viewport transform.
        auto hit = [&](fra::UiRect rect, Control control, int index = 0) {
            if(!cursorFree) return false;
            ui.PushParent(rect);
            ui.ItemSlot("bag_" + std::to_string(static_cast<int>(control)) + "_" + std::to_string(index),
                        {}, 0, false, {rect.w, rect.h});
            ui.PopParent();
            if(!ui.IsItemHovered()) return false;
            hovered = {control, index};
            return true;
        };
        auto button = [&](fra::UiRect rect, Control control, std::string_view label) {
            const bool hot = hit(rect, control);
            draw.Rect(rect, hot ? kGold : kInk, 9, 2, hot ? kWhite : kGrey);
            Text(draw, style, {rect.x + 14, rect.y + 5, rect.w - 23, 28}, label, 17, hot ? kInk : kGold);
        };
        const float right = ui.LogicalSize().x - 24;
        if(!bag.open)
        {
            button({right - 198, 24, 198, 38}, Control::Toggle, "[B / Start] Mochila");
            return hovered;
        }

        using Bag::Mode;
        const auto &slots = bag.slots[bag.pocket];
        const auto occupied = std::ranges::count_if(slots, [](auto s) { return s.count > 0; });
        const float x = right - 564;
        Card(draw, {x, 24, 564, 486}, kPanel, kInk);
        Text(draw, style, {x + 18, 35, 160, 34}, "Mochila", 24, kWhite);
        Text(draw, style, {x + 188, 40, 180, 28},
             std::to_string(occupied) + " / " + std::to_string(Bag::capacity) + " slots", 17, kMuted);
        button({x + 374, 33, 174, 36}, Control::Toggle, "[B / Start] Fechar");
        for(int i = 0; i < Bag::PocketCount; ++i)
        {
            const float left = x + 16 + i * 107.f;
            const bool selected = i == bag.pocket;
            const fra::UiRect rect {left, 79, 103, 36};
            const bool hot = bag.mode == Mode::Browse && hit(rect, Control::Pocket, i);
            draw.Rect(rect, selected ? kGold : kInk, 9, 2, hot ? kBlue : kInk);
            Text(draw, style, {left + 9, 85, 89, 26}, Bag::pockets[i], 16, selected ? kInk : kMuted);
        }

        for(int i = 0; i < Bag::capacity; ++i)
        {
            const auto &stack = slots[i];
            const float left = x + 16 + (i % 4) * 134.f;
            const float top = 126 + (i / 4) * 74.f;
            const bool focus = i == bag.cursor;
            const fra::UiRect rect {left, top, 129, 68};
            const bool hot = bag.mode != Mode::Discard && bag.mode != Mode::Actions && hit(rect, Control::Slot, i);
            const bool source = (i == bag.source && (bag.mode == Mode::Move || bag.mode == Mode::Split))
                                || bag.pointer.pressed == Bag::Target {Control::Slot, i};
            const auto ink = focus || stack.count ? kInk : kMuted;
            draw.Rect(rect, focus ? kGold : stack.count ? kPaper : kInk,
                      10, 3, hot ? kGreen : source ? kBlue : focus ? kWhite : kInk);
            Text(draw, style, {left + 9, top + 6, 26, 23}, std::to_string(i + 1), 15, ink);
            DrawItemIcon(draw, left + 60, top + 33, stack.id);
            if(stack.count)
                Text(draw, style, {left + 83, top + 36, 44, 26}, "×" + std::to_string(stack.count), 17, ink);
        }

        const auto &item = Bag::Info(slots[bag.cursor].id);
        Text(draw, style, {x + 20, 351, 204, 32}, item.name, 20, kGold);
        Text(draw, style, {x + 225, 354, 320, 27}, item.description, 17, kWhite);
        std::string message = bag.feedback;
        if(bag.mode == Mode::Actions)
        {
            for(int i = 0; i < static_cast<int>(Bag::actions.size()); ++i)
            {
                const float left = x + 16 + i * 134.f;
                const fra::UiRect rect {left, 390, 129, 34};
                const bool hot = hit(rect, Control::Action, i);
                draw.Rect(rect, i == bag.action ? kGold : kInk, 8, 2, hot ? kBlue : kInk);
                Text(draw, style, {left + 14, 395, 110, 26}, Bag::actions[i], 17, i == bag.action ? kInk : kWhite);
            }
        }
        else
        {
            if(bag.mode == Mode::Discard)
                message = "Descartar a pilha inteira? Enter/Y confirma.";
            if(message.empty() && bag.mode == Mode::Move) message = "Escolha o destino para mover, trocar ou juntar.";
            if(message.empty() && bag.mode == Mode::Split) message = "Escolha um slot vazio para metade da pilha.";
            Text(draw, style, {x + 20, 392, 525, 28}, message, 18, bag.mode == Mode::Discard ? kGold : kWhite);
        }

        const bool browse = bag.mode == Mode::Browse;
        Text(draw, style, {x + 20, 433, 528, 26},
             browse ? "J/L  Bolso     I/K  Slot     Arraste para mover ou juntar"
                    : bag.mode == Mode::Actions && !message.empty() ? message : "I/K ou direcional para selecionar",
             16, kMuted);
        button({x + 16, 461, 260, 37}, Control::Confirm, browse ? "Enter/Y   Usar" : "Enter/Y   Confirmar");
        button({x + 285, 461, 263, 37}, Control::Options, browse ? "Tab/Back   Opções" : "Tab/Back   Cancelar");
        return hovered;
    }

    void DrawTrainerPanel(fra::UiContext &ui, const TrainerView &trainer)
    {
        auto &draw = *ui.GetDraw();
        const auto &style = ui.Style();
        Card(draw, {24, 24, 344, 104}, kPaper, kInk);
        draw.Rect({32, 32, 88, 88}, kRed, 12);
        Portrait(draw, 40, 40, 72, trainer.image, kGold, false);
        Text(draw, style, {132, 31, 154, 30}, trainer.name, 22, kInk);
        Text(draw, style, {290, 35, 68, 24}, "Lv." + std::to_string(trainer.level), 17, kInk);
        const float hp = Fraction(trainer.hp, trainer.maxHp);
        Meter(draw, {132, 68, 220, 18}, hp, HealthColor(hp));
        Text(draw, style, {134, 89, 218, 26}, "HP   " + Vitals(trainer.hp, trainer.maxHp), 17, kInk);
    }

    void DrawPartyList(fra::UiContext &ui, const std::array<SlotView, PokemonParty::kSlotCount> &slots,
                       const PokemonParty &party, bool ctrlHeld)
    {
        auto &draw = *ui.GetDraw();
        const auto &style = ui.Style();
        float y = 146;
        for(std::size_t i = 0; i < slots.size(); ++i)
        {
            const auto &slot = slots[i];
            const bool empty = slot.state == PartySlotState::Empty;
            const bool active = !empty && party.activeSlot == static_cast<std::int64_t>(i);
            const float x = active ? 36 : 24;
            const float height = empty ? 42 : 82;
            Card(draw, {x, y, 332, height}, active ? kPaper : kPanel, active ? kGold : kInk);
            const float keyY = y + height / 2 - 15;
            draw.Rect({x + 9, keyY, 30, 30}, ctrlHeld ? kGold : kInk, 10);
            Text(draw, style, {x + 19, keyY + 3, 18, 25}, std::to_string(i + 1), 17,
                 ctrlHeld ? kInk : kWhite);
            if(empty)
            {
                Text(draw, style, {x + 52, y + 8, 180, 26}, "+  Vazio", 17, kMuted);
            }
            else
            {
                Portrait(draw, x + 45, y + 11, 60, slot.image, slot.color, slot.fainted);
                const auto ink = active ? kInk : kWhite;
                Text(draw, style, {x + 114, y + 6, 143, 26}, slot.title, 19, ink);
                Text(draw, style, {x + 261, y + 9, 63, 23}, "Lv." + std::to_string(slot.level), 16, ink);
                const float hp = Fraction(slot.hp, slot.maxHp);
                Meter(draw, {x + 114, y + 36, 204, 14}, hp, HealthColor(hp));
                std::string caption = EffectSummary(slot.effects);
                if(caption.empty()) caption = active ? "Em campo" : "HP  " + Vitals(slot.hp, slot.maxHp);
                Text(draw, style, {x + 114, y + 52, 204, 24}, slot.fainted ? "K.O." : caption,
                     16, slot.fainted ? kRed : active ? kInk : kMuted);
            }
            y += height + 7;
        }

        if(party.nearHealingMachine && party.notice.empty())
        {
            draw.Rect({24, y + 5, 420, 46}, kInk, 14);
            Text(draw, style, {38, y + 14, 392, 30}, "[E / R3] Curar equipe", 19, kGold);
        }
        if(!party.notice.empty())
        {
            const float alpha = std::clamp(party.noticeTimer / kNoticeFadeSec, 0.f, 1.f);
            draw.Rect({24, y + 5, 420, 46}, {glm::vec3(kInk), alpha}, 14);
            Text(draw, style, {38, y + 14, 392, 30}, party.notice, 19, {glm::vec3(kGold), alpha});
        }
    }

    void DrawFieldInfo(fra::UiContext &ui, HudTextureCache &cache, const FieldView &field)
    {
        auto &draw = *ui.GetDraw();
        const auto &style = ui.Style();
        const float y = ui.LogicalSize().y - 162;
        Card(draw, {24, y, 390, 138}, kPaper, kInk);
        draw.Rect({39, y + 17, 24, 24}, field.color, 12, 2, kInk);
        Text(draw, style, {74, y + 10, 244, 34}, field.title, 24, kInk);
        Text(draw, style, {324, y + 14, 78, 28}, "Lv." + std::to_string(field.level), 19, kInk);
        const float hp = Fraction(field.hp, field.maxHp);
        Text(draw, style, {42, y + 54, 50, 26}, "HP", 17, kInk);
        Meter(draw, {94, y + 58, 185, 18}, hp, HealthColor(hp));
        Text(draw, style, {290, y + 54, 112, 26}, Vitals(field.hp, field.maxHp), 17, kInk);
        Text(draw, style, {42, y + 92, 50, 26}, "STA", 17, kInk);
        Meter(draw, {94, y + 96, 185, 18}, Fraction(field.stamina, field.maxStamina), kBlue);
        Text(draw, style, {290, y + 92, 112, 26}, Vitals(field.stamina, field.maxStamina), 17, kInk);
        float x = 24;
        for(const auto &effect : field.effects)
        {
            const auto &info = StatusEffectInfoFor(effect.kind);
            const fra::UiRect icon {x + 6, y - 70, 36, 36};
            draw.Rect({x, y - 76, 48, 70}, kInk, 10, 2, effect.remaining <= 2 ? kRed : info.color);
            draw.Image(icon, cache.File(std::string(info.iconPath)).value_or(cache.Solid(info.color)));
            draw.CooldownRadial(icon, Fraction(effect.remaining, effect.duration), {0, 0, 0, .6f});
            Text(draw, style, {x + 8, y - 32, 36, 23}, Seconds(effect.remaining), 15, kWhite);
            x += 54;
        }
    }

    bool PaintMove(const fra::UiPaintContext &p, const MoveDef *move, float remaining,
                   bool aiming, bool blocked)
    {
        if(p.widget != fra::UiWidget::AbilitySlot) return false;
        auto &draw = p.draw;
        const auto r = p.rect;
        const auto color = move ? ElementColor(move->element) : kGrey;
        const bool highlight = aiming || p.hovered || p.focused;
        Card(draw, r, glm::mix(kPanel, color, .14f + .22f * p.transition), highlight ? kGold : kInk);
        draw.Rect({r.x + 9, r.y + 9, 34, 34}, highlight ? kGold : kPaper, 12);
        Text(draw, p.style, {r.x + 20, r.y + 12, 20, 28}, p.slot.hotkey, 20, kInk);
        Text(draw, p.style, {r.x + 52, r.y + 13, r.w - 60, 28},
             move ? std::string_view(move->name) : "Vazio", 19, kWhite);
        draw.Rect({r.x + 12, r.y + 53, 12, 20}, color, 6);
        Text(draw, p.style, {r.x + 32, r.y + 51, 100, 24},
             move ? ElementTypeName(move->element) : "", 16, kWhite);
        if(p.progress > 0)
        {
            draw.CooldownRadial({r.x + r.w - 66, r.y + 49, 26, 26}, p.progress, kGold, 13);
            Text(draw, p.style, {r.x + r.w - 36, r.y + 51, 34, 24}, Seconds(remaining), 15, kGold);
        }
        if(blocked || p.disabled || p.pressed)
            draw.Rect(r, {0, 0, 0, .35f}, 16);
        return true;
    }
} // namespace

PokemonHudSystem::PokemonHudSystem(const skr::Arc<fr::Registry> &registry,
                                   const skr::Arc<fg::Scene> &scene,
                                   const skr::Arc<fra::TexturePool> &textures,
                                   const skr::Arc<fg::AssetRegistry> &assets,
                                   const skr::Arc<fg::SceneSimulationState> &simulation,
                                   const skr::Arc<fg::Input> &input,
                                   const skr::Arc<skr::ServiceProvider> &services)
    : fr::System(registry), mScene(scene), mTextures(textures), mAssets(assets),
      mSimulation(simulation), mInput(input), mServices(services)
{
}

fra::TextureHandle PokemonHudSystem::speciesImage(const std::string &speciesId, const glm::vec4 &color)
{
    if(auto rendered = mPortraitRenderer.Get(speciesId))
    {
        return *rendered;
    }
    if(const SpeciesDef *species = FindSpecies(speciesId))
    {
        if(auto file = mPortraits.File(species->portrait))
        {
            return *file;
        }
    }
    return mPortraits.Solid(color);
}

void PokemonHudSystem::syncWorldHealthBars()
{
    mRegistry->CreateMutation()->Each([&](fr::Entity entity, PokemonVitals &vitals) {
        const float fill =
            vitals.maxHp > 0.0f ? std::clamp(vitals.hp / vitals.maxHp, 0.0f, 1.0f) : 0.0f;

        if(mRegistry->HasComponent<fg::HealthBarComponent>(entity))
        {
            mRegistry->TryGetComponents<fg::HealthBarComponent>(
                entity, [&](fg::HealthBarComponent &bar) { bar.fill = fill; });
        }

        mRegistry->ForEachChild(entity, [&](fr::Entity child) {
            mRegistry->TryGetComponents<fg::HealthBarComponent>(
                child, [&](fg::HealthBarComponent &bar) { bar.fill = fill; });
        });
    });
}

void PokemonHudSystem::drawHud(float deltaTime)
{
    if(!mScene)
    {
        return;
    }
    const auto &renderer = mScene->GetRenderer();
    if(!renderer)
    {
        return;
    }

    if(!mPortraitsBound && mTextures && mAssets)
    {
        mPortraits.Bind(mTextures, mAssets->ResourcesRoot());
        mPortraitRenderer.Bind(mTextures, mAssets->ResourcesRoot());
        mPortraitsBound = true;
    }

    const fr::Entity trainer = PartyOps::FindTrainer(*mRegistry);
    if(trainer == fr::NullEntity)
    {
        return;
    }
    PokemonParty party;
    if(!PartyOps::LoadParty(*mRegistry, trainer, party))
    {
        return;
    }

    TrainerView trainerView = ReadTrainer(*mRegistry, trainer);
    auto trainerImage = mPortraits.File(trainerView.portrait);
    if(!trainerImage || trainerView.portrait == "Textures/UI/Trainers/red.png")
    {
        if(auto generated = mPortraitRenderer.Get("trainer:red")) trainerImage = generated;
    }
    trainerView.image = trainerImage.value_or(mPortraits.Solid(HudTheme::kGrey));
    FieldView         field       = ReadField(*mRegistry, PartyOps::FindActive(*mRegistry));

    std::array<SlotView, PokemonParty::kSlotCount> slots;
    for(std::size_t i = 0; i < slots.size(); ++i)
    {
        slots[i]        = SlotFromMember(party.slots[i]);
        slots[i].image  = speciesImage(slots[i].speciesId, slots[i].color);
        if(field.present && party.activeSlot == static_cast<std::int64_t>(i))
        {
            // The field entity is the live copy: show it, not the stale stored data.
            slots[i].state   = PartySlotState::Active;
            slots[i].title   = field.title;
            slots[i].color     = field.color;
            slots[i].speciesId = field.speciesId;
            slots[i].level   = field.level;
            slots[i].hp      = field.hp;
            slots[i].maxHp   = field.maxHp;
            slots[i].fainted = field.fainted;
            slots[i].effects = field.effects;
        }
    }

    const auto viewport = fra::Advanced(*renderer).GetViewportImage();
    std::uint32_t fbW = viewport.valid ? viewport.width : 0;
    std::uint32_t fbH = viewport.valid ? viewport.height : 0;
    // Published Runtime presents to the swapchain (no Editor offscreen viewport).
    if((fbW == 0 || fbH == 0) && mScene->GetWindow())
    {
        fbW = mScene->GetWindow()->GetWidth();
        fbH = mScene->GetWindow()->GetHeight();
    }
    if(fbW == 0 || fbH == 0)
    {
        return;
    }

    auto &ui = renderer->GetUiContext();
    if(!ui.GetDraw()) return;
    const auto *previousFont = ui.Style().font;
    if(mAssets)
    {
        if(const auto *font = mAssets->FindFont("Fonts/OpenSans.ttf"))
        {
            ui.Style().font = font;
        }
        else if(const auto *fallback = mAssets->FindFontById(mAssets->DefaultBillboardFontId()))
        {
            ui.Style().font = fallback;
        }
    }

    ui.Begin(deltaTime, {fbW, fbH});

    const bool ctrlHeld = mInput && mInput->IsDown("ReleaseModifier");
    DrawTrainerPanel(ui, trainerView);
    DrawPartyList(ui, slots, party, ctrlHeld);

    if(field.present)
    {
        DrawFieldInfo(ui, mPortraits, field);

        // Ability bar: four slots, bottom centre. Ctrl held blocks ability use (party keys).
        constexpr glm::vec2 cell {212, 86};
        constexpr float kGap = 10;
        constexpr int kCount = 4;
        constexpr float barW = kCount * cell.x + (kCount - 1) * kGap;
        if(field.aimSlot >= 0)
        {
            const auto *move = FindMove(PokemonCombat::MoveIdAt(field.moves, field.aimSlot));
            std::string label = move ? std::string(move->name) : std::string {};
            label += "   " + std::to_string(static_cast<int>(field.aimCharge * 100.f)) + "%";
            if(move && move->chargeSpeed > 0.f)
            {
                char distance[32];
                std::snprintf(distance, sizeof(distance), "   %.2f m max",
                              MoveCharge::Apply(*move, field.aimCharge).lungeDistance);
                label += distance;
            }
            const float x = (ui.LogicalSize().x - 460) / 2;
            const float y = ui.LogicalSize().y - 194;
            Card(*ui.GetDraw(), {x, y, 460, 70}, kPanel, kInk);
            Text(*ui.GetDraw(), ui.Style(), {x + 16, y + 6, 428, 30}, label, 19, kWhite);
            Meter(*ui.GetDraw(), {x + 16, y + 41, 428, 16}, field.aimCharge,
                  field.aimCharge >= 1 ? kGold : kBlue);
        }
        ui.BeginAnchor(fra::UiAnchor::Bottom, {-barW * 0.5f, -110.f});
        {
            ui.BeginGrid("player_moves_grid", kCount, cell, kGap);
            for(int slot = 0; slot < kCount; ++slot)
            {
                const std::string &moveId = PokemonCombat::MoveIdAt(field.moves, slot);
                const MoveDef     *def    = FindMove(moveId);
                const float        cooldownMax = def ? def->cooldown : 1.0f;
                const float        remaining   = PokemonCombat::CooldownAt(field.moves, slot);
                const float        rem01 =
                    cooldownMax > 0.0f ? std::clamp(remaining / cooldownMax, 0.0f, 1.0f) : 0.0f;
                const auto id = std::string("move_") + std::to_string(slot);

                const char *hotkey = slot == 0 ? "1" : slot == 1 ? "2" : slot == 2 ? "3" : "4";
                const bool blocked = field.fainted || ctrlHeld || !def;
                auto previousPainter = std::move(ui.Style().painter);
                ui.Style().painter = [&](const fra::UiPaintContext &paint) {
                    return PaintMove(paint, def, remaining, field.aimSlot == slot, blocked);
                };
                const bool clicked = ui.AbilitySlot(id, {}, hotkey, rem01, cell);
                ui.Style().painter = std::move(previousPainter);
                if(clicked && !blocked)
                {
                    mRegistry->TryGetComponents<PokemonVitals, PokemonMoveset, PokemonCombatState>(
                        field.entity, [&](PokemonVitals &vitals, PokemonMoveset &moves,
                                          PokemonCombatState &combat) {
                            if(combat.aimSlot >= 0)
                                return;
                            PokemonCombat::TryStartMove(*mRegistry, field.entity, vitals, moves,
                                                        combat, slot, {}, 0.f);
                        });
                }

                if(ui.IsItemHovered() && ui.BeginTooltip("move_tip", 0.2f))
                {
                    if(def)
                    {
                        ui.Label(def->name.empty() ? std::string(moveId) : std::string(def->name),
                                 ui.Style().Var(fra::UiVar::FontSizeTitle));
                        if(!def->description.empty())
                        {
                            ui.TextWrapped(def->description, 240.f);
                        }
                        char meta[96];
                        std::snprintf(meta, sizeof(meta), "%s  ·  CD %.1fs  ·  STA %.0f",
                                      ElementTypeName(def->element).data(), def->cooldown,
                                      def->stamina);
                        ui.Label(meta, ui.Style().Var(fra::UiVar::FontSizeSmall));
                    }
                    else
                    {
                        ui.Label(moveId.empty() ? "(empty)" : moveId,
                                 ui.Style().Var(fra::UiVar::FontSize));
                    }
                    ui.EndTooltip();
                }
            }
            ui.EndGrid();
        }
        ui.EndAnchor();
    }

    mRegistry->TryGetComponents<PokemonInventory>(trainer, [&](PokemonInventory &bag) {
        const auto hovered = DrawBag(ui, bag, mInput && !mInput->IsCursorLocked());
        if(!mInput || bag.pointer.pending) return;
        if(mInput->WasPressed("BagClick")) bag.pointer.pressed = hovered;
        if(mInput->WasReleased("BagClick") && bag.pointer.pressed.control != Bag::Control::None)
        {
            bag.pointer.released = hovered;
            bag.pointer.pending = true;
        }
    });
    ui.End();
    ui.Style().font = previousFont;
}

void PokemonHudSystem::Update(float deltaTime)
{
    syncWorldHealthBars();

    if(!mSimulation || !mSimulation->IsPlaying() || mSimulation->IsPaused())
    {
        return;
    }

    mPortraitRenderer.Tick();
    drawHud(deltaTime);
}
