#pragma once

#include "systems/CaptureSequence.hpp"
#include <Freya/Asset/Pose.hpp>
#include <Frigga/Asset/AssetRegistry.hpp>
#include <Frigga/ECS/Components/AnimatorComponent.hpp>
#include <Frigga/ECS/Components/NameComponent.hpp>
#include <Frigga/ECS/Components/TransformComponent.hpp>
#include <Frigga/ECS/TransformUtil.hpp>
#include <algorithm>
#include <string_view>
#include <vector>

// Plays the engine's already-imported clips on the Pokeball prefab. Its meshes are rigid,
// so each skeleton joint maps to the prefab node with the same name.
class BallAnimation
{
    const fg::ModelAsset *model = nullptr;
    std::vector<fr::Entity> joints; // indexed by skeleton joint, NullEntity if missing

    // The prefab bakes the root joint's scale into its parent node.
    bool isRoot(int joint) const { return model->skeleton.parents[joint] < 0; }

    void write(fr::Registry &registry, const fra::AnimationClip &clip, float time)
    {
        fra::LocalPose pose;
        fra::SampleClipInto(model->skeleton, clip, time, pose, false);
        for(const auto &channel : clip.channels)
        {
            const int joint = channel.jointIndex;
            const auto part = joints[joint];
            if(part == fr::NullEntity) continue;
            const auto &local = pose.joints[joint];
            const bool root = isRoot(joint);
            registry.TryGetComponents<fg::TransformComponent>(part, [&](fg::TransformComponent &t) {
                t.position = root ? local.translation / local.scale.x : local.translation;
                t.rotation = local.rotation;
                if(!root) t.scale = glm::max(glm::vec3(.00001f), local.scale);
            });
            fg::TransformUtil::MarkDirty(registry, part);
        }
    }

public:
    void bind(fr::Registry &registry, const fg::AssetRegistry &assets, fr::Entity ball)
    {
        model = nullptr;
        joints.clear();
        registry.TryGetComponents<fg::AnimatorComponent>(ball, [&](fg::AnimatorComponent &anim) {
            model = assets.FindModel(anim.modelSource);
        });
        if(!model) return;
        const auto &names = model->skeleton.names;
        joints.assign(names.size(), fr::NullEntity);
        registry.ForEachDescendantWithParent(ball, [&](fr::Entity child, fr::Entity) {
            registry.TryGetComponents<fg::NameComponent>(child, [&](fg::NameComponent &name) {
                const auto joint = std::ranges::find(names, name.name);
                if(joint != names.end()) joints[joint - names.begin()] = child;
            });
        });
    }

    void apply(fr::Registry &registry, const CaptureSequence &sequence)
    {
        if(!model) return;
        const auto find = [&](std::string_view name) {
            return std::ranges::find(model->clips, name, &fra::AnimationClip::name);
        };
        const bool closed = sequence.stage == CaptureSequence::Stage::Shake ||
                            sequence.stage == CaptureSequence::Stage::Success;
        // Shake rests at time 0 and the lid stays shut once closed, so inactive clips still pose their parts.
        if(const auto shake = find("Catch Shake"); shake != model->clips.end()) write(registry, *shake, 0.f);
        if(const auto close = find("Close"); closed && close != model->clips.end())
            write(registry, *close, close->duration);
        if(const auto active = find(sequence.clip()); active != model->clips.end())
            write(registry, *active, sequence.time);
    }
};
