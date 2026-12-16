#include "systems/PokemonHudSystem.hpp"

#include "components/PokemonComponents.hpp"
#include "components/PokemonParty.hpp"
#include "components/StatusEffectComponents.hpp"
#include "components/TrainerComponents.hpp"
#include "data/PokemonCatalog.hpp"
#include "systems/PokemonCombatUtil.hpp"
#include "systems/PokemonPartyOps.hpp"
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
#include <vector>

namespace
{
    /// Solid colour per element, used as the ability icon until move art exists.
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

    constexpr float kTrainerPanelW  = 300.0f;
    constexpr float kTrainerPanelH  = 84.0f;
    constexpr float kSlotPanelW     = 300.0f;
    constexpr float kSlotPanelH     = 62.0f;
    constexpr float kSlotEmptyH     = 30.0f;
    constexpr float kFieldPanelW    = 300.0f;
    constexpr float kFieldPanelH    = 128.0f;
    constexpr float kNoticeFadeSec  = 0.6f;

    /// What the trainer panel needs, copied out of the trainer entity each frame.
    struct TrainerView
    {
        bool         present = false;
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

    /// Placeholder portrait colour: the species' primary element. Real portraits will replace it
    /// once image loading (or UiModelPreview snapshots) is available to this module.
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
        view.present = true;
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

    void PushHealthBar(fra::UiContext &ui, float fill01, glm::vec2 size)
    {
        ui.PushStyleColor(fra::UiCol::ProgressFill, HudTheme::HealthColor(fill01));
        ui.ProgressBar(fill01, size);
        ui.PopStyleColor(1);
    }

    /// One status chip. AbilitySlot draws the radial mask (full while the effect is fresh) and
    /// the countdown badge. The chip is not clickable, so its result is ignored.
    void DrawEffectChip(fra::UiContext &ui, HudTextureCache &cache, const StatusEffectInstance &effect,
                        const std::string &id)
    {
        const StatusEffectInfo &info = StatusEffectInfoFor(effect.kind);
        const float total = effect.duration > 0.0f ? effect.duration : 1.0f;
        const float rem01 = std::clamp(effect.remaining / total, 0.0f, 1.0f);
        const std::string countdown = Seconds(effect.remaining);
        ui.BeginVStack(id, 2.0f);
        fra::UiImageOpts opts;
        ui.Image(cache.File(std::string(info.iconPath)).value_or(cache.Solid(info.color)),
                 glm::vec2 {30.0f, 30.0f}, opts);
        const fra::UiRect rect = ui.LastItemRect();
        if(auto *draw = ui.GetDraw())
        {
            // Radial mask empties as the effect runs out.
            draw->CooldownRadial(rect, rem01, {0.0f, 0.0f, 0.0f, 0.6f});
            if(effect.remaining <= 2.0f)
            {
                // Last two seconds: red outline.
                draw->Rect(rect, {0.0f, 0.0f, 0.0f, 0.0f}, 0.0f, 2.0f, HudTheme::kRed);
            }
        }
        ui.LabelColored(countdown, info.color, ui.Style().Var(fra::UiVar::FontSizeSmall));
        ui.EndVStack();
    }

    /// Effect chips laid out in a row. Empty lists draw nothing.
    void DrawEffectRow(fra::UiContext &ui, HudTextureCache &cache,
                       const std::vector<StatusEffectInstance> &effects, const std::string &id)
    {
        if(effects.empty())
        {
            return;
        }
        const std::vector<float> weights(effects.size(), 1.0f);
        ui.BeginRow(id, weights, 6.0f, 0.0f);
        for(std::size_t i = 0; i < effects.size(); ++i)
        {
            if(i > 0)
            {
                ui.NextCell();
            }
            DrawEffectChip(ui, cache, effects[i], id + "_" + std::to_string(i));
        }
        ui.EndRow();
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

    void DrawTrainerPanel(fra::UiContext &ui, HudTextureCache &cache, const TrainerView &trainer)
    {
        if(!trainer.present)
        {
            return;
        }

        ui.BeginAnchor(fra::UiAnchor::TopLeft, {24.0f, 24.0f});
        if(ui.BeginPanel("trainer_panel", {kTrainerPanelW, kTrainerPanelH}))
        {
            const std::vector<float> weights {0.24f, 0.76f};
            ui.BeginRow("trainer_row", weights, 8.0f, 0.0f);
            fra::UiImageOpts portraitOpts;
            ui.Image(trainer.image, glm::vec2 {48.0f, 48.0f}, portraitOpts);
            ui.NextCell();
            ui.BeginVStack("trainer_col", 2.0f);
            ui.Label(trainer.name + "  Lv." + std::to_string(trainer.level),
                     ui.Style().Var(fra::UiVar::FontSize));
            PushHealthBar(ui, HudTheme::Fraction(trainer.hp, trainer.maxHp), {180.0f, 14.0f});
            ui.Label("HP " + std::to_string(static_cast<int>(trainer.hp)) + " / " +
                         std::to_string(static_cast<int>(trainer.maxHp)),
                     ui.Style().Var(fra::UiVar::FontSizeSmall));
            ui.EndVStack();
            ui.EndRow();
            ui.EndPanel();
        }
        ui.EndAnchor();
    }

    void DrawSlot(fra::UiContext &ui, HudTextureCache &cache, const SlotView &slot, int index,
                  bool isActive, bool ctrlHeld)
    {
        const std::string id  = "party_slot_" + std::to_string(index);
        const std::string key = "[" + std::to_string(index + 1) + "]";
        const glm::vec4   keyColor = ctrlHeld ? HudTheme::kGold : HudTheme::kMuted;

        if(slot.state == PartySlotState::Empty)
        {
            if(ui.BeginPanel(id, {kSlotPanelW, kSlotEmptyH}))
            {
                ui.LabelColored(key + "  + Vazio", keyColor, ui.Style().Var(fra::UiVar::FontSizeSmall));
                ui.EndPanel();
            }
            return;
        }

        ui.PushStyleColor(fra::UiCol::PanelBg, isActive ? HudTheme::kPanelOn : HudTheme::kPanel);
        if(isActive)
        {
            ui.PushStyleColor(fra::UiCol::Border, HudTheme::kGold);
        }

        if(ui.BeginPanel(id, {kSlotPanelW, kSlotPanelH}))
        {
            const std::vector<float> weights {0.22f, 0.78f};
            ui.BeginRow(id + "_row", weights, 6.0f, 0.0f);
            fra::UiImageOpts opts;
            opts.tint = slot.fainted ? HudTheme::kFaintedTint : HudTheme::kWhite;
            ui.Image(slot.image, glm::vec2 {40.0f, 40.0f}, opts);
            ui.NextCell();
            ui.BeginVStack(id + "_col", 1.0f);

            const glm::vec4 titleColor = isActive ? HudTheme::kGold : HudTheme::kWhite;
            ui.LabelColored(key + "  " + slot.title + "  Lv." + std::to_string(slot.level), titleColor,
                            ui.Style().Var(fra::UiVar::FontSizeSmall));
            if(slot.fainted)
            {
                ui.LabelColored("K.O.", HudTheme::kRed, ui.Style().Var(fra::UiVar::FontSizeSmall));
            }
            else
            {
                PushHealthBar(ui, HudTheme::Fraction(slot.hp, slot.maxHp), {200.0f, 10.0f});
                const std::string summary = EffectSummary(slot.effects);
                if(!summary.empty())
                {
                    ui.LabelColored(summary, HudTheme::kMuted, ui.Style().Var(fra::UiVar::FontSizeSmall));
                }
            }

            ui.EndVStack();
            ui.EndRow();
            ui.EndPanel();
        }

        ui.PopStyleColor(isActive ? 2 : 1);
    }

    void DrawPartyList(fra::UiContext &ui, HudTextureCache &cache, const std::array<SlotView, PokemonParty::kSlotCount> &slots,
                       const PokemonParty &party, bool ctrlHeld)
    {
        ui.BeginAnchor(fra::UiAnchor::TopLeft, {24.0f, 24.0f + kTrainerPanelH + 12.0f});
        ui.BeginVStack("party_list", 6.0f);
        for(std::size_t i = 0; i < slots.size(); ++i)
        {
            DrawSlot(ui, cache, slots[i], static_cast<int>(i),
                     party.activeSlot == static_cast<std::int64_t>(i), ctrlHeld);
        }
        ui.EndVStack();
        ui.EndAnchor();

        // Short feedback line for the last party command, fading out at the end.
        if(!party.notice.empty())
        {
            const float alpha = std::clamp(party.noticeTimer / kNoticeFadeSec, 0.0f, 1.0f);
            const glm::vec4 color {HudTheme::kGold.r, HudTheme::kGold.g, HudTheme::kGold.b, alpha};
            ui.BeginAnchor(fra::UiAnchor::BottomLeft, {24.0f, -24.0f});
            ui.LabelColored(party.notice, color, ui.Style().Var(fra::UiVar::FontSize));
            ui.EndAnchor();
        }
    }

    void DrawFieldInfo(fra::UiContext &ui, HudTextureCache &cache, const FieldView &field)
    {
        ui.BeginAnchor(fra::UiAnchor::BottomLeft, {24.0f, -24.0f - 110.0f});
        if(ui.BeginPanel("field_info", {kFieldPanelW, kFieldPanelH}))
        {
            ui.LabelColored(field.title + "  Lv." + std::to_string(field.level), HudTheme::kWhite,
                            ui.Style().Var(fra::UiVar::FontSize));
            PushHealthBar(ui, HudTheme::Fraction(field.hp, field.maxHp), {260.0f, 14.0f});
            ui.Label("HP " + std::to_string(static_cast<int>(field.hp)) + " / " +
                         std::to_string(static_cast<int>(field.maxHp)),
                     ui.Style().Var(fra::UiVar::FontSizeSmall));
            ui.PushStyleColor(fra::UiCol::ProgressFill, HudTheme::kBlue);
            ui.ProgressBar(HudTheme::Fraction(field.stamina, field.maxStamina), {260.0f, 8.0f});
            ui.PopStyleColor(1);
            DrawEffectRow(ui, cache, field.effects, "field_effects");
            ui.EndPanel();
        }
        ui.EndAnchor();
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

void PokemonHudSystem::ensureIcons()
{
    if(mIconsReady || !mTextures)
    {
        return;
    }

    for(std::size_t i = 0; i < mElementIcons.size(); ++i)
    {
        mElementIcons[i] = mPortraits.Solid(ElementColor(static_cast<ElementType>(i)));
    }
    mIconsReady = true;
}

fra::TextureHandle PokemonHudSystem::iconForElement(std::int64_t element) const
{
    if(element < 0 || element >= static_cast<std::int64_t>(mElementIcons.size()))
    {
        return mElementIcons[0];
    }
    return mElementIcons[static_cast<std::size_t>(element)];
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
    ensureIcons();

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
    DrawTrainerPanel(ui, mPortraits, trainerView);
    DrawPartyList(ui, mPortraits, slots, party, ctrlHeld);

    if(field.present)
    {
        DrawFieldInfo(ui, mPortraits, field);

        // Ability bar: four slots, bottom centre. Ctrl held blocks ability use (party keys).
        constexpr float kCell  = 68.f;
        constexpr float kGap   = 8.f;
        constexpr int   kCount = 4;
        const float     barW   = kCount * kCell + (kCount - 1) * kGap + 24.f;
        if(field.aimSlot >= 0)
        {
            const auto *move = FindMove(PokemonCombat::MoveIdAt(field.moves, field.aimSlot));
            ui.BeginAnchor(fra::UiAnchor::Bottom, {-barW * 0.5f, -178.f});
            if(ui.BeginPanel("move_charge", {barW, 62.f}))
            {
                std::string label = move ? std::string(move->name) : std::string {};
                label += "   " + std::to_string(static_cast<int>(field.aimCharge * 100.f)) + "%";
                if(move && move->chargeSpeed > 0.f)
                {
                    char distance[32];
                    std::snprintf(distance, sizeof(distance), "   %.2f m max",
                                  MoveCharge::Apply(*move, field.aimCharge).lungeDistance);
                    label += distance;
                }
                ui.Label(label, ui.Style().Var(fra::UiVar::FontSize));
                ui.PushStyleColor(fra::UiCol::ProgressFill, field.aimCharge >= 1.f
                    ? glm::vec4 {0.45f, 1.f, 0.25f, 1.f} : HudTheme::kBlue);
                ui.ProgressBar(field.aimCharge, {barW - 24.f, 9.f});
                ui.PopStyleColor(1);
                ui.EndPanel();
            }
            ui.EndAnchor();
        }
        ui.BeginAnchor(fra::UiAnchor::Bottom, {-barW * 0.5f, -110.f});
        if(ui.BeginPanel("player_moves", {barW, kCell + 28.f}))
        {
            ui.BeginGrid("player_moves_grid", kCount, {kCell, kCell}, kGap);
            for(int slot = 0; slot < kCount; ++slot)
            {
                const std::string &moveId = PokemonCombat::MoveIdAt(field.moves, slot);
                const MoveDef     *def    = FindMove(moveId);
                const float        cooldownMax = def ? def->cooldown : 1.0f;
                const float        remaining   = PokemonCombat::CooldownAt(field.moves, slot);
                const float        rem01 =
                    cooldownMax > 0.0f ? std::clamp(remaining / cooldownMax, 0.0f, 1.0f) : 0.0f;
                const auto icon =
                    def ? iconForElement(static_cast<std::int64_t>(def->element)) : mElementIcons[0];
                const auto id = std::string("move_") + std::to_string(slot);

                const char *hotkey = slot == 0 ? "1" : slot == 1 ? "2" : slot == 2 ? "3" : "4";
                if(ui.AbilitySlot(id, icon, hotkey, rem01, {kCell, kCell}) && !field.fainted &&
                   !ctrlHeld)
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
            ui.EndPanel();
        }
        ui.EndAnchor();
    }

    ui.End();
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
