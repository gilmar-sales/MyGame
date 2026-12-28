#include "data/PokemonCatalog.hpp"
#include "data/WildTypes.hpp"

#include <simdjson.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace
{
    std::vector<SpeciesDef> &SpeciesTable()
    {
        static std::vector<SpeciesDef> table;
        return table;
    }

    bool &SpeciesLoaded()
    {
        static bool loaded = false;
        return loaded;
    }

    bool ParseElement(std::string_view name, ElementType &out)
    {
        if(name == "None")
        {
            out = ElementType::None;
            return true;
        }
        for(int i = 0; i < static_cast<int>(ElementType::Count); ++i)
        {
            const auto type = static_cast<ElementType>(i);
            if(ElementTypeName(type) == name)
            {
                out = type;
                return true;
            }
        }
        return false;
    }

    // Optional-field readers: an absent key keeps the struct default and succeeds; a present
    // key with the wrong type fails and sets @p error.
    bool ReadString(const simdjson::dom::element &obj, std::string_view key, std::string &out,
                    std::string &error)
    {
        simdjson::dom::element value;
        const simdjson::error_code absent = obj.at_key(key).get(value);
        if(absent == simdjson::NO_SUCH_FIELD)
        {
            return true;
        }
        std::string_view text;
        if(absent || value.get_string().get(text))
        {
            error = "'" + std::string(key) + "' must be a string";
            return false;
        }
        out = std::string(text);
        return true;
    }

    bool ReadInt(const simdjson::dom::element &obj, std::string_view key, int &out, std::string &error)
    {
        simdjson::dom::element value;
        const simdjson::error_code absent = obj.at_key(key).get(value);
        if(absent == simdjson::NO_SUCH_FIELD)
        {
            return true;
        }
        std::int64_t number = 0;
        if(absent || value.get_int64().get(number))
        {
            error = "'" + std::string(key) + "' must be an integer";
            return false;
        }
        out = static_cast<int>(number);
        return true;
    }

    bool ReadFloat(const simdjson::dom::element &obj, std::string_view key, float &out, std::string &error)
    {
        simdjson::dom::element value;
        const simdjson::error_code absent = obj.at_key(key).get(value);
        if(absent == simdjson::NO_SUCH_FIELD)
        {
            return true;
        }
        double number = 0.0;
        if(absent || value.get_double().get(number))
        {
            error = "'" + std::string(key) + "' must be a number";
            return false;
        }
        out = static_cast<float>(number);
        return true;
    }

    bool ReadElement(const simdjson::dom::element &obj, std::string_view key, ElementType &out,
                     std::string &error)
    {
        std::string name;
        if(!ReadString(obj, key, name, error))
        {
            return false;
        }
        if(name.empty())
        {
            return true;
        }
        if(!ParseElement(name, out))
        {
            error = "unknown element '" + name + "' in '" + std::string(key) + "'";
            return false;
        }
        return true;
    }

    bool ReadPersonality(const simdjson::dom::element &obj, std::string_view key, int &out,
                         std::string &error)
    {
        std::string name;
        if(!ReadString(obj, key, name, error))
        {
            return false;
        }
        if(name.empty())
        {
            return true;
        }
        std::int64_t value = 0;
        if(!WildPersonality::Parse(name, value))
        {
            error = "unknown personality '" + name + "' in '" + std::string(key) +
                    "' (Aggressive, Peaceful, Skittish, Cowardly)";
            return false;
        }
        out = static_cast<int>(value);
        return true;
    }

    // "clips" is an optional object of role -> clip name. Unknown keys are rejected so a typo
    // like "wlak" does not silently fall back to idle.
    bool ReadClips(const simdjson::dom::element &entry, SpeciesClips &clips, std::string &error)
    {
        simdjson::dom::element node;
        const simdjson::error_code absent = entry.at_key("clips").get(node);
        if(absent == simdjson::NO_SUCH_FIELD)
        {
            return true;
        }
        simdjson::dom::object object;
        if(absent || node.get_object().get(object))
        {
            error = "'clips' must be an object";
            return false;
        }
        for(const simdjson::dom::key_value_pair field : object)
        {
            std::string_view name;
            std::string_view clip;
            if(field.value.get_string().get(clip))
            {
                error = "clip '" + std::string(field.key) + "' must be a string";
                return false;
            }
            name = field.key;
            std::string *target = nullptr;
            if(name == "idle")            target = &clips.idle;
            else if(name == "walk")       target = &clips.walk;
            else if(name == "run")        target = &clips.run;
            else if(name == "ko")         target = &clips.ko;
            else if(name == "physical")   target = &clips.physical;
            else if(name == "special")    target = &clips.special;
            else if(name == "status")     target = &clips.status;
            else if(name == "battleIdle") target = &clips.battleIdle;
            else if(name == "sleep")      target = &clips.sleep;
            else if(name == "alert")      target = &clips.alert;
            else if(name == "jumpStart")  target = &clips.jumpStart;
            else if(name == "jumpRise")   target = &clips.jumpRise;
            else if(name == "jumpApex")   target = &clips.jumpApex;
            else if(name == "jumpFall")   target = &clips.jumpFall;
            else if(name == "jumpLand")   target = &clips.jumpLand;
            else if(name == "turnLeft")   target = &clips.turnLeft;
            else if(name == "turnRight")  target = &clips.turnRight;
            else if(name == "startWalk")  target = &clips.startWalk;
            else if(name == "startRun")   target = &clips.startRun;
            else if(name == "stopWalk")   target = &clips.stopWalk;
            else if(name == "stopRun")    target = &clips.stopRun;
            if(target == nullptr)
            {
                error = "unknown clip role '" + std::string(name) + "'";
                return false;
            }
            *target = std::string(clip);
        }
        return true;
    }

    // "locomotion" is an optional object. A bad value never fails the catalog: it is reported
    // (species + field) on stderr and the default is kept, so the game still starts.
    bool ReadLocomotion(const simdjson::dom::element &entry, SpeciesDef &def, std::string &error)
    {
        simdjson::dom::element node;
        const simdjson::error_code absent = entry.at_key("locomotion").get(node);
        if(absent == simdjson::NO_SUCH_FIELD)
        {
            return true;
        }
        simdjson::dom::object object;
        if(absent || node.get_object().get(object))
        {
            error = "'locomotion' must be an object";
            return false;
        }
        const auto warn = [&](std::string_view field, const char *why) {
            std::fprintf(stderr, "[pokemon] species '%s': locomotion.%.*s %s; using default\n",
                         def.id.c_str(), static_cast<int>(field.size()), field.data(), why);
        };
        SpeciesLocomotion loc;
        for(const simdjson::dom::key_value_pair field : object)
        {
            const std::string_view name = field.key;
            float *target = nullptr;
            float  lo = 0.0f;
            float  hi = 1e6f;
            bool   positive = false;
            if(name == "accelMul")            { target = &loc.accelMul; positive = true; hi = 4.0f; }
            else if(name == "brakeMul")       { target = &loc.brakeMul; positive = true; hi = 4.0f; }
            else if(name == "turnMul")        { target = &loc.turnMul; positive = true; hi = 4.0f; }
            else if(name == "restMin")        { target = &loc.restMin; hi = 60.0f; }
            else if(name == "restMax")        { target = &loc.restMax; hi = 60.0f; }
            else if(name == "wanderRange")    { target = &loc.wanderRange; positive = true; hi = 4.0f; }
            else if(name == "personalMargin") { target = &loc.personalMargin; hi = 2.0f; }
            if(target == nullptr)
            {
                error = "unknown locomotion field '" + std::string(name) + "'";
                return false;
            }
            double number = 0.0;
            if(field.value.get_double().get(number) || !std::isfinite(number))
            {
                warn(name, "must be a finite number");
                continue;
            }
            const float value = static_cast<float>(number);
            if((positive && value <= 0.0f) || value < lo || value > hi)
            {
                warn(name, positive ? "is out of range (> 0 required)" : "is out of range");
                continue;
            }
            *target = value;
        }
        if(loc.restMin > loc.restMax)
        {
            warn("restMin", "is greater than restMax");
            loc.restMin = SpeciesLocomotion {}.restMin;
            loc.restMax = SpeciesLocomotion {}.restMax;
        }
        def.locomotion = loc;
        return true;
    }

    // "moves" is an optional array of up to four catalog ids for attack slots 1-4. Empty
    // strings keep a slot unassigned; any other id must exist in the move catalog.
    bool ReadMoves(const simdjson::dom::element &entry, std::array<std::string, 4> &moves,
                   std::string &error)
    {
        simdjson::dom::element node;
        const simdjson::error_code absent = entry.at_key("moves").get(node);
        if(absent == simdjson::NO_SUCH_FIELD)
        {
            return true;
        }
        simdjson::dom::array list;
        if(absent || node.get_array().get(list))
        {
            error = "'moves' must be an array";
            return false;
        }
        std::size_t slot = 0;
        for(const simdjson::dom::element item : list)
        {
            if(slot >= moves.size())
            {
                error = "'moves' takes at most 4 entries";
                return false;
            }
            std::string_view id;
            if(item.get_string().get(id))
            {
                error = "'moves' entries must be strings";
                return false;
            }
            if(!id.empty() && FindMove(id) == nullptr)
            {
                error = "unknown move '" + std::string(id) + "' in 'moves'";
                return false;
            }
            moves[slot++] = std::string(id);
        }
        return true;
    }

    bool ParseSpeciesEntry(const simdjson::dom::element &entry, SpeciesDef &def, std::string &error)
    {
        if(!ReadString(entry, "id", def.id, error))
        {
            return false;
        }
        if(def.id.empty())
        {
            error = "every species needs a non-empty 'id'";
            return false;
        }
        return ReadElement(entry, "primary", def.primary, error) &&
               ReadElement(entry, "secondary", def.secondary, error) &&
               ReadInt(entry, "baseHp", def.baseHp, error) &&
               ReadInt(entry, "baseAtk", def.baseAtk, error) &&
               ReadInt(entry, "baseDef", def.baseDef, error) &&
               ReadInt(entry, "baseSpAtk", def.baseSpAtk, error) &&
               ReadInt(entry, "baseSpDef", def.baseSpDef, error) &&
               ReadInt(entry, "baseSpeed", def.baseSpeed, error) &&
               ReadFloat(entry, "baseStamina", def.baseStamina, error) &&
               ReadInt(entry, "baseExp", def.baseExp, error) &&
               ReadPersonality(entry, "defaultPersonality", def.defaultPersonality, error) &&
               ReadString(entry, "displayName", def.displayName, error) &&
               ReadString(entry, "prefab", def.prefab, error) &&
               ReadString(entry, "portrait", def.portrait, error) &&
               ReadString(entry, "model", def.model, error) &&
               ReadFloat(entry, "portraitFrame", def.portraitFrame, error) &&
               ReadMoves(entry, def.moves, error) &&
               ReadClips(entry, def.clips, error) &&
               ReadLocomotion(entry, def, error);
    }
} // namespace

namespace
{
    constexpr std::array<MoveDef, 39> kMoves {{
        MoveDef {.id          = "tackle",
                 .name        = "Tackle",
                 .description = "Lunge forward and ram the foe. Quick melee blow with a short recoil.",
                 .element     = ElementType::Normal,
                 .category    = MoveCategory::Physical,
                 .delivery    = MoveDelivery::Melee,
                 .power       = 40.0f,
                 .stamina     = 10.0f,
                 .cooldown    = 1.20f,
                 .range       = 1.7f,
                 .radius      = 0.7f,
                 .lungeDistance  = 1.15f,
                 .lungeDuration  = 0.14f,
                 .recoilDistance = 0.45f,
                 .recoilDuration = 0.12f,
                 },
        MoveDef {.id          = "headbutt",
                 .name        = "Headbutt",
                 .description = "Charge into the target with a heavy head strike. Stuns and knocks them back.",
                 .element     = ElementType::Normal,
                 .category    = MoveCategory::Physical,
                 .delivery    = MoveDelivery::Melee,
                 .power       = 60.0f,
                 .stamina     = 28.0f,
                 .cooldown    = 3.00f,
                 .range       = 2.1f,
                 .radius      = 0.85f,
                 .lungeDistance  = 2.5f,
                 .lungeDuration  = 0.34f,
                 .chargeSpeed    = 10.0f,
                 .stunDuration   = 0.55f,
                 .knockbackSpeed = 9.0f,
                 },
        MoveDef {.id          = "razor_leaf",
                 .name        = "Razor Leaf",
                 .description = "Spray a fan of sharp leaves that fly toward foes at range.",
                 .element     = ElementType::Grass,
                 .category    = MoveCategory::Special,
                 .delivery    = MoveDelivery::Projectile,
                 .power       = 50.0f,
                 .stamina     = 22.0f,
                 .cooldown    = 2.40f,
                 .range       = 10.0f,
                 .radius      = 0.35f,
                 .projectileCount  = 9,
                 .projectileSpeed  = 14.0f,
                 .projectileLife   = 0.85f,
                 .projectileRadius = 0.18f,
                 .projectileSpread = 0.28f,
                 .projectileScale  = 0.1f,
                 },
        MoveDef {.id          = "leech_seed",
                 .name        = "Leech Seed",
                 .description = "Plant a seed that drains HP over time and heals you for the damage dealt.",
                 .element     = ElementType::Grass,
                 .category    = MoveCategory::Status,
                 .delivery    = MoveDelivery::StatusRanged,
                 .power       = 0.0f,
                 .stamina     = 25.0f,
                 .cooldown    = 8.00f,
                 .range       = 9.0f,
                 .radius      = 0.4f,
                 .statusDuration   = 8.0f,
                 .statusDps        = 0.015f,
                 .healRatio        = 1.0f,
                 .projectileCount  = 1,
                 .projectileSpeed  = 9.0f,
                 .projectileLife   = 1.4f,
                 .projectileRadius = 0.28f,
                 .projectileSpread = 0.0f,
                 .projectileScale  = 0.28f,
                 .projectileStyle  = ProjectileStyle::Seed,
                 },
        MoveDef {.id          = "solar_beam",
                 .name        = "Solar Beam",
                 .description = "Charge briefly, then fire a powerful grass beam in a long line.",
                 .element     = ElementType::Grass,
                 .category    = MoveCategory::Special,
                 .delivery    = MoveDelivery::Beam,
                 .power       = 85.0f,
                 .stamina     = 45.0f,
                 .cooldown    = 6.00f,
                 .range       = 12.0f,
                 .radius      = 0.45f,
                 .chargeSec   = 0.8f,
                 },
        MoveDef {.id          = "ember",
                 .name        = "Ember",
                 .description = "Fire three embers that scorch the ground and burn foes on contact.",
                 .element     = ElementType::Fire,
                 .category    = MoveCategory::Special,
                 .delivery    = MoveDelivery::Projectile,
                 .power       = 40.0f,
                 .stamina     = 15.0f,
                 .cooldown    = 1.50f,
                 .range       = 8.0f,
                 .radius      = 0.4f,
                 .projectileCount  = 3,
                 .projectileSpeed  = 11.0f,
                 .projectileLife   = 2.0f,
                 .projectileRadius = 0.16f,
                 .projectileSpread = 0.145f,
                 .projectileScale  = 0.16f,
                 .projectileStyle  = ProjectileStyle::Ember,
                 .inflict          = StatusEffectKind::Burn,
                 .inflictDuration  = 4.0f,
                 .inflictIntensity = 0.015f,
                 .inflictInterval  = 1.0f,
                 },
        MoveDef {.id          = "poison_sting",
                 .name        = "Poison Sting",
                 .description = "Jab a barbed stinger into the foe. May poison it.",
                 .element     = ElementType::Poison,
                 .category    = MoveCategory::Physical,
                 .delivery    = MoveDelivery::Melee,
                 .power       = 25.0f,
                 .stamina     = 12.0f,
                 .cooldown    = 1.20f,
                 .range       = 1.7f,
                 .radius      = 0.6f,
                 .lungeDistance  = 0.8f,
                 .lungeDuration  = 0.12f,
                 .inflict          = StatusEffectKind::Poison,
                 .inflictDuration  = 6.0f,
                 .inflictIntensity = 0.0125f,
                 .inflictInterval  = 1.0f,
                 },
        MoveDef {.id          = "scratch",
                 .name        = "Scratch",
                 .description = "Rake the foe with sharp claws. Quick close-range blow.",
                 .element     = ElementType::Normal,
                 .category    = MoveCategory::Physical,
                 .delivery    = MoveDelivery::Melee,
                 .power       = 38.0f,
                 .stamina     = 8.0f,
                 .cooldown    = 0.90f,
                 .range       = 1.6f,
                 .radius      = 0.6f,
                 },
        MoveDef {.id          = "vine_whip",
                 .name        = "Vine Whip",
                 .description = "Lash the foe with a vine. Medium reach, lands at full extension.",
                 .element     = ElementType::Grass,
                 .category    = MoveCategory::Physical,
                 .delivery    = MoveDelivery::Melee,
                 .power       = 42.0f,
                 .stamina     = 12.0f,
                 .cooldown    = 1.40f,
                 .range       = 3.2f,
                 .radius      = 0.45f,
                 .chargeSec   = 0.2f, // the hit resolves at full extension
                 },
        MoveDef {.id          = "bubble",
                 .name        = "Bubble",
                 .description = "Fire a fan of bubbles that burst on contact.",
                 .element     = ElementType::Water,
                 .category    = MoveCategory::Special,
                 .delivery    = MoveDelivery::Projectile,
                 .power       = 40.0f,
                 .stamina     = 16.0f,
                 .cooldown    = 1.70f,
                 .range       = 8.0f,
                 .radius      = 0.3f,
                 .projectileCount  = 5,
                 .projectileSpeed  = 10.0f,
                 .projectileLife   = 0.9f,
                 .projectileRadius = 0.18f,
                 .projectileSpread = 0.1745f, // ±10 degrees
                 .projectileScale  = 0.14f,
                 .projectileStyle  = ProjectileStyle::Bubble,
                 },
        MoveDef {.id          = "water_gun",
                 .name        = "Water Gun",
                 .description = "Blast a jet of water in a straight line. Stops at the first obstacle.",
                 .element     = ElementType::Water,
                 .category    = MoveCategory::Special,
                 .delivery    = MoveDelivery::Beam,
                 .power       = 52.0f,
                 .stamina     = 22.0f,
                 .cooldown    = 2.40f,
                 .range       = 9.0f,
                 .radius      = 0.4f,
                 .stopsAtObstacle = true,
                 },
        MoveDef {.id          = "flamethrower",
                 .name        = "Flamethrower",
                 .description = "Scorch the foe with a stream of fire. Stops at the first obstacle.",
                 .element     = ElementType::Fire,
                 .category    = MoveCategory::Special,
                 .delivery    = MoveDelivery::Beam,
                 .power       = 65.0f,
                 .stamina     = 30.0f,
                 .cooldown    = 3.40f,
                 .range       = 6.0f,
                 .radius      = 0.5f,
                 .stopsAtObstacle = true,
                 },
        MoveDef {.id = "peck", .name = "Peck",
                 .description = "Jab forward with the beak, then hop back.",
                 .element = ElementType::Flying, .category = MoveCategory::Physical,
                 .delivery = MoveDelivery::Melee, .power = 35.f, .stamina = 8.f,
                 .cooldown = 0.9f, .range = 0.85f, .radius = 0.38f,
                 .lungeDistance = 0.65f, .lungeDuration = 0.10f,
                 .recoilDistance = 0.24f, .recoilDuration = 0.12f},
        MoveDef {.id = "sand_attack", .name = "Sand Attack",
                 .description = "Kick up sand to disrupt the target's aim for 5 seconds.",
                 .element = ElementType::Ground, .category = MoveCategory::Status,
                 .delivery = MoveDelivery::StatusRanged, .stamina = 14.f,
                 .cooldown = 5.5f, .range = 6.f, .radius = 0.32f,
                 .projectileCount = 1, .projectileSpeed = 10.f, .projectileLife = 0.6f,
                 .projectileRadius = 0.32f, .projectileStyle = ProjectileStyle::Sand,
                 .inflict = StatusEffectKind::AccuracyDown, .inflictDuration = 5.f},
        MoveDef {.id = "gust", .name = "Gust",
                 .description = "Send a spinning gust of wind straight ahead.",
                 .element = ElementType::Flying, .category = MoveCategory::Special,
                 .delivery = MoveDelivery::Projectile, .power = 40.f, .stamina = 15.f,
                 .cooldown = 1.8f, .range = 9.f, .radius = 0.36f,
                 .projectileCount = 1, .projectileSpeed = 12.f, .projectileLife = 0.75f,
                 .projectileRadius = 0.36f, .projectileStyle = ProjectileStyle::Gust},
        MoveDef {.id = "wing_attack", .name = "Wing Attack",
                 .description = "Rush forward and strike with a sweeping wing.",
                 .element = ElementType::Flying, .category = MoveCategory::Physical,
                 .delivery = MoveDelivery::Melee, .power = 60.f, .stamina = 23.f,
                 .cooldown = 2.6f, .range = 1.1f, .radius = 0.85f,
                 .lungeDistance = 2.f, .lungeDuration = 0.24f,
                 .chargeSpeed = 10.f},
        // --- Melee -------------------------------------------------------------------------
        MoveDef {.id = "bug_bite", .name = "Bug Bite",
                 .description = "Snap at the foe with sharp mandibles.",
                 .element = ElementType::Bug, .category = MoveCategory::Physical,
                 .delivery = MoveDelivery::Melee, .power = 45.f, .stamina = 12.f,
                 .cooldown = 1.3f, .range = 1.6f, .radius = 0.6f, .fxId = "scratch"},
        MoveDef {.id = "quick_attack", .name = "Quick Attack",
                 .description = "Dash in at high speed and strike the foe.",
                 .element = ElementType::Normal, .category = MoveCategory::Physical,
                 .delivery = MoveDelivery::Melee, .power = 35.f, .stamina = 10.f,
                 .cooldown = 0.9f, .range = 2.2f, .radius = 0.6f,
                 .lungeDistance = 1.8f, .lungeDuration = 0.12f, .fxId = "tackle"},
        MoveDef {.id = "karate_chop", .name = "Karate Chop",
                 .description = "Chop the foe with a sharp hand strike.",
                 .element = ElementType::Fighting, .category = MoveCategory::Physical,
                 .delivery = MoveDelivery::Melee, .power = 50.f, .stamina = 14.f,
                 .cooldown = 1.4f, .range = 1.6f, .radius = 0.6f, .fxId = "scratch"},
        MoveDef {.id = "bite", .name = "Bite",
                 .description = "Clamp down on the foe with sharp teeth.",
                 .element = ElementType::Normal, .category = MoveCategory::Physical,
                 .delivery = MoveDelivery::Melee, .power = 52.f, .stamina = 14.f,
                 .cooldown = 1.6f, .range = 1.6f, .radius = 0.6f,
                 .lungeDistance = 0.6f, .lungeDuration = 0.12f, .fxId = "scratch"},
        MoveDef {.id = "hyper_fang", .name = "Hyper Fang",
                 .description = "Bite down with huge fangs. High power, long recovery.",
                 .element = ElementType::Normal, .category = MoveCategory::Physical,
                 .delivery = MoveDelivery::Melee, .power = 65.f, .stamina = 24.f,
                 .cooldown = 3.0f, .range = 1.7f, .radius = 0.6f,
                 .lungeDistance = 1.2f, .lungeDuration = 0.14f, .fxId = "scratch"},
        MoveDef {.id = "fury_attack", .name = "Fury Attack",
                 .description = "A quick flurry of jabs. Light blows with a short recoil.",
                 .element = ElementType::Normal, .category = MoveCategory::Physical,
                 .delivery = MoveDelivery::Melee, .power = 42.f, .stamina = 12.f,
                 .cooldown = 1.2f, .range = 1.2f, .radius = 0.45f,
                 .lungeDistance = 0.7f, .lungeDuration = 0.1f,
                 .recoilDistance = 0.25f, .recoilDuration = 0.12f, .fxId = "peck"},
        MoveDef {.id = "body_slam", .name = "Body Slam",
                 .description = "Leap onto the foe with the full body. May stun on hit.",
                 .element = ElementType::Normal, .category = MoveCategory::Physical,
                 .delivery = MoveDelivery::Melee, .power = 65.f, .stamina = 28.f,
                 .cooldown = 3.6f, .range = 2.1f, .radius = 0.85f,
                 .lungeDistance = 2.2f, .lungeDuration = 0.32f,
                 .chargeSpeed = 9.f, .stunDuration = 0.4f, .knockbackSpeed = 6.f,
                 .fxId = "headbutt"},
        MoveDef {.id = "take_down", .name = "Take Down",
                 .description = "A reckless full-body charge that knocks the foe back hard.",
                 .element = ElementType::Normal, .category = MoveCategory::Physical,
                 .delivery = MoveDelivery::Melee, .power = 72.f, .stamina = 32.f,
                 .cooldown = 4.0f, .range = 2.6f, .radius = 0.85f,
                 .lungeDistance = 3.0f, .lungeDuration = 0.36f,
                 .chargeSpeed = 11.f, .knockbackSpeed = 9.f, .fxId = "headbutt"},
        MoveDef {.id = "mega_kick", .name = "Mega Kick",
                 .description = "A powerful kick after a brief wind-up.",
                 .element = ElementType::Normal, .category = MoveCategory::Physical,
                 .delivery = MoveDelivery::Melee, .power = 82.f, .stamina = 42.f,
                 .cooldown = 5.5f, .range = 1.9f, .radius = 0.7f,
                 .chargeSec = 0.35f, // the hit resolves after the wind-up, like vine_whip
                 .lungeDistance = 1.2f, .lungeDuration = 0.18f, .fxId = "tackle"},
        MoveDef {.id = "earthquake", .name = "Earthquake",
                 .description = "Stomp the ground to shake foes nearby. Stuns on hit.",
                 .element = ElementType::Ground, .category = MoveCategory::Physical,
                 .delivery = MoveDelivery::Melee, .power = 78.f, .stamina = 45.f,
                 .cooldown = 6.0f, .range = 3.2f, .radius = 1.6f,
                 .chargeSec = 0.4f, .stunDuration = 0.5f, .fxId = "headbutt"},
        // --- Projectile (Orb) --------------------------------------------------------------
        MoveDef {.id = "thundershock", .name = "Thunder Shock",
                 .description = "Fire a small bolt of lightning straight ahead.",
                 .element = ElementType::Electric, .category = MoveCategory::Special,
                 .delivery = MoveDelivery::Projectile, .power = 40.f, .stamina = 15.f,
                 .cooldown = 1.5f, .range = 8.f, .radius = 0.35f,
                 .projectileCount = 1, .projectileSpeed = 15.f, .projectileLife = 0.55f,
                 .projectileRadius = 0.3f, .projectileScale = 0.14f,
                 .projectileStyle = ProjectileStyle::Orb, .fxId = "orb"},
        MoveDef {.id = "thunder", .name = "Thunder",
                 .description = "Hurl a crackling bolt of lightning. Stuns on hit.",
                 .element = ElementType::Electric, .category = MoveCategory::Special,
                 .delivery = MoveDelivery::Projectile, .power = 82.f, .stamina = 42.f,
                 .cooldown = 5.5f, .range = 10.f, .radius = 0.5f,
                 .stunDuration = 0.4f,
                 .projectileCount = 1, .projectileSpeed = 18.f, .projectileLife = 0.6f,
                 .projectileRadius = 0.45f, .projectileScale = 0.32f,
                 .projectileStyle = ProjectileStyle::Orb, .fxId = "orb"},
        MoveDef {.id = "psywave", .name = "Psywave",
                 .description = "Send a wave of psychic energy at the foe.",
                 .element = ElementType::Psychic, .category = MoveCategory::Special,
                 .delivery = MoveDelivery::Projectile, .power = 45.f, .stamina = 16.f,
                 .cooldown = 1.8f, .range = 8.f, .radius = 0.35f,
                 .projectileCount = 1, .projectileSpeed = 9.f, .projectileLife = 0.9f,
                 .projectileRadius = 0.32f, .projectileScale = 0.2f,
                 .projectileStyle = ProjectileStyle::Orb, .fxId = "orb"},
        MoveDef {.id = "psychic", .name = "Psychic",
                 .description = "Blast the foe with a strong psychic force.",
                 .element = ElementType::Psychic, .category = MoveCategory::Special,
                 .delivery = MoveDelivery::Projectile, .power = 75.f, .stamina = 38.f,
                 .cooldown = 4.8f, .range = 10.f, .radius = 0.5f,
                 .projectileCount = 1, .projectileSpeed = 12.f, .projectileLife = 0.85f,
                 .projectileRadius = 0.45f, .projectileScale = 0.34f,
                 .projectileStyle = ProjectileStyle::Orb, .fxId = "orb"},
        MoveDef {.id = "acid", .name = "Acid",
                 .description = "Spit three globs of acid that may poison the foe.",
                 .element = ElementType::Poison, .category = MoveCategory::Special,
                 .delivery = MoveDelivery::Projectile, .power = 42.f, .stamina = 16.f,
                 .cooldown = 1.8f, .range = 7.f, .radius = 0.35f,
                 .projectileCount = 3, .projectileSpeed = 10.f, .projectileLife = 0.7f,
                 .projectileRadius = 0.2f, .projectileSpread = 0.16f, .projectileScale = 0.13f,
                 .projectileStyle = ProjectileStyle::Orb,
                 .inflict = StatusEffectKind::Poison, .inflictDuration = 4.f,
                 .inflictIntensity = 0.01f, .fxId = "orb"},
        MoveDef {.id = "rock_throw", .name = "Rock Throw",
                 .description = "Hurl a heavy rock at the foe.",
                 .element = ElementType::Rock, .category = MoveCategory::Physical,
                 .delivery = MoveDelivery::Projectile, .power = 52.f, .stamina = 20.f,
                 .cooldown = 2.4f, .range = 8.f, .radius = 0.4f,
                 .projectileCount = 1, .projectileSpeed = 11.f, .projectileLife = 0.75f,
                 .projectileRadius = 0.35f, .projectileScale = 0.3f,
                 .projectileStyle = ProjectileStyle::Orb, .fxId = "orb"},
        MoveDef {.id = "hydro_pump", .name = "Hydro Pump",
                 .description = "Blast five forceful water orbs in a tight spread.",
                 .element = ElementType::Water, .category = MoveCategory::Special,
                 .delivery = MoveDelivery::Projectile, .power = 82.f, .stamina = 42.f,
                 .cooldown = 5.5f, .range = 10.f, .radius = 0.5f,
                 .projectileCount = 5, .projectileSpeed = 17.f, .projectileLife = 0.6f,
                 .projectileRadius = 0.25f, .projectileSpread = 0.05f, .projectileScale = 0.2f,
                 .projectileStyle = ProjectileStyle::Orb, .fxId = "orb"},
        MoveDef {.id = "fire_blast", .name = "Fire Blast",
                 .description = "Launch a blazing fireball. May burn the foe.",
                 .element = ElementType::Fire, .category = MoveCategory::Special,
                 .delivery = MoveDelivery::Projectile, .power = 82.f, .stamina = 42.f,
                 .cooldown = 5.5f, .range = 9.f, .radius = 0.5f,
                 .projectileCount = 1, .projectileSpeed = 12.f, .projectileLife = 0.75f,
                 .projectileRadius = 0.55f, .projectileScale = 0.42f,
                 .projectileStyle = ProjectileStyle::Orb,
                 .inflict = StatusEffectKind::Burn, .inflictDuration = 4.f,
                 .inflictIntensity = 0.015f, .fxId = "orb"},
        // --- Status (thrown orb, applies an effect on hit) ---------------------------------
        MoveDef {.id = "string_shot", .name = "String Shot",
                 .description = "Fire sticky string that lowers the foe's accuracy.",
                 .element = ElementType::Bug, .category = MoveCategory::Status,
                 .delivery = MoveDelivery::StatusRanged, .stamina = 14.f,
                 .cooldown = 5.5f, .range = 6.f, .radius = 0.32f,
                 .projectileCount = 1, .projectileSpeed = 10.f, .projectileLife = 0.6f,
                 .projectileRadius = 0.32f, .projectileScale = 0.18f,
                 .projectileStyle = ProjectileStyle::Orb,
                 .inflict = StatusEffectKind::AccuracyDown, .inflictDuration = 5.f,
                 .fxId = "orb"},
        MoveDef {.id = "thunder_wave", .name = "Thunder Wave",
                 .description = "Send a jolt of electricity that stuns the foe briefly.",
                 .element = ElementType::Electric, .category = MoveCategory::Status,
                 .delivery = MoveDelivery::StatusRanged, .stamina = 22.f,
                 .cooldown = 9.f, .range = 7.f, .radius = 0.32f,
                 .stunDuration = 1.6f,
                 .projectileCount = 1, .projectileSpeed = 10.f, .projectileLife = 0.7f,
                 .projectileRadius = 0.32f, .projectileScale = 0.18f,
                 .projectileStyle = ProjectileStyle::Orb,
                 .inflict = StatusEffectKind::Stun, .inflictDuration = 1.6f,
                 .fxId = "orb"},
        MoveDef {.id = "glare", .name = "Glare",
                 .description = "Stare the foe down and stun them briefly.",
                 .element = ElementType::Normal, .category = MoveCategory::Status,
                 .delivery = MoveDelivery::StatusRanged, .stamina = 22.f,
                 .cooldown = 9.f, .range = 6.f, .radius = 0.32f,
                 .stunDuration = 1.4f,
                 .projectileCount = 1, .projectileSpeed = 10.f, .projectileLife = 0.6f,
                 .projectileRadius = 0.32f, .projectileScale = 0.18f,
                 .projectileStyle = ProjectileStyle::Orb,
                 .inflict = StatusEffectKind::Stun, .inflictDuration = 1.4f,
                 .fxId = "orb"},
        MoveDef {.id = "stun_spore", .name = "Stun Spore",
                 .description = "Scatter spores that stun the foe briefly.",
                 .element = ElementType::Grass, .category = MoveCategory::Status,
                 .delivery = MoveDelivery::StatusRanged, .stamina = 22.f,
                 .cooldown = 9.f, .range = 6.f, .radius = 0.32f,
                 .stunDuration = 1.5f,
                 .projectileCount = 1, .projectileSpeed = 10.f, .projectileLife = 0.6f,
                 .projectileRadius = 0.32f, .projectileScale = 0.18f,
                 .projectileStyle = ProjectileStyle::Orb,
                 .inflict = StatusEffectKind::Stun, .inflictDuration = 1.5f,
                 .fxId = "orb"},
        MoveDef {.id = "sing", .name = "Sing",
                 .description = "Sing a lulling song that stuns the foe briefly.",
                 .element = ElementType::Normal, .category = MoveCategory::Status,
                 .delivery = MoveDelivery::StatusRanged, .stamina = 26.f,
                 .cooldown = 11.f, .range = 7.f, .radius = 0.32f,
                 .stunDuration = 2.2f,
                 .projectileCount = 1, .projectileSpeed = 10.f, .projectileLife = 0.7f,
                 .projectileRadius = 0.32f, .projectileScale = 0.18f,
                 .projectileStyle = ProjectileStyle::Orb,
                 .inflict = StatusEffectKind::Stun, .inflictDuration = 2.2f,
                 .fxId = "orb"},
    }};

} // namespace

const MoveDef *FindMove(std::string_view id)
{
    for(const MoveDef &move : kMoves)
    {
        if(move.id == id)
        {
            return &move;
        }
    }
    return nullptr;
}

std::string_view FxId(std::string_view moveId)
{
    const MoveDef *m = FindMove(moveId);
    return (m && !m->fxId.empty()) ? m->fxId : moveId;
}

bool LoadSpeciesCatalog(const std::filesystem::path &resourcesRoot, std::string *error)
{
    if(error)
    {
        error->clear();
    }
    if(SpeciesLoaded())
    {
        return true;
    }

    const std::string file = (resourcesRoot / "Config" / "pokemon.json").string();
    auto fail = [&](const std::string &message) {
        if(error)
        {
            *error = file + ": " + message;
        }
        return false;
    };

    simdjson::dom::parser parser;
    simdjson::dom::element doc;
    if(const simdjson::error_code e = parser.load(file).get(doc); e)
    {
        return fail(std::string(simdjson::error_message(e)));
    }

    simdjson::dom::element list;
    simdjson::dom::array   entries;
    if(doc.at_key("species").get(list) || list.get_array().get(entries))
    {
        return fail("'species' must be an array");
    }

    std::vector<SpeciesDef> table;
    for(const simdjson::dom::element entry : entries)
    {
        SpeciesDef def;
        std::string entryError;
        if(!ParseSpeciesEntry(entry, def, entryError))
        {
            return fail(entryError);
        }
        const bool duplicate = std::any_of(table.begin(), table.end(),
                                           [&](const SpeciesDef &d) { return d.id == def.id; });
        if(duplicate)
        {
            return fail("duplicate species '" + def.id + "'");
        }
        table.push_back(std::move(def));
    }

    SpeciesTable() = std::move(table);
    SpeciesLoaded() = true;
    return true;
}

const SpeciesDef *FindSpecies(std::string_view id)
{
    for(const SpeciesDef &species : SpeciesTable())
    {
        if(species.id == id)
        {
            return &species;
        }
    }
    return nullptr;
}

std::size_t MoveCatalogSize()
{
    return kMoves.size();
}

const MoveDef *MoveAt(std::size_t index)
{
    if(index >= kMoves.size())
    {
        return nullptr;
    }
    return &kMoves[index];
}

std::size_t SpeciesCatalogSize()
{
    return SpeciesTable().size();
}

const SpeciesDef *SpeciesAt(std::size_t index)
{
    if(index >= SpeciesTable().size())
    {
        return nullptr;
    }
    return &SpeciesTable()[index];
}

std::string_view ClipFor(std::string_view speciesId, ClipRole role)
{
    const SpeciesDef *species = FindSpecies(speciesId);
    if(species == nullptr)
    {
        return {};
    }
    const SpeciesClips &clips = species->clips;
    const std::string *clip = nullptr;
    switch(role)
    {
    case ClipRole::Idle:     clip = &clips.idle;     break;
    case ClipRole::Walk:     clip = &clips.walk;     break;
    case ClipRole::Run:      clip = &clips.run;      break;
    case ClipRole::Ko:       clip = &clips.ko;       break;
    case ClipRole::Physical: clip = &clips.physical; break;
    case ClipRole::Special:  clip = &clips.special;  break;
    case ClipRole::Status:   clip = &clips.status;   break;
    case ClipRole::BattleIdle: clip = &clips.battleIdle; break;
    case ClipRole::Sleep:      clip = &clips.sleep;      break;
    case ClipRole::Alert:      clip = &clips.alert;      break;
    case ClipRole::JumpStart:  clip = &clips.jumpStart;  break;
    case ClipRole::JumpRise:   clip = &clips.jumpRise;   break;
    case ClipRole::JumpApex:   clip = &clips.jumpApex;   break;
    case ClipRole::JumpFall:   clip = &clips.jumpFall;   break;
    case ClipRole::JumpLand:   clip = &clips.jumpLand;   break;
    case ClipRole::TurnLeft:   return clips.turnLeft;
    case ClipRole::TurnRight:  return clips.turnRight;
    case ClipRole::StartWalk:  return clips.startWalk;
    case ClipRole::StartRun:   return clips.startRun;
    case ClipRole::StopWalk:   return clips.stopWalk;
    case ClipRole::StopRun:    return clips.stopRun;
    }
    if(clip != nullptr && !clip->empty())
    {
        return *clip;
    }
    return clips.idle; // missing role: stay on idle rather than sliding into a wrong pose
}

ClipRole ClipRoleForMove(MoveCategory category)
{
    switch(category)
    {
    case MoveCategory::Special: return ClipRole::Special;
    case MoveCategory::Status:  return ClipRole::Status;
    case MoveCategory::Physical:
    default:                    return ClipRole::Physical;
    }
}

std::vector<std::string> ParseSpeciesList(std::string_view csv)
{
    std::vector<std::string> ids;
    std::size_t start = 0;
    while(start <= csv.size())
    {
        std::size_t end = csv.find(',', start);
        if(end == std::string_view::npos)
        {
            end = csv.size();
        }
        std::string_view token = csv.substr(start, end - start);
        const std::size_t first = token.find_first_not_of(" \t");
        const std::size_t last  = token.find_last_not_of(" \t");
        if(first != std::string_view::npos)
        {
            std::string id(token.substr(first, last - first + 1));
            if(std::find(ids.begin(), ids.end(), id) == ids.end())
            {
                ids.push_back(std::move(id));
            }
        }
        start = end + 1;
    }
    return ids;
}

std::string JoinSpeciesList(const std::vector<std::string> &ids)
{
    std::string out;
    for(const std::string &id : ids)
    {
        if(!out.empty())
        {
            out += ',';
        }
        out += id;
    }
    return out;
}
