#include "ui/PortraitRenderer.hpp"

#include "data/PokemonCatalog.hpp"

#include <Frigga/Asset/FreyaHandles.hpp>

#include <Freya/Core/LightService.hpp>
#include <Freya/Scene/Scene.hpp>

#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace
{
    constexpr std::uint32_t kPortraitPx         = 128;
    /// Frames the preview is recorded before the snapshot is taken (same as the editor picker).
    constexpr std::uint32_t kCaptureDelayFrames = 2;

    // Head framing, as fractions of the model's height (the bounds are in model space, so the
    // model stays on the origin and the camera target scales with its size).
    /// Height of the face target above the model's feet. Head sits in the upper part of the body.
    constexpr float kFaceHeightFactor = 0.78f;
    /// Half-height of the box that should fill the portrait vertically.
    constexpr float kFaceHalfExtent   = 0.22f;
    /// Half-width of the box as a fraction of the model's wider horizontal side; keeps wide
    /// species (Squirtle-like shells, Bulbasaur-like bulbs) inside the frame.
    constexpr float kFaceHalfWidth    = 0.35f;
    /// Extra room around the box so edges do not touch the portrait border.
    constexpr float kFramingMargin    = 1.25f;
    constexpr float kYawDeg           = 30.0f;
    constexpr float kPitchDeg         = -5.0f;
} // namespace

PortraitRenderer::~PortraitRenderer()
{
    if(mPreview && mRenderer)
    {
        mRenderer->RemoveModelPreview(mPreview.get());
    }
    mPreview.reset();
}

void PortraitRenderer::Bind(const skr::Arc<skr::ServiceProvider> &services,
                            const skr::Arc<fra::TexturePool> &pool,
                            const skr::Arc<fg::AssetRegistry> &assets,
                            const skr::Arc<fra::Renderer> &renderer,
                            const skr::Arc<fra::MeshPool> &meshPool)
{
    mServices = services;
    mPool     = pool;
    mAssets   = assets;
    mRenderer = renderer;
    mMeshPool = meshPool;
}

std::optional<fra::TextureHandle> PortraitRenderer::Get(const std::string &speciesId)
{
    auto [it, inserted] = mEntries.try_emplace(speciesId);
    if(inserted)
    {
        mQueue.push_back(speciesId);
    }
    if(it->second.state == State::Ready)
    {
        return it->second.handle;
    }
    return std::nullopt;
}

void PortraitRenderer::ensurePreview()
{
    if(mPreview || !mServices || !mPool || !mRenderer)
    {
        return;
    }

    mPreview = std::make_unique<fra::UiModelPreview>(mServices, *mPool,
                                                     glm::uvec2 {kPortraitPx, kPortraitPx});
    mRenderer->AddModelPreview(mPreview.get());

    // Key light and a soft fill so the model reads in the square portrait.
    auto &lights = mPreview->Lights();
    lights.AddLight(fra::MakeDirectionalLight(glm::normalize(glm::vec3(-0.45f, -0.55f, -0.7f)),
                                              glm::vec3(1.0f), 2.2f));
    lights.AddLight(fra::MakeDirectionalLight(glm::normalize(glm::vec3(0.6f, 0.2f, 0.5f)),
                                              glm::vec3(0.6f, 0.7f, 1.0f), 0.35f));

    mPreview->SetActive(false);
}

void PortraitRenderer::frameFace(const std::vector<std::uint32_t> &meshIds)
{
    constexpr float kLimit = std::numeric_limits<float>::max();
    glm::vec3       lo {kLimit};
    glm::vec3       hi {-kLimit};
    bool            any = false;
    for(const std::uint32_t meshId : meshIds)
    {
        const auto mesh = fg::AsMeshHandle(meshId);
        if(!mMeshPool || !mMeshPool->Contains(mesh))
        {
            continue;
        }
        const auto &bounds = mMeshPool->GetMesh(mesh);
        lo                 = glm::min(lo, bounds.aabbMin);
        hi                 = glm::max(hi, bounds.aabbMax);
        any                = true;
    }

    auto orbit       = mPreview->Orbit();
    orbit.enabled    = false;
    orbit.autoRotate = false;
    orbit.yawDeg     = kYawDeg;
    orbit.pitchDeg   = kPitchDeg;

    if(!any)
    {
        // No bounds available: keep a generic head-height framing for a unit-sized model.
        orbit.target   = glm::vec3(0.0f, 0.75f, 0.0f);
        orbit.distance = 1.6f;
        mPreview->SetOrbit(orbit);
        return;
    }

    const glm::vec3 size   = hi - lo;
    const float     height = std::max(size.y, 0.01f);
    const float     width  = std::max(size.x, size.z);

    // Target the head: horizontal centre of the model, face height above the feet.
    orbit.target = glm::vec3((lo.x + hi.x) * 0.5f, lo.y + height * kFaceHeightFactor,
                             (lo.z + hi.z) * 0.5f);

    // Size the box that must fit the portrait, then solve the distance so it spans the vertical
    // field of view (fov is half-angle based: half-extent / tan(fov / 2)).
    const float halfExtent = std::max(height * kFaceHalfExtent, width * kFaceHalfWidth);
    const float halfFov    = glm::radians(orbit.fovDegrees * 0.5f);
    orbit.distance         = halfExtent * kFramingMargin / std::tan(halfFov);

    mPreview->SetOrbit(orbit);
}

void PortraitRenderer::fail(const std::string &speciesId)
{
    mEntries[speciesId].state = State::Failed;
}

void PortraitRenderer::beginCapture(const std::string &speciesId)
{
    const SpeciesDef *species = FindSpecies(speciesId);
    if(species == nullptr || species->model.empty() || !mAssets)
    {
        fail(speciesId);
        return;
    }

    const auto model = mAssets->LoadModel(species->model);
    if(!model || model->submeshes.empty())
    {
        fail(speciesId);
        return;
    }

    ensurePreview();
    if(!mPreview)
    {
        fail(speciesId);
        return;
    }

    // One species on the stage at a time: replace whatever the last capture left behind.
    auto &scene = mPreview->PreviewScene();
    scene.Clear();
    std::vector<std::uint32_t> meshIds;
    meshIds.reserve(model->submeshes.size());
    for(const auto &part : model->submeshes)
    {
        meshIds.push_back(part.meshId);
        if(part.materialId == 0)
        {
            continue;
        }
        fra::Scene::Instance instance {};
        instance.mesh     = fg::AsMeshHandle(part.meshId);
        instance.material = fg::AsMaterialHandle(part.materialId);
        scene.Add(instance);
    }
    frameFace(meshIds);

    mActiveId = speciesId;
    mFrames   = 0;
    mActive   = true;
    mPreview->SetActive(true);
}

void PortraitRenderer::finishCapture()
{
    auto &entry = mEntries[mActiveId];
    entry.state = State::Failed;

    const fra::TextureHandle snapshot =
        mPreview->CaptureSnapshot(*mPool, glm::uvec2 {kPortraitPx, kPortraitPx});
    if(snapshot.IsValid() && mPool->Contains(snapshot))
    {
        entry.handle = snapshot;
        entry.state  = State::Ready;
    }

    mPreview->SetActive(false);
    mActive = false;
    mActiveId.clear();
}

void PortraitRenderer::Tick()
{
    if(mActive)
    {
        if(++mFrames >= kCaptureDelayFrames)
        {
            finishCapture();
        }
        return;
    }

    while(!mQueue.empty())
    {
        std::string next = std::move(mQueue.front());
        mQueue.pop_front();
        beginCapture(next);
        if(mActive)
        {
            return;
        }
    }
}
