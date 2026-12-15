#include "ui/PortraitRenderer.hpp"

#include "data/PokemonCatalog.hpp"
#include "ui/PortraitImage.hpp"

#include <chrono>

PortraitRenderer::~PortraitRenderer()
{
    for(const auto &[id, handle]: mEntries)
        if(handle) mPool->Destroy(*handle);
}

void PortraitRenderer::Bind(const skr::Arc<fra::TexturePool> &pool, std::filesystem::path root)
{
    mPool = pool;
    mRoot = std::move(root);
}

std::optional<fra::TextureHandle> PortraitRenderer::Get(const std::string &id)
{
    if(id.empty() || !mPool) return std::nullopt;
    auto [it, inserted] = mEntries.try_emplace(id);
    if(inserted) mQueue.push_back(id);
    return it->second;
}

void PortraitRenderer::Tick()
{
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
