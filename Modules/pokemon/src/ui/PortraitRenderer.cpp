#include "ui/PortraitRenderer.hpp"

#include "data/PokemonCatalog.hpp"

#include <Frigga/Asset/FreyaHandles.hpp>

#include <simdjson.h>

#include <Freya/Core/LightService.hpp>
#include <Freya/Scene/Scene.hpp>

#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>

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

    bool ReadVec3(simdjson::dom::array values, glm::vec3 &out)
    {
        std::array<float, 3> v {};
        std::size_t          i = 0;
        for(simdjson::dom::element value : values)
        {
            if(i >= v.size())
            {
                return false;
            }
            if(auto d = value.get_double(); !d.error())
            {
                v[i] = static_cast<float>(d.value_unsafe());
            }
            else if(auto n = value.get_int64(); !n.error())
            {
                v[i] = static_cast<float>(n.value_unsafe());
            }
            else
            {
                return false;
            }
            ++i;
        }
        if(i != v.size())
        {
            return false;
        }
        out = glm::vec3 {v[0], v[1], v[2]};
        return true;
    }

    /// Union of the POSITION accessor min/max over every mesh of a binary glTF (GLB). glTF requires
    /// those bounds on POSITION accessors, so no vertex decoding is needed. Node transforms are not
    /// applied: the preview draws the meshes as stored, so the bounds are in the same space.
    bool ReadGlbPositionBounds(const std::filesystem::path &file, glm::vec3 &lo, glm::vec3 &hi)
    {
        constexpr std::uint32_t kGlbMagic = 0x46546C67; // "glTF"
        constexpr std::uint32_t kJsonChunk = 0x4E4F534A; // "JSON"

        std::ifstream in(file, std::ios::binary);
        if(!in)
        {
            return false;
        }
        // magic, version, length, chunk length, chunk type
        std::array<std::uint32_t, 5> header {};
        in.read(reinterpret_cast<char *>(header.data()), sizeof(header));
        if(!in || header[0] != kGlbMagic || header[4] != kJsonChunk)
        {
            return false;
        }
        std::string json(header[3], '\0');
        in.read(json.data(), static_cast<std::streamsize>(json.size()));
        if(!in)
        {
            return false;
        }

        simdjson::dom::parser parser;
        simdjson::dom::element doc;
        if(parser.parse(json).get(doc))
        {
            return false;
        }
        simdjson::dom::array accessors;
        simdjson::dom::array meshes;
        if(doc["accessors"].get(accessors) || doc["meshes"].get(meshes))
        {
            return false;
        }

        bool found = false;
        for(simdjson::dom::element mesh : meshes)
        {
            simdjson::dom::array primitives;
            if(mesh["primitives"].get(primitives))
            {
                continue;
            }
            for(simdjson::dom::element primitive : primitives)
            {
                std::uint64_t position = 0;
                if(primitive["attributes"]["POSITION"].get(position))
                {
                    continue;
                }
                simdjson::dom::element accessor;
                if(accessors.at(position).get(accessor))
                {
                    continue;
                }
                simdjson::dom::array minValues;
                simdjson::dom::array maxValues;
                glm::vec3             mn {};
                glm::vec3             mx {};
                if(accessor["min"].get(minValues) || accessor["max"].get(maxValues) ||
                   !ReadVec3(minValues, mn) || !ReadVec3(maxValues, mx))
                {
                    continue;
                }
                lo    = found ? glm::min(lo, mn) : mn;
                hi    = found ? glm::max(hi, mx) : mx;
                found = true;
            }
        }
        return found;
    }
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
                            const skr::Arc<fra::Renderer> &renderer)
{
    mServices = services;
    mPool     = pool;
    mAssets   = assets;
    mRenderer = renderer;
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

void PortraitRenderer::frameFace(bool hasBounds, const glm::vec3 &lo, const glm::vec3 &hi)
{
    auto orbit       = mPreview->Orbit();
    orbit.enabled    = false;
    orbit.autoRotate = false;
    orbit.yawDeg     = kYawDeg;
    orbit.pitchDeg   = kPitchDeg;

    if(!hasBounds)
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
    for(const auto &part : model->submeshes)
    {
        if(part.materialId == 0)
        {
            continue;
        }
        fra::Scene::Instance instance {};
        instance.mesh     = fg::AsMeshHandle(part.meshId);
        instance.material = fg::AsMaterialHandle(part.materialId);
        scene.Add(instance);
    }
    glm::vec3 lo {0.0f};
    glm::vec3 hi {0.0f};
    const bool hasBounds =
        ReadGlbPositionBounds(std::filesystem::path(mAssets->ResourcesRoot()) / species->model,
                              lo, hi);
    frameFace(hasBounds, lo, hi);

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
