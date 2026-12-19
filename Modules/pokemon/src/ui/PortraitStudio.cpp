#include "ui/PortraitStudio.hpp"

#include <Frigga/Asset/FreyaHandles.hpp>
#include <Frigga/ECS/Components/PostProcessComponent.hpp>
#include <Frigga/Rendering/PostProcessCatalog.hpp>
#include <Frigga/Scene/Prefab.hpp>
#include <Frigga/ECS/Components/AnimatorComponent.hpp>
#include <Frigga/ECS/Components/MaterialComponent.hpp>
#include <Frigga/ECS/Components/MeshComponent.hpp>
#include <Frigga/ECS/Components/NameComponent.hpp>
#include <Frigga/ECS/Components/TransformComponent.hpp>
#include <Frigga/ECS/TransformUtil.hpp>

#include <Freya/Asset/Pose.hpp>
#include <Freya/Core/LightService.hpp>
#include <Freya/Builders/PostProcessBuilder.hpp>
#include <Freya/Core/Renderer.hpp>
#include <Freya/WindowOptions.hpp>

#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

namespace
{
    constexpr int kExtent = 192;
    constexpr int kPaletteTimeoutFrames = 120;
    // The snapshot copies what the preview recorded in an earlier frame.
    constexpr int kCaptureDelayFrames = 3;
    // Visible height as a multiple of the head size. Raise it to zoom out.
    constexpr float kMargin = 1.9f;
    // Species show a face-sized window: a fixed part (every head has some width beyond its jaw
    // joint) plus a share of the head-to-jaw distance. Fitted to Bulbasaur, Charmander and
    // Squirtle, whose jaw distances are 0.076, 0.074 and 0.149.
    constexpr float kCreatureBase = .19f;
    constexpr float kCreatureJawShare = 2.4f;

    struct Framing
    {
        glm::vec3 target {0.f};
        float size = 1.f;     // Head size, scaled by kMargin for the trainer.
        float visible = 0.f;  // World height the portrait shows; 0 means size * kMargin.
    };

    // Head joint plus its direct children (jaw, ears, eyes). Falls back to the top of the
    // skeleton so a model without a "Head" joint still gets a usable bust.
    std::optional<Framing> FrameHead(const fra::Skeleton &skeleton, const fra::LocalPose &pose,
                                     bool faceOnly)
    {
        if(skeleton.JointCount() == 0) return std::nullopt;
        const auto globals = fra::LocalToGlobal(skeleton, pose);
        const auto position = [&](std::size_t joint) { return glm::vec3(globals[joint][3]); };

        // Some models carry helper rigs far from the character (Bulbasaur has a second, tiny
        // skeleton and a joint at -300000), so measure the body without the extremes.
        std::vector<float> heights;
        for(std::size_t i = 0; i < globals.size(); ++i) heights.push_back(position(i).y);
        std::ranges::sort(heights);
        const float lo = heights[heights.size() / 20], hi = heights[heights.size() - 1 - heights.size() / 20];
        const float height = std::max(1.15f * (hi - lo), .01f);

        // Prefer the exact name: "Head" also matches helper joints such as "Head_50".
        const auto exact = std::ranges::find(skeleton.names, std::string("Head"));
        const auto head = exact != skeleton.names.end() ? static_cast<std::int32_t>(exact - skeleton.names.begin())
                                                         : fra::FindJointIndex(skeleton, "Head");
        if(head < 0) return Framing{{0.f, lo + .88f * height, 0.f}, .3f * height};

        // The Head joint sits at the base of the neck, so aim at the middle of its children.
        // Species heads carry ears, horns and bulbs as extra children that would blow the size
        // up, so for them only the jaw counts: head-to-jaw is a steady measure of the face.
        const auto isJaw = [&](std::size_t joint) { return skeleton.names[joint].find("Jaw") != std::string::npos; };
        bool hasJaw = false;
        for(std::size_t i = 0; i < globals.size(); ++i)
            hasJaw = hasJaw || (skeleton.parents[i] == head && isJaw(i));
        const bool jawOnly = faceOnly && hasJaw;

        float reach = 0.f;
        glm::vec3 sum = position(head);
        int count = 1;
        for(std::size_t i = 0; i < globals.size(); ++i)
            if(skeleton.parents[i] == head && (!jawOnly || isJaw(i)))
            {
                reach = std::max(reach, glm::distance(position(i), position(head)));
                sum += position(i);
                ++count;
            }
        Framing framing{sum / float(count), std::max(2.f * reach, .24f * height)};
        if(jawOnly) framing.visible = kCreatureBase + kCreatureJawShare * reach;
        return framing;
    }
} // namespace

PortraitStudio::~PortraitStudio()
{
    if(mPreview && mScene && mScene->GetRenderer()) mScene->GetRenderer()->RemoveModelPreview(mPreview.get());
}

void PortraitStudio::Bind(const skr::Arc<fg::Scene> &scene, const skr::Arc<fr::Registry> &registry,
                          const skr::Arc<fra::TexturePool> &pool,
                          const skr::Arc<fg::AssetRegistry> &assets)
{
    mScene = scene;
    mRegistry = registry;
    mPool = pool;
    mAssets = assets;
}

void PortraitStudio::Setup()
{
    if(mPreview) return;
    mPreview = std::make_unique<fra::UiModelPreview>(mScene->GetWindowServices(), *mPool,
                                                     glm::uvec2{kExtent, kExtent});
    mScene->GetRenderer()->AddModelPreview(mPreview.get());

    auto &lights = mPreview->Lights();
    lights.AddLight(fra::MakeDirectionalLight(glm::normalize(glm::vec3(.55f, -.65f, -.68f)),
                                              glm::vec3(1.f), 2.4f));
    lights.AddLight(fra::MakeDirectionalLight(glm::normalize(glm::vec3(-.6f, -.1f, -.5f)),
                                              glm::vec3(.7f, .75f, 1.f), .5f));

    fra::UiModelPreviewLook look;
    look.ssao = false;
    look.bloom = false;
    look.shadows = false;
    look.ambientColor = glm::vec3(.86f, .88f, 1.f);
    look.ambientIntensity = .35f;
    look.background = glm::vec4(0.f);
    mPreview->SetLook(look);
    mPreview->SetActive(false);
    AddSceneEffects();
}

// Mirror the scene's own profile (cel shading, colour grade) so portraits match the world.
void PortraitStudio::AddSceneEffects()
{
    const auto &services = mScene->GetWindowServices();
    const auto builder = services->GetService<fra::PostProcessBuilder>();
    const auto options = services->GetService<fra::WindowOptions>();
    if(!builder) return;
    const bool reverseZ = options && fra::HasFlag(options->renderFlags, fra::RenderFlags::ReverseZ);

    mRegistry->CreateMutation()->Each([&](fr::Entity, fg::PostProcessComponent &source) {
        const bool supported = source.kind == fg::PostProcessKind::Cell ||
                               source.kind == fg::PostProcessKind::ColorGrade;
        if(!source.enabled || source.scope != fg::PostProcessScope::Scene || !supported) return;
        auto component = source;
        // Corner darkening would show through the round frame.
        component.vignette = 0.f;
        fg::ConfigurePostProcessBuilder(*builder, "Portrait" + component.name, component);
        auto effect = builder->Build();
        if(!effect) return;
        fg::ApplyPostProcessPushConstants(*effect, {.timeSec = 0.f, .reverseZ = reverseZ, .component = &component});
        fg::SyncPostProcessMaterials(*effect, component);
        mPreview->AddPostProcess(effect);
        mEffects.push_back(std::move(effect));
    });
}

void PortraitStudio::Clear()
{
    for(const auto id: mInstances) mPreview->PreviewScene().Remove(id);
    mInstances.clear();
    if(mPose != fr::NullEntity && mRegistry)
    {
        std::vector<fr::Entity> doomed {mPose};
        mRegistry->ForEachDescendantWithParent(mPose, [&](fr::Entity child, fr::Entity) { doomed.push_back(child); });
        for(const auto entity: doomed) mRegistry->DestroyEntity(entity);
    }
    mPose = fr::NullEntity;
    mParts.clear();
    mPreview->SetActive(false);
    mBusy = false;
    mPopulated = false;
}

bool PortraitStudio::Populate()
{
    std::uint32_t offset = fra::kNoSkin, count = 0;
    mRegistry->TryGetComponents<fg::AnimatorComponent>(mPose, [&](fg::AnimatorComponent &anim) {
        offset = anim.boneOffset;
        count = anim.boneCount;
    });
    if(offset == fra::kNoSkin || count == 0) return false;

    for(const auto &part: mParts)
    {
        fra::Scene::Instance instance;
        instance.mesh = fg::AsMeshHandle(part.mesh);
        instance.material = fg::AsMaterialHandle(part.material);
        instance.flags = fra::SceneInstanceFlags::Skinned;
        instance.boneOffset = offset;
        instance.boneCount = count;
        const auto id = mPreview->PreviewScene().Add(instance);
        mPreview->PreviewScene().SetTransform(id, part.world);
        mInstances.push_back(id);
    }
    if(mInstances.empty()) return false;
    mPreview->SetActive(true);
    return true;
}

bool PortraitStudio::Begin(const std::string &model, const std::string &prefab,
                           const std::string &idleClip, float frame)
{
    if(mBusy || !mScene || !mScene->GetRenderer() || !mRegistry || !mPool || !mAssets) return false;
    mModel = mAssets->FindModel(model);
    if(!mModel || !mModel->skinned) return false;

    const auto clip = std::ranges::find(mModel->clips, idleClip, &fra::AnimationClip::name);
    const auto pose = clip == mModel->clips.end()
                          ? fra::RestLocalPose(mModel->skeleton)
                          : fra::SampleClip(mModel->skeleton, *clip, 0.f, false);
    auto framing = FrameHead(mModel->skeleton, pose, !prefab.empty());
    if(!framing) return false;
    if(frame > 0.f) framing->visible = frame;

    Setup();
    glm::mat4 world {1.f};
    mParts.clear();
    if(prefab.empty())
    {
        mPose = mRegistry->CreateEntity(fg::NameComponent {.name = "PortraitPose"}, fg::TransformComponent {},
                                        fg::AnimatorComponent {.modelSource = model});
        for(const auto &submesh: mModel->submeshes)
            // Rigid helpers and reference geometry are not part of the character.
            if(!submesh.rigid) mParts.push_back({submesh.meshId, submesh.materialId});
    }
    else
    {
        // Instantiate the species visual only to borrow its materials and transforms. Its meshes
        // are stripped before the next frame, so nothing is drawn in the world.
        if(!fg::Prefab::Load(*mAssets, *mScene, prefab, fr::NullEntity, mPose) || mPose == fr::NullEntity)
        {
            mPose = fr::NullEntity;
            return false;
        }
        mRegistry->ExecuteTasks();
        mRegistry->TryGetComponents<fg::TransformComponent>(mPose, [](fg::TransformComponent &t) { t.position = glm::vec3(0.f); });
        fg::TransformUtil::RefreshWorld(*mRegistry, mPose);
        world = fg::TransformUtil::GetWorldMatrix(*mRegistry, mPose);
        std::vector<fr::Entity> visuals;
        mRegistry->ForEachDescendantWithParent(mPose, [&](fr::Entity child, fr::Entity) { visuals.push_back(child); });
        for(const auto entity: visuals)
        {
            std::uint32_t mesh = 0, material = 0;
            const bool drawn = mRegistry->TryGetComponents<fg::MeshComponent, fg::MaterialComponent>(
                entity, [&](fg::MeshComponent &m, fg::MaterialComponent &mat) {
                    mesh = m.meshId;
                    material = mat.materialId;
                });
            if(!drawn) continue;
            const auto submesh = std::ranges::find(mModel->submeshes, mesh, &fg::ModelSubmeshAsset::meshId);
            if(submesh != mModel->submeshes.end() && !submesh->rigid)
                mParts.push_back({mesh, material, fg::TransformUtil::GetWorldMatrix(*mRegistry, entity)});
            mRegistry->RemoveComponent<fg::MeshComponent>(entity);
        }
        // The framing is in model space; the visual root may scale or offset it.
        framing->target = glm::vec3(world * glm::vec4(framing->target, 1.f));
        framing->size *= glm::length(glm::vec3(world[0]));
        framing->visible *= glm::length(glm::vec3(world[0]));
    }
    if(mParts.empty())
    {
        Clear();
        return false;
    }
    // Frozen on frame 0 of Idle. The animation system owns the palette, so it stays valid.
    mRegistry->TryGetComponents<fg::AnimatorComponent>(mPose, [&](fg::AnimatorComponent &anim) {
        anim.clipName = idleClip;
        anim.timeSec = 0.f;
        anim.playing = false;
        anim.loop = false;
        anim.useGpu = false;
        anim.useAnimGraph = false;
    });
    mRegistry->ExecuteTasks();

    auto orbit = mPreview->Orbit();
    orbit.enabled = false;
    orbit.autoRotate = false;
    orbit.target = framing->target;
    orbit.fovDegrees = 30.f;
    const float visible = framing->visible > 0.f ? framing->visible : kMargin * framing->size;
    orbit.distance = visible / (2.f * std::tan(glm::radians(orbit.fovDegrees) * .5f));
    orbit.nearPlane = .01f * orbit.distance;
    orbit.farPlane = 20.f * orbit.distance;
    orbit.yawDeg = 12.f;
    orbit.pitchDeg = 4.f;
    mPreview->SetOrbit(orbit);
    mBusy = true;
    mPopulated = false;
    mAge = 0;
    return true;
}

std::optional<fra::TextureHandle> PortraitStudio::Tick()
{
    if(!mBusy) return std::nullopt;
    ++mAge;
    if(!mPopulated)
    {
        if(Populate())
        {
            mPopulated = true;
            mAge = 0;
        }
        else if(mAge > kPaletteTimeoutFrames)
            Clear();
        return std::nullopt;
    }
    if(mAge < kCaptureDelayFrames) return std::nullopt;
    const auto snapshot = mPreview->CaptureSnapshot(*mPool, glm::uvec2{kExtent, kExtent});
    Clear();
    if(snapshot.IsValid() && mPool->Contains(snapshot)) return snapshot;
    return std::nullopt;
}
