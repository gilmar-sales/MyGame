#include "ui/PortraitImage.hpp"

#include <SDL3/SDL_surface.h>
#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <glm/glm.hpp>
#include <simdjson.h>

#include <algorithm>
#include <cmath>
#include <memory>

namespace
{
    glm::vec3 Vec(const aiVector3D &v)
    {
        return {v.x, v.y, v.z};
    }

    struct Part
    {
        const aiMesh *mesh;
        std::filesystem::path albedo;
        bool eyes;
    };

    struct Bounds
    {
        glm::vec3 lo{INFINITY}, hi{-INFINITY};
        void Add(glm::vec3 p)
        {
            lo = glm::min(lo, p);
            hi = glm::max(hi, p);
        }
        bool Valid() const
        {
            return hi.x > lo.x;
        }
        glm::vec3 Center() const
        {
            return (lo + hi) * .5f;
        }
    };

    struct Shot
    {
        glm::vec3 target;
        float width, yaw, pitch;
    };

    // Fit only visible geometry in the glTF bind pose. A bulb, tail or extended
    // arms should not change the framing of a rigged head.
    Shot Camera(const std::vector<Part> &parts)
    {
        Bounds body, head, eyes;
        for(const auto &part: parts)
        {
            const auto &mesh = *part.mesh;
            for(unsigned i = 0; i < mesh.mNumVertices; ++i)
            {
                const auto p = Vec(mesh.mVertices[i]);
                body.Add(p);
                if(part.eyes) eyes.Add(p);
            }
            for(unsigned i = 0; i < mesh.mNumBones; ++i)
            {
                const auto &bone = *mesh.mBones[i];
                std::string_view name(bone.mName.C_Str());
                if(name != "Head" && name != "Jaw" && !name.starts_with("Ear.")) continue;
                for(unsigned j = 0; j < bone.mNumWeights; ++j)
                {
                    const auto &w = bone.mWeights[j];
                    if(w.mWeight >= .45f) head.Add(Vec(mesh.mVertices[w.mVertexId]));
                }
            }
        }
        if(!head.Valid())
        {
            if(eyes.Valid()) return {eyes.Center(), (eyes.hi.x - eyes.lo.x) * 1.55f, -12.f, 5.f};
            const float height = body.hi.y - body.lo.y;
            return {body.Center() + glm::vec3(0, .25f * height, 0), std::max(.65f * height, .01f),
                    -12.f, 5.f};
        }

        const auto size = head.hi - head.lo;
        auto target     = head.Center();
        // Leave room below the chin. Use the eye plane to infer the front,
        // with +Z as the bind-space convention for single-atlas characters.
        float yaw = 0.f, pitch = 0.f;
        if(eyes.Valid())
        {
            const auto front     = eyes.Center() - target;
            const float distance = std::hypot(front.x, front.z);
            if(distance > .01f * size.x)
            {
                yaw   = glm::degrees(std::atan2(front.x, front.z));
                pitch = glm::clamp(glm::degrees(std::atan2(front.y, distance)), -3.f, 3.f);
            }
        }
        target.y -= .055f * size.y;
        return {target, 1.20f * std::max(size.x, size.y), yaw - 12.f, pitch + 4.f};
    }

    struct Vertex
    {
        glm::vec3 position, normal;
        glm::vec2 uv;
    };

    float Cross(glm::vec2 a, glm::vec2 b)
    {
        return a.x * b.y - a.y * b.x;
    }

    int Texel(float u, int size)
    {
        return std::min(static_cast<int>((u - std::floor(u)) * size), size - 1);
    }

    // Render into a private depth buffer so the game camera, lighting, post effects
    // and the previous frame's preview cannot affect a portrait.
    struct Canvas
    {
        static constexpr int N           = portrait::Size;
        std::vector<float> depth         = std::vector<float>(N * N, -INFINITY);
        std::vector<std::uint8_t> pixels = std::vector<std::uint8_t>(N * N * 4);

        void Triangle(const Vertex &a, const Vertex &b, const Vertex &c, const SDL_Surface &map)
        {
            const glm::vec2 p = a.position, u = b.position - a.position,
                            v = c.position - a.position;
            const float area  = Cross(u, v);
            if(std::abs(area) < 1e-6f) return;
            const glm::ivec2 lo =
                glm::max(glm::ivec2(0), glm::ivec2(glm::min(p, glm::min(p + u, p + v))));
            const glm::ivec2 hi =
                glm::min(glm::ivec2(N - 1), glm::ivec2(glm::max(p, glm::max(p + u, p + v))));
            const auto light = glm::normalize(glm::vec3(-0.55f, 0.65f, 0.68f));
            for(int y = lo.y; y <= hi.y; ++y)
                for(int x = lo.x; x <= hi.x; ++x)
                {
                    const glm::vec2 d = glm::vec2(x + 0.5f, y + 0.5f) - p;
                    const float s = Cross(d, v) / area, t = Cross(u, d) / area, r = 1.f - s - t;
                    if(std::min({s, t, r}) < -1e-5f) continue;
                    const int i   = y * N + x;
                    const float z = a.position.z * r + b.position.z * s + c.position.z * t;
                    if(z <= depth[i]) continue;

                    const auto uv   = a.uv * r + b.uv * s + c.uv * t;
                    const auto *src = static_cast<const std::uint8_t *>(map.pixels) +
                                      Texel(uv.y, map.h) * map.pitch + Texel(uv.x, map.w) * 4;
                    if(src[3] < 128) continue;
                    const auto normal = glm::normalize(a.normal * r + b.normal * s + c.normal * t);
                    const float l     = glm::dot(normal, light);
                    // Three cel bands in sRGB, with a cooler shadow.
                    const glm::vec3 shade = l < 0.08f   ? glm::vec3(.66f, .63f, .74f)
                                            : l < 0.48f ? glm::vec3(.86f, .84f, .91f)
                                                        : glm::vec3(1.f);
                    for(int k = 0; k < 3; ++k)
                        pixels[i * 4 + k] = static_cast<std::uint8_t>(src[k] * shade[k]);
                    pixels[i * 4 + 3] = 255;
                    depth[i]          = z;
                }
        }

        bool Draw(const aiMesh &mesh, SDL_Surface *image, Shot shot)
        {
            using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;
            Surface source(image, SDL_DestroySurface);
            if(!source || !mesh.HasNormals() || !mesh.HasTextureCoords(0)) return false;
            Surface map(SDL_ConvertSurface(source.get(), SDL_PIXELFORMAT_RGBA32),
                        SDL_DestroySurface);
            if(!map) return false;

            const float yaw = glm::radians(shot.yaw), pitch = glm::radians(shot.pitch);
            const glm::vec3 eye(std::sin(yaw) * std::cos(pitch), std::sin(pitch),
                                std::cos(yaw) * std::cos(pitch));
            const glm::vec3 right(std::cos(yaw), 0, -std::sin(yaw));
            const glm::vec3 up = glm::cross(eye, right);
            std::vector<Vertex> vertices(mesh.mNumVertices);
            for(unsigned i = 0; i < mesh.mNumVertices; ++i)
            {
                auto p      = Vec(mesh.mVertices[i]) - shot.target;
                auto uv     = mesh.mTextureCoords[0][i];
                vertices[i] = {
                    {N * (.5f + glm::dot(p, right) / shot.width),
                     N * (.5f - glm::dot(p, up) / shot.width), glm::dot(p, eye)},
                    Vec(mesh.mNormals[i]),
                    {uv.x, 1.f - uv.y}
                };
            }
            for(unsigned i = 0; i < mesh.mNumFaces; ++i)
            {
                const auto &face = mesh.mFaces[i];
                const auto *idx  = face.mIndices;
                if(face.mNumIndices == 3)
                    Triangle(vertices[idx[0]], vertices[idx[1]], vertices[idx[2]], *map);
            }
            return true;
        }
    };
} // namespace

std::vector<std::uint8_t> portrait::Render(const std::filesystem::path &root,
                                           const std::string &model, const std::string &prefab)
{
    Assimp::Importer importer;
    const auto *scene = importer.ReadFile((root / model).string(), 0);
    if(!scene || !scene->HasMeshes()) return {};
    std::vector<Part> parts;
    if(prefab.empty())
    {
        // The trainer uses an embedded atlas. Ignore unskinned helper objects.
        for(unsigned i = 0; i < scene->mNumMeshes; ++i)
            if(scene->mMeshes[i]->HasBones()) parts.push_back({scene->mMeshes[i], {}, false});
    }
    else
    {
        // Only draw the submeshes used by the prefab. The GLBs also contain
        // reference geometry and WebP images replaced by external PNGs in-game.
        simdjson::dom::parser parser;
        simdjson::dom::array entities;
        if(parser.load((root / prefab).string())["entities"].get(entities)) return {};
        for(auto entity: entities)
        {
            std::uint64_t index;
            std::string_view albedo, source;
            if(entity["mesh"]["source"].get(source) || source != model ||
               entity["mesh"]["index"].get(index) || entity["material"]["albedo"].get(albedo))
                continue;
            if(index >= scene->mNumMeshes) return {};
            std::string_view name;
            const bool eyes = !entity["name"].get(name) && (name == "Eye" || name == "Eyes");
            parts.push_back({scene->mMeshes[index], root / albedo, eyes});
        }
    }
    if(parts.empty()) return {};
    const auto shot = Camera(parts);
    Canvas canvas;
    for(const auto &part: parts)
    {
        SDL_Surface *image = nullptr;
        if(!part.albedo.empty())
            image = SDL_LoadPNG(part.albedo.string().c_str());
        else
        {
            aiString path;
            auto *material = scene->mMaterials[part.mesh->mMaterialIndex];
            if(material->GetTexture(aiTextureType_BASE_COLOR, 0, &path) != AI_SUCCESS) return {};
            const auto *atlas = scene->GetEmbeddedTexture(path.C_Str());
            if(!atlas || atlas->mHeight) return {};
            image = SDL_LoadPNG_IO(SDL_IOFromConstMem(atlas->pcData, atlas->mWidth), true);
        }
        if(!canvas.Draw(*part.mesh, image, shot)) return {};
    }
    if(std::ranges::none_of(canvas.depth, [](float z) { return std::isfinite(z); })) return {};
    return std::move(canvas.pixels);
}
