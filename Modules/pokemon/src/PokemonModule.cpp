#include "systems/OceanRenderSystem.hpp"
#include "systems/Inventory.hpp"
#include "systems/HealingMachine.hpp"
#include "systems/PokemonStatsSystem.hpp"
#include "systems/StaminaRegenSystem.hpp"
#include "systems/StatusEffectSystem.hpp"
#include "systems/LeechSeedFxSystem.hpp"
#include "systems/LeechSeedRenderSystem.hpp"
#include "systems/MoveFxSystem.hpp"
#include "systems/MoveFxRenderSystem.hpp"
#include "systems/StatusFxSystem.hpp"
#include "systems/WildSpawnSystem.hpp"
#include "systems/WildAISystem.hpp"
#include "systems/WildLocomotionSystem.hpp"
#include "systems/MoveInputSystem.hpp"
#include "systems/ReleasePokemonSystem.hpp"
#include "systems/MoveCombatSystem.hpp"
#include "systems/ProjectileSystem.hpp"
#include "systems/ItemUseSystem.hpp"
#include "systems/PokemonHudSystem.hpp"
#include "systems/PokemonPartySystem.hpp"

#include "components/MoveFxComponents.hpp"
#include "components/PokemonComponents.hpp"
#include "data/WildTypes.hpp"
#include "components/PokemonParty.hpp"
#include "components/StatusEffectComponents.hpp"
#include "components/TrainerComponents.hpp"
#include "moves/MoveScript.hpp"
#include "data/Experience.hpp"
#include "data/PokemonCatalog.hpp"
#include "data/WildTypes.hpp"

#include <Frigga/Module/FriModule.hpp>
#include "systems/OceanInspector.hpp"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

namespace
{
    void DrawIdentity(PokemonIdentity &c, fg::FriComponentInspector &ui)
    {
        ui.InputText("Species", c.speciesId);
        ui.InputText("Nickname", c.nickname);
        int level = static_cast<int>(c.level);
        if(ui.SliderInt("Level", level, 1, 100))
        {
            c.level = level;
            c.experience = Experience::ForLevel(level);
        }
        ui.TextDisabled(("EXP " + std::to_string(c.experience) + " / " +
                         std::to_string(Experience::ForLevel(c.level + 1))).c_str());
    }

    void DrawIVs(PokemonIVs &c, fg::FriComponentInspector &ui)
    {
        auto slider = [&](const char *label, std::int64_t &value) {
            int v = static_cast<int>(value);
            if(ui.SliderInt(label, v, 0, 31))
            {
                value = v;
            }
        };
        slider("HP IV", c.hp);
        slider("Atk IV", c.attack);
        slider("Def IV", c.defense);
        slider("SpA IV", c.spAttack);
        slider("SpD IV", c.spDefense);
        slider("Spe IV", c.speed);
    }

    void DrawStats(PokemonStats &c, fg::FriComponentInspector &ui)
    {
        ui.BeginDisabled(true);
        char buf[64];
        std::snprintf(buf, sizeof(buf), "HP %lld  Atk %lld  Def %lld",
                      static_cast<long long>(c.hp), static_cast<long long>(c.attack),
                      static_cast<long long>(c.defense));
        ui.TextDisabled(buf);
        std::snprintf(buf, sizeof(buf), "SpA %lld  SpD %lld  Spe %lld",
                      static_cast<long long>(c.spAttack), static_cast<long long>(c.spDefense),
                      static_cast<long long>(c.speed));
        ui.TextDisabled(buf);
        ui.EndDisabled();
        if(!ui.playing)
        {
            // Mark dirty via toggling — user edits IVs/level; force recalc button-like.
            c.dirty = true;
        }
    }

    void DrawTypes(PokemonTypes &c, fg::FriComponentInspector &ui)
    {
        int primary   = static_cast<int>(c.primary);
        int secondary = static_cast<int>(c.secondary);
        if(ui.SliderInt("Primary Type", primary, -1, 14))
        {
            c.primary = primary;
        }
        if(ui.SliderInt("Secondary Type", secondary, -1, 14))
        {
            c.secondary = secondary;
        }
        ui.TextDisabled("0 Normal .. 3 Grass .. 7 Poison .. 1 Fire");
    }

    void DrawVitals(PokemonVitals &c, fg::FriComponentInspector &ui)
    {
        ui.DragFloat("HP", c.hp, 1.0f, 0.0f, 9999.0f);
        ui.DragFloat("Max HP", c.maxHp, 1.0f, 1.0f, 9999.0f);
        ui.DragFloat("Stamina", c.stamina, 1.0f, 0.0f, 9999.0f);
        ui.DragFloat("Max Stamina", c.maxStamina, 1.0f, 1.0f, 9999.0f);
        ui.DragFloat("Stamina Regen/s", c.staminaRegenPerSec, 0.1f, 0.0f, 100.0f);
    }

    void DrawMoveset(PokemonMoveset &c, fg::FriComponentInspector &ui)
    {
        ui.InputText("Move 1", c.move0);
        ui.InputText("Move 2", c.move1);
        ui.InputText("Move 3", c.move2);
        ui.InputText("Move 4", c.move3);
        std::string catalog = "Catalog:";
        for(std::size_t i = 0; MoveAt(i) != nullptr; ++i)
        {
            catalog += (i == 0 ? " " : ", ");
            catalog += std::string(MoveAt(i)->id);
        }
        ui.TextDisabled(catalog.c_str());
        if(ui.playing)
        {
            char buf[96];
            std::snprintf(buf, sizeof(buf), "CD: %.1f / %.1f / %.1f / %.1f", c.cd0, c.cd1, c.cd2,
                          c.cd3);
            ui.TextDisabled(buf);
        }
    }

    void DrawInventory(PokemonInventory &c, fg::FriComponentInspector &ui)
    {
        for(int i = 1; i < static_cast<int>(Bag::Id::Count); ++i)
        {
            const auto id = static_cast<Bag::Id>(i);
            const auto &item = Bag::Info(id);
            int total = 0;
            auto &slots = c.slots[item.pocket];
            for(auto stack : slots)
                if(stack.id == id) total += stack.count;
            int count = total;
            if(!ui.SliderInt(item.name, count, 0, item.pocket == Bag::KeyItems ? 1 : 99 * Bag::capacity))
                continue;
            if(count > total) Bag::Add(c, id, count - total);
            for(auto &stack : slots)
                if(stack.id == id && total > count)
                {
                    const int removed = std::min(stack.count, total - count);
                    Bag::Remove(stack, removed);
                    total -= removed;
                }
            c.mode = Bag::Mode::Browse;
        }
    }

    void DrawPickup(ItemPickup &pickup, fg::FriComponentInspector &ui)
    {
        int id = std::clamp<int>(pickup.item, 1, static_cast<int>(Bag::Id::Count) - 1);
        if(ui.SliderInt("Item", id, 1, static_cast<int>(Bag::Id::Count) - 1))
            pickup.item = id;
        ui.TextDisabled(Bag::catalog[id].name);
        int count = pickup.quantity;
        if(ui.SliderInt("Quantity", count, 1, 99)) pickup.quantity = count;
        ui.DragFloat("Radius", pickup.radius, 0.1f, 0.25f, 5.f);
    }

    /// Multi-select over the species catalog. The selection is stored as a comma-separated
    /// list in WildSpawnArea::speciesId; ids not in the catalog are kept untouched.
    void DrawSpeciesPicker(std::string &speciesList, fg::FriComponentInspector &ui)
    {
        ui.TextDisabled("Species pool (each spawn picks one at random)");
        // The editor can open the inspector before any system is constructed; load here too.
        // Uses the engine default root (relative to the working directory).
        (void)LoadSpeciesCatalog(fg::AssetRegistry::EngineResourcesRoot());
        std::vector<std::string> selected = ParseSpeciesList(speciesList);
        for(std::size_t i = 0; i < SpeciesCatalogSize(); ++i)
        {
            const SpeciesDef *def = SpeciesAt(i);
            const std::string id(def->id);
            const std::string label = def->displayName.empty() ? id : std::string(def->displayName);
            const bool wasOn = std::find(selected.begin(), selected.end(), id) != selected.end();
            bool on = wasOn;
            ui.Checkbox(label.c_str(), on);
            if(on == wasOn)
            {
                continue;
            }
            if(on)
            {
                selected.push_back(id);
            }
            else
            {
                if(selected.size() == 1)
                {
                    continue; // an area must keep at least one species; the box re-checks next frame
                }
                selected.erase(std::remove(selected.begin(), selected.end(), id), selected.end());
            }
            speciesList = JoinSpeciesList(selected);
        }
    }

    void DrawWildSpawnGizmos(const WildSpawnArea &area, const fg::FriGizmos &g)
    {
        g.Marker({0.2f, 1.0f, 0.4f, 1.0f});
        g.CircleXZ(g.position, area.spawnRadius, {0.2f, 1.0f, 0.4f, 0.9f});
        if(g.selected)
        {
            // Preview the detection range each spawned creature gets at its own position.
            g.CircleXZ(g.position, area.alertRadius, {1.0f, 0.6f, 0.1f, 1.0f});
        }
    }

    void DrawWildSpawn(WildSpawnArea &c, fg::FriComponentInspector &ui)
    {
        DrawSpeciesPicker(c.speciesId, ui);
        ui.DragFloat("Spawn Radius", c.spawnRadius, 0.1f, 1.0f, 100.0f);
        ui.DragFloat("Alert Radius", c.alertRadius, 0.1f, 0.5f, 50.0f);
        int maxCount = static_cast<int>(c.maxCount);
        if(ui.SliderInt("Max Count", maxCount, 0, 1000))
        {
            c.maxCount = maxCount;
        }
        ui.DragFloat("Faint Respawn Delay", c.faintRespawnDelay, 0.5f, 1.0f, 120.0f);
        int lo = static_cast<int>(c.levelMin);
        int hi = static_cast<int>(c.levelMax);
        if(ui.SliderInt("Level Min", lo, 1, 100))
        {
            c.levelMin = lo;
        }
        if(ui.SliderInt("Level Max", hi, 1, 100))
        {
            c.levelMax = hi;
        }
        ui.EntityField("Escape Area", c.escapeArea);
    }

    void DrawWildEscape(WildEscapeArea &c, fg::FriComponentInspector &ui)
    {
        ui.DragFloat("Radius", c.radius, 0.1f, 0.5f, 50.0f);
    }

    void DrawPlayerTag(PlayerTag &, fg::FriComponentInspector &ui)
    {
        ui.TextDisabled("Marks the unique player entity");
    }

    void DrawTeam(PokemonTeam &c, fg::FriComponentInspector &ui)
    {
        int team = static_cast<int>(c.team);
        if(ui.SliderInt("Team", team, 0, 1))
        {
            c.team = team;
        }
        ui.TextDisabled("0 player, 1 wild");
    }
} // namespace

FRI_MODULE(module)
{
    RegisterCoreMoveScripts();
    module.Component<PokemonIdentity>("PokemonIdentity", "Pokemon Identity", DrawIdentity)
          .Component<ocean::OceanStyle>("OceanStyle", "Ocean Style", ocean::DrawOceanStyle)
          .Component<PokemonIVs>("PokemonIVs", "Pokemon IVs", DrawIVs)
          .Component<PokemonStats>("PokemonStats", "Pokemon Stats", DrawStats)
          .Component<PokemonTypes>("PokemonTypes", "Pokemon Types", DrawTypes)
          .Component<PokemonVitals>("PokemonVitals", "Pokemon Vitals", DrawVitals)
          .Component<PokemonMoveset>("PokemonMoveset", "Pokemon Moveset", DrawMoveset)
          .Component<PokemonInventory>("PokemonInventory", "Pokemon Inventory", DrawInventory)
          .Component<PokemonCombatState>("PokemonCombatState", "Pokemon Combat State")
          .Component<PokemonStatus>("PokemonStatus", "Pokemon Status")
          .Component<PokemonEffects>("PokemonEffects", "Pokemon Effects")
          .Component<ItemPickup>("ItemPickup", "Item Pickup", DrawPickup)
          .Component<HealingMachine>("HealingMachine", "Healing Machine")
          .Component<PokemonParty>("PokemonParty", "Pokemon Party")
          .Component<TrainerTag>("TrainerTag", "Trainer Tag")
          .Component<TrainerIdentity>("TrainerIdentity", "Trainer Identity")
          .Component<TrainerVitals>("TrainerVitals", "Trainer Vitals")
          .Component<PokemonProjectile>("PokemonProjectile", "Pokemon Projectile")
          .Component<LeechSeedAnchor>("LeechSeedAnchor", "Leech Seed Anchor")
          .Component<LeechDrainOrb>("Leech Drain Orb", "Leech Drain Orb")
          .Component<MoveFxInstance>("MoveFxInstance", "Move FX Instance")
          .Component<StatusFxInstance>("StatusFxInstance", "Status FX Instance")
          .Component<PokemonTeam>("PokemonTeam", "Pokemon Team", DrawTeam)
          .Component<PlayerTag>("PlayerTag", "Player Tag", DrawPlayerTag)
          .Component<WildPokemonAI>("WildPokemonAI", "Wild Pokemon AI")
          .Component<WildSpawnArea>("WildSpawnArea", "Wild Spawn Area", DrawWildSpawn,
                                    DrawWildSpawnGizmos)
          .Component<WildEscapeArea>("WildEscapeArea", "Wild Escape Area", DrawWildEscape)
          .System<PokemonStatsSystem>()
          .System<StaminaRegenSystem>()
          .System<StatusEffectSystem>()
          .System<LeechSeedFxSystem>()
          .System<WildSpawnSystem>()
          .System<WildAISystem>()
          .System<WildLocomotionSystem>()
          .System<PokemonPartySystem>()
          .System<ReleasePokemonSystem>()
          .System<MoveInputSystem>()
          .System<MoveCombatSystem>()
          .System<ProjectileSystem>()
          .System<MoveFxSystem>()
          .System<StatusFxSystem>()
          .System<ItemUseSystem>()
          .System<OceanRenderSystem>("Render")
          .System<PokemonHudSystem>("Render")
          .System<LeechSeedRenderSystem>("Render")
          .System<MoveFxRenderSystem>("Render");
}
