#include "systems/PokemonMovementSystem.hpp"

#include "components/LocomotionTuning.hpp"

#include <Frigga/ECS/TransformUtil.hpp>

#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

void PokemonMovementSystem::Update(float deltaTime)
{
    mDeltaTime = deltaTime;
    CharacterMotorSystem::Update(deltaTime);
}

WildNav::Heading PokemonMovementSystem::Route(const fra::Vec3 &from, const fra::Vec3 &to)
{
    mRoute.age += mDeltaTime;
    mRoute.goal = to;
    if(!mNavigation || !mNavigation->IsReady())
    {
        // The wild AI asks for the bake; until then walk straight.
        mRoute = {};
    }
    else if(WildNav::NeedsPlan(mRoute))
    {
        std::vector<fra::Vec3> points;
        fra::Vec3              end {};
        // Only a point at the trainer's height: a roof or table top is not where they are.
        if(mNavigation->FindNearestPoint(to, end) && std::abs(end.y - to.y) < 1.0f &&
           !mNavigation->FindPath(from, end, points))
        {
            points.clear();
        }
        WildNav::SetPath(mRoute, std::move(points));
    }
    return WildNav::Follow(mRoute, from, to);
}

void PokemonMovementSystem::Avoid(fr::Entity self, fr::Entity leader, const fra::Vec3 &position,
                                  Command &command)
{
    mNeighbours.Clear();
    mRegistry->CreateMutation()->Each(
        [&](fr::Entity other, CharacterControllerComponent &, fg::TransformComponent &transform) {
            // A wild inside a capture ball is disabled and takes up no room.
            if(other != self && mRegistry->IsEnabled(other))
            {
                mNeighbours.Add({static_cast<std::uint64_t>(other), transform.position,
                                 WildBehavior::kBodyRadius});
            }
        });
    mNeighbours.Build();

    WildBehavior::SteerInput in;
    in.pos     = position;
    in.desired = {command.heading->x, 0.0f, command.heading->y};
    // The highest id gives way to everyone: the follower never shoulders others aside.
    in.selfId   = UINT64_MAX;
    in.ignoreId = static_cast<std::uint64_t>(leader); // the goal, approached rather than dodged
    const auto out     = WildBehavior::Steer(in, mNeighbours);
    command.heading    = fra::Vec2 {out.dir.x, out.dir.z};
    command.speedScale = out.speedScale;
}

CharacterMotorSystem::Command PokemonMovementSystem::FollowTrainer(fr::Entity entity)
{
    fr::Entity leader = fr::NullEntity;
    mRegistry->CreateMutation()->Each(
        [&](fr::Entity other, fg::NameComponent &name, CharacterControllerComponent &) {
            if(name.name == "Player")
            {
                leader = other;
            }
        });
    Command command;
    command.heading = fra::Vec2 {0.f};
    if(leader == fr::NullEntity || !mPhysics)
    {
        return command;
    }

    const auto from = fg::TransformUtil::GetWorldPose(*mRegistry, entity).position;
    const auto to   = fg::TransformUtil::GetWorldPose(*mRegistry, leader).position;
    if(entity != mFollower)
    {
        mFollower = entity;
        mFollow   = {};
        mRoute    = {};
    }
    const auto path = Route(from, to);
    // A path that ends short of the trainer still has that gap to cover: head straight for
    // them there, and the stuck timer takes over if that leads nowhere.
    const float gap      = WildNav::FlatDistance(path.end, to);
    const bool  atEnd    = path.remaining < WildNav::kCornerRadius;
    const auto  waypoint = atEnd ? to : path.waypoint;
    const auto  velocity = mPhysics->GetCharacterVelocity(leader);
    const auto  step     = PartyFollow::Follow(
        mFollow, {from.x, from.z}, {waypoint.x, waypoint.z},
        atEnd ? WildNav::FlatDistance(from, to) : path.remaining + gap, mDeltaTime,
        fra::Length(fra::Vec2 {velocity.x, velocity.z}));
    if(step.teleport)
    {
        mRoute = {};
        // Beside the trainer, on the side it was coming from, unless something is in the way.
        fra::Vec3 back {from.x - to.x, 0.f, from.z - to.z};
        back = fra::Length(back) > .001f ? fra::Normalize(back) : fra::Vec3(0, 0, 1);
        fg::QueryFilter filter {};
        filter.ignoreEntity      = static_cast<std::uint64_t>(leader);
        filter.collideWithLayers = PartyFollow::kQueryMask;
        const fra::Vec3 chest {0.f, .8f, 0.f};
        const bool      walled = mPhysics->SphereCast(to + chest, back, .4f, 1.5f, filter).hit;
        mPhysics->TeleportCharacter(entity, walled ? to + fra::Vec3(0, .2f, 0) : to + back * 1.5f);
        return command;
    }
    command.heading = step.heading;
    command.sprint  = step.sprint;
    const float pace = step.sprint ? 1.f : step.pace;
    if(fra::Length(step.heading) > 0.f)
    {
        Avoid(entity, leader, from, command);
        command.speedScale *= pace;
    }
    else if(const float near = WildNav::FlatDistance(from, to); near < 1.2f && near > 1e-3f)
    {
        // Standing and walked into: step out of the trainer's way.
        command.heading = fra::Vec2 {from.x - to.x, from.z - to.z} / near;
    }
    return command;
}

std::optional<CharacterMotorSystem::Command>
PokemonMovementSystem::CommandFor(fr::Entity entity, const fg::NameComponent &name,
                                  const Command &input)
{
    if(!mRegistry->HasComponent<LocomotionClips>(entity))
    {
        return std::nullopt;
    }
    if(name.name == PartyFollow::kName)
    {
        return FollowTrainer(entity);
    }
    if(name.name != "Player")
    {
        return std::nullopt;
    }
    mFollow = {};
    mRoute  = {};
    // The controlled Pokémon always runs; the sprint button is only its dash.
    Command command    = input;
    command.sprint     = true;
    command.freeSprint = true;
    return command;
}

void PokemonMovementSystem::ShapeStep(fr::Entity entity, const CharacterControllerComponent &,
                                      Locomotion::Settings &settings, Locomotion::Input &)
{
    // Species profile (physical limits only); resolved at control switch, not from JSON.
    mRegistry->TryGetComponents<LocomotionTuning>(entity, [&](LocomotionTuning &tuning) {
        settings = Locomotion::Scale(settings, tuning.Profile());
    });
}
