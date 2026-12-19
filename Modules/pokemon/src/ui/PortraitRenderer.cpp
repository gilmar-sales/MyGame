#include "ui/PortraitRenderer.hpp"

#include "data/PokemonCatalog.hpp"
#include "ui/PortraitImage.hpp"

#include <chrono>

PortraitRenderer::~PortraitRenderer()
{
    for(const auto &[id, handle]: mEntries)
        if(handle) mPool->Destroy(*handle);
}

void PortraitRenderer::Bind(const skr::Arc<fra::TexturePool> &pool, std::filesystem::path root,
                            const skr::Arc<fg::Scene> &scene, const skr::Arc<fr::Registry> &registry,
                            const skr::Arc<fg::AssetRegistry> &assets)
{
    mPool = pool;
    mStudio.Bind(scene, registry, pool, assets);
    mRoot = std::move(root);
}

std::optional<fra::TextureHandle> PortraitRenderer::Get(const std::string &id)
{
    if(id.empty() || !mPool) return std::nullopt;
    auto [it, inserted] = mEntries.try_emplace(id);
    if(inserted) mStudioQueue.push_back(id);
    return it->second;
}

void PortraitRenderer::Tick()
{
    if(!mStudioId.empty())
    {
        if(auto done = mStudio.Tick()) mEntries[mStudioId] = *done;
        if(mStudio.Idle())
        {
            if(!mEntries[mStudioId]) mQueue.push_back(mStudioId); // capture failed
            mStudioId.clear();
        }
    }
    else if(!mStudioQueue.empty())
    {
        const auto id = mStudioQueue.front();
        mStudioQueue.pop_front();
        bool started = false;
        if(id == "trainer:red")
            started = mStudio.Begin("Models/CharacterRed.glb");
        else if(const auto *species = FindSpecies(id); species && !species->model.empty() && !species->prefab.empty())
        {
            const auto idle = ClipFor(id, ClipRole::Idle);
            started = mStudio.Begin(species->model, species->prefab, idle.empty() ? "Idle" : std::string(idle),
                                    species->portraitFrame);
        }
        if(started) mStudioId = id;
        else mQueue.push_back(id); // CPU fallback
    }

    if(mPending.valid())
    {
        if(mPending.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
        auto pixels = mPending.get();
        if(!pixels.empty())
        {
            auto handle =
                mPool->CreateTextureFromMemory(pixels.data(), portrait::Size, portrait::Size);
            if(handle.IsValid() && mPool->Contains(handle)) mEntries[mQueue.front()] = handle;
        }
        mQueue.pop_front();
    }

    // Copy paths before dispatch. The worker never touches the registry or the GPU.
    while(!mQueue.empty())
    {
        const auto &id = mQueue.front();
        if(id == "trainer:red")
        {
            mPending = std::async(std::launch::async, portrait::Render, mRoot,
                                  "Models/CharacterRed.glb", "");
            break;
        }
        const auto *species = FindSpecies(id);
        if(species && !species->model.empty() && !species->prefab.empty())
        {
            mPending = std::async(std::launch::async, portrait::Render, mRoot, species->model,
                                  species->prefab);
            break;
        }
        mQueue.pop_front();
    }
}
