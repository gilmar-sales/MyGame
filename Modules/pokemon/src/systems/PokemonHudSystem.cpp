#include "systems/ElementColor.hpp"
#include "systems/PokemonHudSystem.hpp"
#include <Frigga/ECS/Components/CameraComponent.hpp>
#include <Frigga/ECS/TransformUtil.hpp>

#include "components/PokemonComponents.hpp"
#include "components/PokemonParty.hpp"
#include "components/StatusEffectComponents.hpp"
#include "components/TrainerComponents.hpp"
#include "data/Experience.hpp"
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
        float        stamina = 0.f;
        float        maxStamina = 0.f;
    };

    /// What the field panel and ability bar need from the Pokémon on the field.
    struct FieldView
    {
        bool                              present = false;
        fr::Entity                        entity  = fr::NullEntity;
        std::string                       title;
        std::string                       speciesId;
        fra::Vec4                         color   {0.7f, 0.7f, 0.7f, 1.0f};
        std::int64_t                      level   = 1;
        float                             exp01   = 0.0f;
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
        fra::Vec4                         color   {0.7f, 0.7f, 0.7f, 1.0f};
        fra::TextureHandle                image {};
        std::int64_t                      level   = 0;
        float                             hp      = 0.0f;
        float                             maxHp   = 0.0f;
        bool                              fainted = false;
    };

    fra::Vec4 SpeciesColor(std::string_view speciesId)
    {
        const SpeciesDef *species = FindSpecies(speciesId);
        return species ? ElementColor(species->primary) : fra::Vec4 {0.7f, 0.7f, 0.7f, 1.0f};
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
            view.stamina = vitals.stamina;
            view.maxStamina = vitals.maxStamina;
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
            view.exp01    = Experience::Progress(identity.level, identity.experience);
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
        return slot;
    }

    std::string Seconds(float seconds)
    {
        return std::to_string(static_cast<int>(std::ceil(std::max(0.0f, seconds)))) + "s";
    }

    using namespace HudTheme;

    std::string Vitals(float value, float max)
    {
        return std::to_string(static_cast<int>(value)) + " / " + std::to_string(static_cast<int>(max));
    }

    void Portrait(fra::UiDraw &draw, float x, float y, float size, fra::TextureHandle image,
                  fra::Vec4 color, bool fainted)
    {
        draw.Rect({x, y, size, size}, fra::Mix(color, kWhite, .55f), size / 2, 3.f, kRim);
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
            draw.Rect({x - 9, y - 21, 18, 12}, kWhite, 3, 2, kRim);
            draw.Rect({x - 16, y - 13, 32, 34}, id == Id::Potion ? kBlue : kRed, 9, 2, kRim);
            draw.Rect({x - 3, y - 5, 6, 18}, kWhite, 1);
            draw.Rect({x - 9, y + 1, 18, 6}, kWhite, 1);
        }
        else if(id == Id::Oran || id == Id::Stamina)
        {
            draw.Rect({x, y - 22, 17, 10}, kGreen, 5, 2, kRim);
            draw.Rect({x - 18, y - 14, 36, 35}, id == Id::Oran ? kBlue : kYellow, 17, 2, kRim);
            draw.Rect({x - 10, y - 7, 8, 8}, kWhite, 4);
        }
        else if(id == Id::Map)
        {
            draw.Rect({x - 18, y - 16, 36, 32}, kGreen, 4, 2, kRim);
            draw.Rect({x - 6, y - 15, 12, 30}, kWhite, 1);
            draw.Rect({x - 5, y - 6, 10, 10}, kRed, 5);
        }
        else
        {
            draw.Rect({x - 18, y - 18, 36, 36}, id == Id::Ball ? kRed : id == Id::UltraBall ? kRim : kBlue, 18, 2, kRim);
            if(Bag::FindBall(id))
            {
                draw.PushClip({x-18, y, 36, 18});
                draw.Rect({x-18, y-18, 36, 36}, kWhite, 18, 2, kRim);
                draw.PopClip();
                if(id == Id::GreatBall)
                {
                    draw.Line({x-12, y-9}, {x-8, y-14}, 5, kRed);
                    draw.Line({x+12, y-9}, {x+8, y-14}, 5, kRed);
                }
                else if(id == Id::UltraBall)
                {
                    draw.Line({x-9, y-4}, {x-9, y-14}, 4, kYellow);
                    draw.Line({x+9, y-4}, {x+9, y-14}, 4, kYellow);
                }
                draw.Rect({x-17, y-2, 34, 4}, kRim, 1);
            }
            draw.Rect({x - 7, y - 7, 14, 14}, kWhite, 7, 3, kRim);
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
            draw.Shadow(rect, 12, 5.f, kShadow, {0.f, 2.f});
            Surface(draw, rect, 12, kSurface, hot ? kAccentSoft : kSurfaceEnd, hot ? kAccent : kBorder);
            Text(draw, style, {rect.x + 14, rect.y + 7, rect.w - 23, 28}, label, 17, kInk);
        };
        const float right = ui.LogicalSize().x - 24;
        if(!bag.open)
        {
            // Top centre: the corner belongs to the minimap.
            button({ui.LogicalSize().x / 2 - 99, 24, 198, 38}, Control::Toggle, "[B / Back] Mochila");
            return hovered;
        }

        using Bag::Mode;
        const auto &slots = bag.slots[bag.pocket];
        const auto occupied = std::ranges::count_if(slots, [](auto s) { return s.count > 0; });
        const float x = right - 564;
        Card(draw, {x, 24, 564, 486});
        Text(draw, style, {x + 18, 35, 160, 34}, "Mochila", 24, kInk);
        Text(draw, style, {x + 188, 40, 180, 28},
             std::to_string(occupied) + " / " + std::to_string(Bag::capacity) + " slots", 17, kMuted);
        button({x + 374, 33, 174, 36}, Control::Toggle, "[B / Back] Fechar");
        for(int i = 0; i < Bag::PocketCount; ++i)
        {
            const float left = x + 16 + i * 107.f;
            const bool selected = i == bag.pocket;
            const fra::UiRect rect {left, 79, 103, 36};
            const bool hot = bag.mode == Mode::Browse && hit(rect, Control::Pocket, i);
            if(selected)
                Surface(draw, rect, 12, fra::Mix(kAccent, kWhite, .14f), kAccent, kAccent);
            else
                Surface(draw, rect, 12, kSurface, hot ? kAccentSoft : kSurfaceEnd, hot ? kAccent : kBorder);
            Text(draw, style, {left + 9, 86, 89, 26}, Bag::pockets[i], 16, selected ? kWhite : kMuted);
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
            const auto edge = hot ? kGreen : source ? kBlue : focus ? kAccent : kBorder;
            Surface(draw, rect, 14, focus ? kAccentSoft : kSurface,
                    focus ? kAccentSoft : stack.count ? kSurface : kSurfaceEnd, edge,
                    hot || source || focus ? 2.f : 1.f);
            Text(draw, style, {left + 9, top + 6, 26, 23}, std::to_string(i + 1), 15, ink);
            DrawItemIcon(draw, left + 60, top + 33, stack.id);
            if(stack.count)
                Text(draw, style, {left + 83, top + 36, 44, 26}, "×" + std::to_string(stack.count), 17, ink);
        }

        const auto &item = Bag::Info(slots[bag.cursor].id);
        Text(draw, style, {x + 20, 351, 204, 32}, item.name, 20, kAccent);
        Text(draw, style, {x + 225, 354, 320, 27}, item.description, 17, kInk);
        std::string message = bag.feedback;
        if(bag.mode == Mode::Actions)
        {
            for(int i = 0; i < static_cast<int>(Bag::actions.size()); ++i)
            {
                const float left = x + 16 + i * 134.f;
                const fra::UiRect rect {left, 390, 129, 34};
                const bool hot = hit(rect, Control::Action, i);
                if(i == bag.action)
                    Surface(draw, rect, 12, fra::Mix(kAccent, kWhite, .14f), kAccent, kAccent);
                else
                    Surface(draw, rect, 12, kSurface, hot ? kAccentSoft : kSurfaceEnd, hot ? kAccent : kBorder);
                Text(draw, style, {left + 14, 397, 110, 26}, Bag::actions[i], 17, i == bag.action ? kWhite : kInk);
            }
        }
        else
        {
            if(bag.mode == Mode::Discard)
                message = "Descartar a pilha inteira? Enter/Y confirma.";
            if(message.empty() && bag.mode == Mode::Move) message = "Escolha o destino para mover, trocar ou juntar.";
            if(message.empty() && bag.mode == Mode::Split) message = "Escolha um slot vazio para metade da pilha.";
            Text(draw, style, {x + 20, 392, 525, 28}, message, 18, bag.mode == Mode::Discard ? kRed : kInk);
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
        Card(draw, {24, 24, 344, 104});
        Portrait(draw, 40, 40, 72, trainer.image, kGold, false);
        Text(draw, style, {132, 31, 154, 30}, trainer.name, 22, kInk);
        Text(draw, style, {290, 35, 68, 24}, "Lv." + std::to_string(trainer.level), 17, kInk);
        const float hp = Fraction(trainer.hp, trainer.maxHp);
        Meter(draw, {132, 64, 220, 12}, hp, HealthColor(hp));
        Meter(draw, {132, 81, 220, 10}, Fraction(trainer.stamina, trainer.maxStamina), kBlue);
        Text(draw, style, {134, 94, 218, 24}, "HP " + Vitals(trainer.hp, trainer.maxHp) +
             "   STA " + Vitals(trainer.stamina, trainer.maxStamina), 14, kInk);
    }

    /// Small card to the right of the trainer panel.
    void DrawFps(fra::UiContext &ui, float fps)
    {
        auto &draw = *ui.GetDraw();
        Card(draw, {380, 24, 108, 40}, 14.f);
        Text(draw, ui.Style(), {394, 30, 88, 28},
             "FPS " + std::to_string(static_cast<int>(std::round(fps))), 18, kMuted);
    }

    std::string BallLabel(const Bag::Stack &ball)
    {
        if(!ball.count) return "Sem bolas";
        return std::string(Bag::Info(ball.id).name) + "  ×" + std::to_string(ball.count);
    }

    void DrawWheel(fra::UiContext &ui, const std::array<SlotView, PokemonParty::kSlotCount> &slots,
                   const PartyThrow &shot)
    {
        auto &draw = *ui.GetDraw();
        const auto size = ui.LogicalSize();
        const auto c = size * .5f;
        const float radius = std::min(285.f, std::min(c.x, c.y) * .78f);
        const auto radial = [](float angle) { return fra::Vec2(std::sin(angle), -std::cos(angle)); };
        draw.Rect({0, 0, size.x, size.y}, {0.02f, .03f, .07f, .42f});
        Card(draw, {c.x-radius, c.y-radius, 2*radius, 2*radius}, radius);
        for(int i = 0; i < int(slots.size()); ++i)
        {
            const auto &slot = slots[i];
            const bool selected = shot.slot == i;
            const bool empty = slot.state == PartySlotState::Empty;
            const float a = i * PartyThrow::sector;
            const float start = a - PartyThrow::sector * .5f;
            const auto accent = selected ? kAccent : slot.state == PartySlotState::Active ? kBlue : kTrack;
            draw.Line(c, c + radius * radial(start), 2, kTrack);
            for(int j = 0; j < 20; ++j)
            {
                const auto point = [&](int n) {
                    return c + radius * radial(start + .04f + (PartyThrow::sector - .08f) * n / 20.f);
                };
                draw.Line(point(j), point(j+1), selected ? 12 : 4, accent);
            }
            const auto p = c + radial(a) * radius * .72f;
            const float r = radius * (selected ? .185f : .15f);
            if(selected) draw.Rect({p.x-r-5, p.y-r-5, 2*r+10, 2*r+10}, kAccent, r+5);
            if(empty)
            {
                Surface(draw, {p.x-r, p.y-r, 2*r, 2*r}, r, kSurfaceEnd, kSurfaceEnd);
                Text(draw, ui.Style(), {p.x-7, p.y-16, 24, 32}, "+", 24, kMuted);
            }
            else
            {
                Portrait(draw, p.x-r, p.y-r, 2*r, slot.image, slot.color, slot.fainted);
                const float hp = Fraction(slot.hp, slot.maxHp);
                Meter(draw, {p.x-r, p.y+r-4, 2*r, 12}, hp, HealthColor(hp));
            }
        }
        const float hub = radius * .42f;
        Card(draw, {c.x-hub, c.y-hub, 2*hub, 2*hub}, hub);
        const auto *slot = shot.slot >= 0 ? &slots[shot.slot] : nullptr;
        const bool empty = slot && slot->state == PartySlotState::Empty;
        const float w = hub * 1.56f;
        if(!slot)
        {
            DrawItemIcon(draw, c.x, c.y-39, shot.ball.id);
            Text(draw, ui.Style(), {c.x-62, c.y-12, 132, 28}, BallLabel(shot.ball), 20, kInk);
            Text(draw, ui.Style(), {c.x-45, c.y+18, 100, 26}, "Capturar", 19, kAccent);
            Text(draw, ui.Style(), {c.x-58, c.y+46, 132, 24}, "Scroll · trocar", 16, kMuted);
        }
        else
        {
            Text(draw, ui.Style(), {c.x-w/2, c.y-30, w, 32}, empty ? "Vazio" : slot->title, 23, kInk);
            Text(draw, ui.Style(), {c.x-w/2, c.y+4, w, 30},
                 empty ? "Indisponível" : slot->fainted ? "K.O." :
                 "Mirar", 18, kAccent);
        }
        const auto pointer = c + shot.cursor * hub;
        if(slot) draw.Rect({pointer.x-6, pointer.y-6, 12, 12}, kAccent, 6, 2, kWhite);
        Card(draw, {c.x-175, c.y+radius+10, 350, 40}, 20.f);
        Text(draw, ui.Style(), {c.x-155, c.y+radius+18, 330, 30},
             "Solte Tab para confirmar · Esc cancela", 18, kInk);
    }

    void DrawThrow(fra::UiContext &ui, fr::Registry &registry, const PartyThrow &shot,
                   const std::string &label)
    {
        auto &draw = *ui.GetDraw();
        const auto c = ui.LogicalSize() * .5f;
        if(!shot.aiming()) return;
        const auto color = !shot.valid ? kRed : shot.wildTarget ? kGreen : kBlue;
        registry.CreateMutation()->Each([&](fr::Entity entity, fg::CameraComponent &camera) {
            if(!camera.primary) return;
            const auto pose = fg::TransformUtil::GetWorldPose(registry, entity);
            const float focal = c.y / std::tan(fra::Radians(camera.fovDegrees) * .5f);
            constexpr int count = 40;
            for(int i = 1; i <= count; ++i)
            {
                const float t = float(i) / count;
                const auto v = fra::Inverse(pose.rotation) * (shot.position(t) - pose.position);
                if(v.z >= -.05f) continue;
                const auto p = c + fra::Vec2(v.x, -v.y) * (focal / -v.z);
                const float r = i == count ? 10.f : 3.5f;
                draw.Rect({p.x-r, p.y-r, 2*r, 2*r}, color, r, 1, kRim);
            }
            // Where the Pokémon will stand, when the throw ends in the air or on a wall.
            if(!shot.capturing() && fra::Distance(shot.spawn, shot.landing) > .5f)
            {
                const auto v = fra::Inverse(pose.rotation) * (shot.spawn - pose.position);
                if(v.z >= -.05f) return;
                const auto p = c + fra::Vec2(v.x, -v.y) * (focal / -v.z);
                draw.Rect({p.x-8, p.y-5, 16, 10}, {fra::Vec3(color), .45f}, 5, 2, color);
            }
        });
        // Crosshair: the throw goes to the centre of the screen.
        draw.Rect({c.x-9, c.y-9, 18, 18}, {fra::Vec3(color), 0.f}, 9, 2, color);
        draw.Rect({c.x-2, c.y-2, 4, 4}, color, 2, 1, kRim);
        const float y = 2*c.y - 206;
        Card(draw, {c.x-210, y, 420, 78});
        Text(draw, ui.Style(), {c.x-192, y+7, 384, 30},
             label, 21, kInk);
        Text(draw, ui.Style(), {c.x-192, y+40, 384, 28},
             !shot.valid ? "Alvo bloqueado · Esc cancela" :
             "Clique para lançar · Esc cancela", 17, kMuted);
    }

    /// Portrait wrapped in a circular HP ring, with the level in a small badge.
    void PartyPortrait(fra::UiDraw &draw, const fra::UiStyle &style, float x, float y, float size,
                       const SlotView &slot, bool active)
    {
        const float r = size / 2;
        if(slot.state == PartySlotState::Empty)
        {
            Surface(draw, {x + 4, y + 4, size - 8, size - 8}, r - 4, {fra::Vec3(kSurface), .7f},
                    {fra::Vec3(kSurfaceEnd), .7f});
            return;
        }
        if(active) draw.Rect({x - 4, y - 4, size + 8, size + 8}, kGold, r + 4);
        draw.Shadow({x, y, size, size}, r, 5.f, {0.f, 0.f, 0.f, .4f}, {0.f, 3.f});
        draw.Rect({x, y, size, size}, kRim, r);
        const float hp = Fraction(slot.hp, slot.maxHp);
        if(!slot.fainted && hp > 0.f) draw.CooldownRadial({x, y, size, size}, hp, HealthColor(hp), r);
        constexpr float kRing = 5.f;
        Portrait(draw, x + kRing, y + kRing, size - 2 * kRing, slot.image, slot.color, slot.fainted);

        const std::string level = std::to_string(slot.level);
        constexpr float kBadge = 22.f;
        const float bx = x + size - kBadge + 3, by = y + size - kBadge + 3;
        const float font = level.size() > 2 ? 11.f : 13.f;
        draw.Rect({bx, by, kBadge, kBadge}, slot.fainted ? kGrey : active ? kGold : kSurface, kBadge / 2, 2.f, kRim);
        const float textW = static_cast<float>(level.size()) * font * .56f;
        Text(draw, style, {bx + (kBadge - textW) / 2, by + (kBadge - font * 1.4f) / 2, kBadge, font * 1.4f},
             level, font, kInk);
    }

    void DrawPartyPortraits(fra::UiContext &ui, const std::array<SlotView, PokemonParty::kSlotCount> &slots,
                            const PokemonParty &party)
    {
        auto &draw = *ui.GetDraw();
        const auto &style = ui.Style();
        // Six portraits spread across the trainer card's width (x 24, w 344), just below it.
        constexpr float kSize = 52.f;
        constexpr float kTop  = 142.f;
        constexpr float kStep = (344.f - kSize) / (PokemonParty::kSlotCount - 1);
        for(std::size_t i = 0; i < slots.size(); ++i)
        {
            const bool active = slots[i].state != PartySlotState::Empty &&
                                party.activeSlot == static_cast<std::int64_t>(i);
            PartyPortrait(draw, style, 24 + kStep * static_cast<float>(i), kTop, kSize, slots[i], active);
        }

        const float y = kTop + kSize + 8;
        if(party.nearHealingMachine && party.notice.empty())
        {
            Card(draw, {24, y, 344, 42}, 14.f);
            Text(draw, style, {38, y + 10, 316, 28}, "[E / R3] Curar equipe", 18, kAccent);
        }
        if(!party.notice.empty())
        {
            const float alpha = std::clamp(party.noticeTimer / kNoticeFadeSec, 0.f, 1.f);
            draw.Rect({24, y, 344, 42}, {fra::Vec3(kSurface), alpha}, 14, 1.f, {fra::Vec3(kBorder), alpha});
            Text(draw, style, {38, y + 10, 316, 28}, party.notice, 18, {fra::Vec3(kInk), alpha});
        }
    }

    void DrawFieldInfo(fra::UiContext &ui, HudTextureCache &cache, const FieldView &field)
    {
        auto &draw = *ui.GetDraw();
        const auto &style = ui.Style();
        const float y = ui.LogicalSize().y - 186;
        Card(draw, {24, y, 390, 162});
        draw.Rect({39, y + 17, 24, 24}, field.color, 12, 3, kWhite);
        Text(draw, style, {74, y + 10, 244, 34}, field.title, 24, kInk);
        Text(draw, style, {324, y + 14, 78, 28}, "Lv." + std::to_string(field.level), 19, kInk);
        const float hp = Fraction(field.hp, field.maxHp);
        Text(draw, style, {42, y + 54, 50, 26}, "HP", 17, kInk);
        Meter(draw, {94, y + 58, 185, 18}, hp, HealthColor(hp));
        Text(draw, style, {290, y + 54, 112, 26}, Vitals(field.hp, field.maxHp), 17, kInk);
        Text(draw, style, {42, y + 92, 50, 26}, "STA", 17, kInk);
        Meter(draw, {94, y + 96, 185, 18}, Fraction(field.stamina, field.maxStamina), kBlue);
        Text(draw, style, {290, y + 92, 112, 26}, Vitals(field.stamina, field.maxStamina), 17, kInk);
        Text(draw, style, {42, y + 125, 50, 24}, "EXP", 15, kInk);
        Meter(draw, {94, y + 130, 185, 12}, field.exp01, kGold);
        Text(draw, style, {290, y + 125, 112, 24},
             std::to_string(static_cast<int>(field.exp01 * 100.f)) + "%", 15, kInk);
        float x = 24;
        for(const auto &effect : field.effects)
        {
            const auto &info = StatusEffectInfoFor(effect.kind);
            const fra::UiRect icon {x + 6, y - 70, 36, 36};
            draw.Shadow({x, y - 76, 48, 70}, 14, 5.f, kShadow, {0.f, 2.f});
            Surface(draw, {x, y - 76, 48, 70}, 14, kSurface, kSurfaceEnd,
                    effect.remaining <= 2 ? kRed : info.color, 2.f);
            draw.Image(icon, cache.File(std::string(info.iconPath)).value_or(cache.Solid(info.color)));
            draw.CooldownRadial(icon, Fraction(effect.remaining, effect.duration), {0, 0, 0, .6f});
            Text(draw, style, {x + 8, y - 32, 36, 23}, Seconds(effect.remaining), 15, kInk);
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
        const auto face = fra::Mix(color, kRim, .08f);
        draw.Shadow(r, 18, highlight ? 10.f : 7.f, kShadow, {0.f, highlight ? 4.f : 3.f});
        Surface(draw, r, 18, fra::Mix(face, kWhite, .12f + .1f * p.transition), face,
                highlight ? kWhite : fra::Mix(color, kWhite, .35f), highlight ? 3.f : 1.f);
        draw.Rect({r.x + 9, r.y + 9, 34, 34}, kSurface, 12);
        Text(draw, p.style, {r.x + 20, r.y + 12, 20, 28}, p.slot.hotkey, 20, kInk);
        Text(draw, p.style, {r.x + 52, r.y + 14, r.w - 60, 28},
             move ? std::string_view(move->name) : "Vazio", 19, kWhite);
        if(move)
        {
            draw.Rect({r.x + 11, r.y + 51, 88, 24}, {1.f, 1.f, 1.f, .28f}, 12);
            Text(draw, p.style, {r.x + 22, r.y + 54, 74, 22}, ElementTypeName(move->element), 15, kWhite);
        }
        if(p.progress > 0)
        {
            draw.Rect({r.x + r.w - 76, r.y + 48, 68, 30}, kSurface, 15);
            draw.CooldownRadial({r.x + r.w - 72, r.y + 52, 22, 22}, p.progress, kAccent, 11);
            Text(draw, p.style, {r.x + r.w - 44, r.y + 54, 34, 22}, Seconds(remaining), 15, kInk);
        }
        if(blocked || p.disabled || p.pressed)
            draw.Rect(r, {1.f, 1.f, 1.f, .45f}, 18);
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

fra::TextureHandle PokemonHudSystem::speciesImage(const std::string &speciesId, const fra::Vec4 &color)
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
        mPortraitRenderer.Bind(mTextures, mAssets->ResourcesRoot(), mScene, mRegistry, mAssets);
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
    const fra::UiStyle previousStyle = ui.Style();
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

    ApplyWidgetTheme(ui.Style());

    ui.Begin(deltaTime, {fbW, fbH});

    const bool launching = party.launch.busy();
    DrawTrainerPanel(ui, trainerView);
    mFps.Tick(deltaTime);
    DrawFps(ui, mFps.Value());
    DrawPartyPortraits(ui, slots, party);

    if(field.present)
    {
        DrawFieldInfo(ui, mPortraits, field);
    }
    // Abilities only while the player is the Pokémon.
    if(field.present && party.controllingPokemon)
    {

        // Ability bar: four slots, bottom centre. Party selection blocks ability use.
        constexpr fra::Vec2 cell {212, 86};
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
            const float y = ui.LogicalSize().y - 216;
            Card(*ui.GetDraw(), {x, y, 460, 92});
            Text(*ui.GetDraw(), ui.Style(), {x + 16, y + 6, 428, 30}, label, 19, kInk);
            Meter(*ui.GetDraw(), {x + 16, y + 41, 428, 16}, field.aimCharge,
                  field.aimCharge >= 1 ? kGold : kBlue);
            Text(*ui.GetDraw(), ui.Style(), {x + 16, y + 62, 428, 24},
                 "Botão esquerdo confirma · Botão direito cancela", 17, kMuted);
        }
        ui.BeginAnchor(fra::UiAnchor::Bottom, {-barW * 0.5f, -110.f});
        {
            ui.BeginGrid("player_moves_grid", kCount, cell, kGap);
            for(int slot = 0; slot < kCount; ++slot)
            {
                const std::string &moveId = PokemonCombat::MoveIdAt(field.moves, slot);
                const MoveDef     *def    = FindMove(moveId);
                const SpeciesDef  *species     = FindSpecies(field.speciesId);
                const float        cooldownMax =
                    def ? def->cooldown * (species ? CooldownScale(species->baseSpeed) : 1.0f) : 1.0f;
                const float        remaining   = PokemonCombat::CooldownAt(field.moves, slot);
                const float        rem01 =
                    cooldownMax > 0.0f ? std::clamp(remaining / cooldownMax, 0.0f, 1.0f) : 0.0f;
                const auto id = std::string("move_") + std::to_string(slot);

                const char *hotkey = slot == 0 ? "1" : slot == 1 ? "2" : slot == 2 ? "3" : "4";
                const bool blocked = field.fainted || launching || !def;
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
    const auto &shot = party.launch;
    if(shot.phase == PartyThrow::Phase::Wheel && shot.showWheel())
        DrawWheel(ui, slots, shot);
    else if(shot.aiming() && shot.capturing())
        DrawThrow(ui, *mRegistry, shot, BallLabel(shot.ball) +
                  (shot.wildTarget ? "   Captura " + std::to_string(int(std::round(100.f * shot.capture.chance))) + "%" :
                                     "   ·   Captura"));
    else if(shot.phase == PartyThrow::Phase::Resolving)
    {
        auto &draw = *ui.GetDraw();
        const auto &seq = shot.capture;
        const float x = ui.LogicalSize().x * .5f;
        const float y = ui.LogicalSize().y - 210.f;
        const bool escaped = seq.stage == CaptureSequence::Stage::Escape;
        const bool success = seq.stage == CaptureSequence::Stage::Success;
        Card(draw, {x-165, y, 330, 70});
        Text(draw, ui.Style(), {x-145, y+19, 183, 32},
             success ? "Capturado!" : escaped ? "Escapou!" : "Capturando...", 21,
             success ? kAccent : escaped ? kRed : kInk);
        for(int i = 0; i < 3; ++i)
        {
            const bool current = seq.stage == CaptureSequence::Stage::Shake && seq.passed == i;
            const float r = current ? 9.f + 3.f * std::sin(3.14159f * seq.time / seq.duration()) : 9.f;
            draw.Rect({x+54+36*i-r, y+35-r, 2*r, 2*r},
                      i < seq.passed ? kGreen : escaped ? kRed : current ? kGold : kTrack, r, 1, kBorder);
        }
    }
    else if(shot.aiming() && shot.slot >= 0 && shot.slot < int(slots.size()))
        DrawThrow(ui, *mRegistry, shot, slots[shot.slot].title +
                  (shot.wildTarget ? "   ·   Batalha!" : ""));
    ui.End();
    ui.Style() = previousStyle;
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
