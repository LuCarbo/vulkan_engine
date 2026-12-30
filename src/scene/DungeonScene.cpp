#include "scene/DungeonScene.hpp"
#include "core/Context.hpp"
#include "core/DebugUtils.hpp"

#include <glm/gtc/matrix_transform.hpp>

#ifdef _MSC_VER
#pragma warning(push, 0)
#endif
#include <stb_image.h>
#ifdef _MSC_VER
#pragma warning(pop)
#endif

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <system_error>

namespace {

constexpr float kDungeonFbxScale = 0.15f; // 20 FBX modular units = 3.0 meters
constexpr float kTileSize = 3.0f;

[[nodiscard]] std::filesystem::path resolveDungeonAssetPath(const std::string& relPath) {
    const std::filesystem::path requested(relPath);
    const std::array<std::filesystem::path, 4> candidates = {
        requested,
        std::filesystem::path("..") / requested,
        std::filesystem::path("..") / ".." / requested,
        std::filesystem::path("..") / ".." / ".." / requested
    };
    std::error_code ec;
    for (const auto& candidate : candidates) {
        if (!candidate.empty() && std::filesystem::exists(candidate, ec) && !ec) {
            return candidate;
        }
        ec.clear();
    }
    return {};
}

void nearestUpscaleToRgba(
    const stbi_uc* src,
    int srcW,
    int srcH,
    stbi_uc* dst,
    uint32_t dstDim) noexcept {
    for (uint32_t y = 0; y < dstDim; ++y) {
        const uint32_t sy = (y * static_cast<uint32_t>(srcH)) / dstDim;
        for (uint32_t x = 0; x < dstDim; ++x) {
            const uint32_t sx = (x * static_cast<uint32_t>(srcW)) / dstDim;
            const size_t srcIdx = (static_cast<size_t>(sy) * static_cast<size_t>(srcW) + static_cast<size_t>(sx)) * 4u;
            const size_t dstIdx = (static_cast<size_t>(y) * static_cast<size_t>(dstDim) + static_cast<size_t>(x)) * 4u;
            dst[dstIdx + 0u] = src[srcIdx + 0u];
            dst[dstIdx + 1u] = src[srcIdx + 1u];
            dst[dstIdx + 2u] = src[srcIdx + 2u];
            dst[dstIdx + 3u] = src[srcIdx + 3u];
        }
    }
}

} // namespace

DungeonScene::DungeonScene(const Context& context)
    : m_device(context.getDevice()) {
    loadTextures(context);
    loadModels(context);
    m_flameMesh = Mesh::createCandleFlame(context);
    buildCryptRoom();

    std::cout << "[OK] PSX Dungeon Crypt Room caricata (" << m_instances.size()
              << " istanze modulari, " << m_flames.size()
              << " fiamme emissive, " << m_pointLights.size() << " luci puntiformi)." << std::endl;
}

DungeonScene::~DungeonScene() {
    cleanup();
}

void DungeonScene::cleanup() noexcept {
    m_instances.clear();
    m_flames.clear();
    m_flameMesh.cleanup();

    for (auto& model : m_models) {
        for (auto& part : model.parts) {
            part.mesh.cleanup();
        }
        model.parts.clear();
        model.size = glm::vec3(0.0f);
    }

    if (m_device != VK_NULL_HANDLE && m_sampler != VK_NULL_HANDLE) {
        vkDestroySampler(m_device, m_sampler, nullptr);
        m_sampler = VK_NULL_HANDLE;
    }

    m_textureArray.cleanup();
    m_device = VK_NULL_HANDLE;
}

DungeonScene::MaterialBinding DungeonScene::resolveMaterialBinding(const std::string& materialName) noexcept {
    if (materialName == "DoorsMap") {
        return { 4, 1 };
    }
    if (materialName == "CratesAndBarrels") {
        return { 4, 2 };
    }
    if (materialName == "Chain") {
        return { 5, 3 }; // Alpha-cutout chain links
    }
    if (materialName == "Material") {
        return { 4, 4 }; // Tiled stone wall texture used by Arch_Roof
    }
    // Default "N64" atlas (Dungeon_Map.png)
    return { 4, 0 };
}

void DungeonScene::loadTextures(const Context& context) {
    static constexpr std::array<const char*, 6> kDungeonTextures = {{
        "assets/PSX_Dungeon/Textures/Dungeon_Map.png",          // Layer 0: N64 main atlas (256x256)
        "assets/PSX_Dungeon/Textures/Doors_Map.png",            // Layer 1: DoorsMap atlas (128x128)
        "assets/PSX_Dungeon/Textures/CratesAndBarrels_Map.png", // Layer 2: CratesAndBarrels atlas (128x128)
        "assets/PSX_Dungeon/Textures/TEX_Chain_02.png",         // Layer 3: Chain alpha-cutout (64x64)
        "assets/PSX_Dungeon/Textures/TEX_Wall_03.png",          // Layer 4: Arch_Roof tiled stone (64x64)
        "assets/PSX_Dungeon/Textures/TEX_Water_01.png"          // Layer 5: Dungeon water (64x64)
    }};

    constexpr uint32_t texDim = 256u;
    constexpr size_t layerBytes = static_cast<size_t>(texDim) * static_cast<size_t>(texDim) * 4u;
    std::vector<stbi_uc> allPixels(kDungeonTextures.size() * layerBytes, 0u);

    for (size_t i = 0; i < kDungeonTextures.size(); ++i) {
        stbi_uc* dstLayer = allPixels.data() + i * layerBytes;
        const std::filesystem::path resolved = resolveDungeonAssetPath(kDungeonTextures[i]);
        bool loadedOk = false;

        if (!resolved.empty()) {
            int w = 0;
            int h = 0;
            int channels = 0;
            stbi_uc* decoded = stbi_load(resolved.string().c_str(), &w, &h, &channels, STBI_rgb_alpha);
            if (decoded != nullptr && w > 0 && h > 0) {
                if (w == static_cast<int>(texDim) && h == static_cast<int>(texDim)) {
                    std::memcpy(dstLayer, decoded, layerBytes);
                } else {
                    nearestUpscaleToRgba(decoded, w, h, dstLayer, texDim);
                }
                loadedOk = true;
                stbi_image_free(decoded);
            }
        } else {
            std::cerr << "[WARN] Dungeon texture not found ('" << kDungeonTextures[i]
                      << "'); using fallback stone layer." << std::endl;
        }

        if (!loadedOk) {
            for (size_t px = 0; px < static_cast<size_t>(texDim) * static_cast<size_t>(texDim); ++px) {
                dstLayer[px * 4u + 0u] = 96u;
                dstLayer[px * 4u + 1u] = 96u;
                dstLayer[px * 4u + 2u] = 90u;
                dstLayer[px * 4u + 3u] = 255u;
            }
        }
    }

    m_textureArray = Image::createTexture2DArray(
        context,
        { texDim, texDim },
        static_cast<uint32_t>(kDungeonTextures.size()),
        VK_FORMAT_R8G8B8A8_SRGB,
        allPixels.data(),
        static_cast<VkDeviceSize>(allPixels.size()),
        "PSX Dungeon Texture Array"
    );

    VkSamplerCreateInfo samplerInfo{};
    samplerInfo.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    samplerInfo.magFilter = VK_FILTER_NEAREST;
    samplerInfo.minFilter = VK_FILTER_NEAREST;
    samplerInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    samplerInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    samplerInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    samplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    samplerInfo.mipLodBias = 0.0f;
    samplerInfo.anisotropyEnable = VK_FALSE;
    samplerInfo.maxAnisotropy = 1.0f;
    samplerInfo.compareEnable = VK_FALSE;
    samplerInfo.compareOp = VK_COMPARE_OP_ALWAYS;
    samplerInfo.minLod = 0.0f;
    samplerInfo.maxLod = 0.0f;
    samplerInfo.borderColor = VK_BORDER_COLOR_INT_OPAQUE_BLACK;
    samplerInfo.unnormalizedCoordinates = VK_FALSE;

    if (vkCreateSampler(m_device, &samplerInfo, nullptr, &m_sampler) != VK_SUCCESS) {
        throw std::runtime_error("Impossibile creare il PSX Dungeon Repeat Nearest Sampler!");
    }

    DebugUtils::setObjectName(
        m_device,
        VK_OBJECT_TYPE_SAMPLER,
        m_sampler,
        "PSX Dungeon Repeat Nearest Sampler"
    );
}

void DungeonScene::loadModels(const Context& context) {
    struct ModelAssetEntry {
        ModelId id;
        const char* filename;
    };

    static constexpr std::array<ModelAssetEntry, static_cast<size_t>(ModelId::Count)> kCatalog = {{
        { ModelId::FloorTiles,        "Floor_Tiles.fbx" },
        { ModelId::Wall01,            "Wall_01.fbx" },
        { ModelId::Wall02,            "Wall_02.fbx" },
        { ModelId::SkullWall,         "Skull_Wall.fbx" },
        { ModelId::WindowedWall01,    "Windowed_Wall_01.fbx" },
        { ModelId::WindowedWall02,    "Windowed_Wall_02.fbx" },
        { ModelId::DoorFrame01,       "Door_Frame_01.fbx" },
        { ModelId::DoorFrame02,       "Door_Frame_02.fbx" },
        { ModelId::Door01,            "Door_01.fbx" },
        { ModelId::Door02,            "Door_02.fbx" },
        { ModelId::Door03,            "Door_03.fbx" },
        { ModelId::WallRuin,          "Wall_Ruin.fbx" },
        { ModelId::WallBorder01,      "Wall_Border_01.fbx" },
        { ModelId::WallDecor01,       "Wall_Decor_01.fbx" },
        { ModelId::WallTable,         "Wall_Table.fbx" },
        { ModelId::Block,             "Block.fbx" },
        { ModelId::BlockHalf,         "Block_Half.fbx" },
        { ModelId::Pillar,            "Pillar.fbx" },
        { ModelId::PillarCollapsed01, "Pillar_Collapsed_01.fbx" },
        { ModelId::PillarCollapsed02, "Pillar_Collapsed_02.fbx" },
        { ModelId::Arch,              "Arch.fbx" },
        { ModelId::ArchFence,         "Arch_Fence.fbx" },
        { ModelId::ArchRoof,          "Arch_Roof.fbx" },
        { ModelId::StairsWide,        "Stairs_Wide.fbx" },
        { ModelId::Chandelier,        "Chandelier.fbx" },
        { ModelId::Chain,             "Chain.fbx" },
        { ModelId::Chest,             "Chest.fbx" },
        { ModelId::Barrel,            "Barrel.fbx" },
        { ModelId::Box,               "Box.fbx" },
        { ModelId::Candle01,          "Candle_01.fbx" },
        { ModelId::Candle02,          "Candle_02.fbx" },
        { ModelId::Candle03,          "Candle_03.fbx" },
        { ModelId::Spikes,            "Spikes.fbx" },
        { ModelId::Debris,            "Debris.fbx" },
        { ModelId::Hexagon,           "Hexagon.fbx" }
    }};

    for (const auto& entry : kCatalog) {
        const std::string path = std::string("assets/PSX_Dungeon/Models/") + entry.filename;
        FbxModel loaded = Mesh::loadFbxModelCentered(context, path, kDungeonFbxScale, { 1.0f, 1.0f, 1.0f });

        PreparedModel& slot = m_models[static_cast<size_t>(entry.id)];
        slot.size = loaded.size;
        slot.parts.clear();
        slot.parts.reserve(loaded.parts.size());

        for (auto& part : loaded.parts) {
            const MaterialBinding binding = resolveMaterialBinding(part.materialName);
            slot.parts.push_back({
                std::move(part.mesh),
                binding.materialType,
                binding.textureLayer
            });
        }
    }
}

void DungeonScene::addInstance(
    ModelId id,
    const glm::vec3& position,
    float yawDegrees,
    const glm::vec3& scale,
    bool castsShadow) {
    glm::mat4 model(1.0f);
    model = glm::translate(model, position);
    if (std::abs(yawDegrees) > 1e-4f) {
        model = glm::rotate(model, glm::radians(yawDegrees), glm::vec3(0.0f, 1.0f, 0.0f));
    }
    if (scale.x != 1.0f || scale.y != 1.0f || scale.z != 1.0f) {
        model = glm::scale(model, scale);
    }
    m_instances.push_back({ model, id, castsShadow });
}

void DungeonScene::addCandleCluster(
    ModelId candleId,
    const glm::vec3& position,
    float yawDegrees,
    float phaseOffset) {
    addInstance(candleId, position, yawDegrees, { 1.0f, 1.0f, 1.0f }, false);

    const float rad = glm::radians(yawDegrees);
    const float cosY = std::cos(rad);
    const float sinY = std::sin(rad);
    auto toWorld = [&](float lx, float ly, float lz) -> glm::vec3 {
        return position + glm::vec3(
            lx * cosY + lz * sinY,
            ly,
            -lx * sinY + lz * cosY
        );
    };

    if (candleId == ModelId::Candle01) {
        m_flames.push_back({ toWorld(0.0f, 0.455f, 0.0f), 1.0f, phaseOffset });
    } else if (candleId == ModelId::Candle02) {
        // Exact wick centroids measured from Candle_02.fbx (scaled 0.15)
        m_flames.push_back({ toWorld( 0.150f, 0.545f, -0.112f), 1.05f, phaseOffset });
        m_flames.push_back({ toWorld( 0.000f, 0.455f,  0.039f), 0.92f, phaseOffset + 1.9f });
        m_flames.push_back({ toWorld(-0.150f, 0.275f, -0.111f), 0.82f, phaseOffset + 3.7f });
    } else {
        m_flames.push_back({ toWorld(0.0f, 0.318f, 0.0f), 0.88f, phaseOffset });
    }
}

void DungeonScene::buildCryptRoom() {
    m_instances.clear();
    m_flames.clear();
    m_instances.reserve(240);

    // =========================================================================
    // 1. FLOOR GRID: 5 cols (X = -6..+6, span 15m) x 6 rows (Z = -7.5..+7.5, span 18m)
    // =========================================================================
    for (int col = -2; col <= 2; ++col) {
        for (int row = 0; row < 6; ++row) {
            const float x = static_cast<float>(col) * kTileSize;
            const float z = -7.5f + static_cast<float>(row) * kTileSize;
            addInstance(ModelId::FloorTiles, { x, 0.0f, z }, 0.0f, { 1.0f, 1.0f, 1.0f }, false);
        }
    }

    // =========================================================================
    // 2. RAISED NORTH ALTAR DAIS (Y = 1.5m) + WIDE STONE STAIRS
    // =========================================================================
    for (int col = -1; col <= 1; ++col) {
        addInstance(ModelId::BlockHalf, { static_cast<float>(col) * kTileSize, 0.0f, -7.5f }, 0.0f);
    }
    // Stairs_Wide climbs toward +X locally; rotY = +90 deg climbs from Z = -3.0 (Y=0) up to Z = -6.0 (Y=1.5)
    addInstance(ModelId::StairsWide, { 0.0f, 0.0f, -4.5f }, 90.0f);

    // Decorative low stone curbs framing the dais edges outside the stairs
    addInstance(ModelId::WallBorder01, { -3.75f, 0.0f, -5.85f }, 0.0f, { 0.50f, 0.55f, 0.55f });
    addInstance(ModelId::WallBorder01, {  3.75f, 0.0f, -5.85f }, 0.0f, { 0.50f, 0.55f, 0.55f });

    // =========================================================================
    // 3. TWO-STORY PERIMETER WALLS (6.0m HIGH, SEALED CORNERS)
    // =========================================================================
    constexpr float kNorthZ = -9.375f;
    constexpr float kSouthZ =  9.375f;
    constexpr float kWestX  = -7.875f;
    constexpr float kEastX  =  7.875f;

    // Corner stone buttress piers (sealing all 4 corners from Y = 0..6.0m)
    const std::array<glm::vec2, 4> corners = {{
        { kWestX, kNorthZ },
        { kEastX, kNorthZ },
        { kWestX, kSouthZ },
        { kEastX, kSouthZ }
    }};
    for (const auto& c : corners) {
        addInstance(ModelId::Block, { c.x, 0.0f, c.y }, 0.0f, { 0.48f, 2.02f, 0.48f });
    }

    // North Wall (Z = -9.375m): Skull Altar Wall + Upper Gothic Windows
    for (int col = -2; col <= 2; ++col) {
        const float x = static_cast<float>(col) * kTileSize;
        const ModelId groundWall = (col >= -1 && col <= 1) ? ModelId::SkullWall : ModelId::Wall02;
        const ModelId upperWall  = (col >= -1 && col <= 1) ? ModelId::WindowedWall02 : ModelId::Wall01;
        addInstance(groundWall, { x, 0.0f, kNorthZ }, 0.0f);
        addInstance(upperWall,  { x, 3.0f, kNorthZ }, 0.0f);
    }

    // South Wall (Z = +9.375m): Grand Arched Entrance Gate
    for (int col = -2; col <= 2; ++col) {
        const float x = static_cast<float>(col) * kTileSize;
        if (col == 0) {
            addInstance(ModelId::DoorFrame02, { x, 0.0f, kSouthZ }, 180.0f);
            addInstance(ModelId::Door01,      { x, 0.0f, kSouthZ }, 180.0f);
            addInstance(ModelId::WindowedWall02, { x, 3.0f, kSouthZ }, 180.0f);
        } else {
            const ModelId groundWall = (col == -1 || col == 1) ? ModelId::Wall02 : ModelId::Wall01;
            addInstance(groundWall,      { x, 0.0f, kSouthZ }, 180.0f);
            addInstance(ModelId::Wall01, { x, 3.0f, kSouthZ }, 180.0f);
        }
    }

    // West Wall (X = -7.875m): Stone Bays + Wooden Cell Door
    for (int row = 0; row < 6; ++row) {
        const float z = -7.5f + static_cast<float>(row) * kTileSize;
        if (row == 2) {
            addInstance(ModelId::DoorFrame01, { kWestX, 0.0f, z }, 90.0f);
            addInstance(ModelId::Door02,      { kWestX, 0.0f, z }, 90.0f);
        } else {
            const ModelId groundWall = (row == 1 || row == 3) ? ModelId::Wall02 : ModelId::Wall01;
            addInstance(groundWall, { kWestX, 0.0f, z }, 90.0f);
        }
        const ModelId upperWall = (row == 1 || row == 2 || row == 4) ? ModelId::WindowedWall02 : ModelId::Wall01;
        addInstance(upperWall, { kWestX, 3.0f, z }, 90.0f);
    }

    // East Wall (X = +7.875m): Windowed Bays + Iron Portcullis Alcove
    for (int row = 0; row < 6; ++row) {
        const float z = -7.5f + static_cast<float>(row) * kTileSize;
        if (row == 3) {
            addInstance(ModelId::DoorFrame01, { kEastX, 0.0f, z }, -90.0f);
            addInstance(ModelId::Door03,      { kEastX, 0.0f, z }, -90.0f);
        } else if (row == 1 || row == 2) {
            addInstance(ModelId::WindowedWall01, { kEastX, 0.0f, z }, -90.0f);
        } else {
            const ModelId groundWall = (row == 4) ? ModelId::Wall02 : ModelId::Wall01;
            addInstance(groundWall, { kEastX, 0.0f, z }, -90.0f);
        }

        if (row == 1 || row == 2 || row == 3) {
            addInstance(ModelId::WindowedWall02, { kEastX, 3.0f, z }, -90.0f);
        } else if (row == 4) {
            addInstance(ModelId::WallRuin, { kEastX, 3.0f, z }, -90.0f);
        } else {
            addInstance(ModelId::Wall01, { kEastX, 3.0f, z }, -90.0f);
        }
    }

    // =========================================================================
    // 4. INTERIOR GOTHIC COLONNADE, COLLAPSED PILLAR, ARCHES & VAULTED CEILING
    // =========================================================================
    const std::array<float, 5> pillarZs = { -6.0f, -3.0f, 0.0f, 3.0f, 6.0f };
    for (float pz : pillarZs) {
        // East colonnade (all intact)
        addInstance(ModelId::Pillar, { 4.5f, 0.0f, pz }, 0.0f);

        // West colonnade: pillar at (-4.5, +3.0) has collapsed into rubble!
        if (std::abs(pz - 3.0f) < 0.1f) {
            addInstance(ModelId::PillarCollapsed01, { -4.50f, 0.0f, 3.00f }, 15.0f);
            addInstance(ModelId::PillarCollapsed02, { -3.25f, 0.0f, 2.35f }, 34.0f);
            addInstance(ModelId::Debris,            { -3.95f, 0.0f, 2.75f }, 22.0f, { 1.15f, 1.0f, 1.15f });
            addInstance(ModelId::Debris,            { -5.15f, 0.0f, 3.55f }, 118.0f, { 0.85f, 0.9f, 0.85f });
        } else {
            addInstance(ModelId::Pillar, { -4.5f, 0.0f, pz }, 0.0f);
        }
    }

    // Longitudinal arches along colonnades (Y = 4.32m sits flush atop 4.53m pillar capitals)
    constexpr float kArchY = 4.32f;
    for (int row = 0; row < 6; ++row) {
        const float z = -7.5f + static_cast<float>(row) * kTileSize;
        // East colonnade arches
        addInstance(ModelId::Arch, { 4.5f, kArchY, z }, 90.0f);
        if (row == 0 || row == 5) {
            addInstance(ModelId::ArchFence, { 4.5f, kArchY + 0.05f, z }, 90.0f);
        }

        // West colonnade arches (skip the two spans adjacent to the collapsed pillar at Z=+3.0)
        if (row != 3 && row != 4) {
            addInstance(ModelId::Arch, { -4.5f, kArchY, z }, 90.0f);
            if (row == 0 || row == 5) {
                addInstance(ModelId::ArchFence, { -4.5f, kArchY + 0.05f, z }, 90.0f);
            }
        }
    }

    // Transverse arches bridging colonnades to outer walls
    for (float pz : pillarZs) {
        addInstance(ModelId::Arch, {  6.0f, kArchY, pz }, 0.0f);
        if (std::abs(pz - 3.0f) > 0.1f) {
            addInstance(ModelId::Arch, { -6.0f, kArchY, pz }, 0.0f);
        }
    }

    // Vaulted Stone Roof (Arch_Roof at Y = 4.43m..6.00m) leaving a central skylight shaft at col=0, rows 2..3
    constexpr float kRoofY = 4.43f;
    for (int col = -2; col <= 2; ++col) {
        for (int row = 0; row < 6; ++row) {
            const bool isSkylightBay = (col == 0 && (row == 2 || row == 3));
            if (isSkylightBay) {
                continue;
            }
            const float x = static_cast<float>(col) * kTileSize;
            const float z = -7.5f + static_cast<float>(row) * kTileSize;
            addInstance(ModelId::ArchRoof, { x, kRoofY, z }, 0.0f);
        }
    }

    // Frame the open central skylight shaft with overhead Gothic arches & iron grating bars
    // so directional moonlight casts sharp dungeon grille shadows onto the floor!
    addInstance(ModelId::Arch,      {  0.0f, kArchY + 0.15f, -3.0f }, 0.0f);
    addInstance(ModelId::Arch,      {  0.0f, kArchY + 0.15f,  3.0f }, 0.0f);
    addInstance(ModelId::ArchFence, {  0.0f, kArchY + 0.25f, -3.0f }, 0.0f);
    addInstance(ModelId::ArchFence, {  0.0f, kArchY + 0.25f,  3.0f }, 0.0f);
    addInstance(ModelId::Arch,      { -1.5f, kArchY + 0.15f, -1.5f }, 90.0f);
    addInstance(ModelId::Arch,      { -1.5f, kArchY + 0.15f,  1.5f }, 90.0f);
    addInstance(ModelId::Arch,      {  1.5f, kArchY + 0.15f, -1.5f }, 90.0f);
    addInstance(ModelId::Arch,      {  1.5f, kArchY + 0.15f,  1.5f }, 90.0f);

    // =========================================================================
    // 5. HANGING CHANDELIER & IRON CHAINS
    // =========================================================================
    const glm::vec3 chandelierPos(0.0f, 3.55f, -0.35f);
    addInstance(ModelId::Chandelier, chandelierPos, 15.0f);
    // Overhead iron chain rising from top of chandelier into the upper vault
    addInstance(ModelId::Chain, { chandelierPos.x, 5.45f, chandelierPos.z }, 0.0f, { 1.15f, 1.45f, 1.15f });
    // Glowing candle flames placed on the exact 6 candle wicks of Chandelier.fbx (scaled 0.15, rotated +15 deg Y)
    constexpr float kChandelierYawRad = glm::radians(15.0f);
    const float chanCos = std::cos(kChandelierYawRad);
    const float chanSin = std::sin(kChandelierYawRad);
    static constexpr std::array<glm::vec3, 6> kChandelierWicks = {{
        {  1.138f, 0.848f,  0.645f },
        { -0.002f, 0.788f,  1.320f },
        { -1.142f, 0.833f,  0.645f },
        { -1.142f, 0.878f, -0.660f },
        { -0.002f, 0.923f, -1.320f },
        {  1.138f, 0.803f, -0.660f }
    }};
    for (size_t k = 0; k < kChandelierWicks.size(); ++k) {
        const glm::vec3& local = kChandelierWicks[k];
        const glm::vec3 worldWick = chandelierPos + glm::vec3(
            local.x * chanCos + local.z * chanSin,
            local.y,
            -local.x * chanSin + local.z * chanCos
        );
        m_flames.push_back({ worldWick, 1.08f, static_cast<float>(k) * 1.15f });
    }

    // Atmospheric dangling dungeon chains in the side aisles
    addInstance(ModelId::Chain, { -6.10f, 3.15f, -4.50f }, 25.0f,  { 1.0f, 1.65f, 1.0f });
    addInstance(ModelId::Chain, {  6.15f, 3.30f,  4.40f }, -20.0f, { 1.0f, 1.55f, 1.0f });
    addInstance(ModelId::Chain, { -5.75f, 3.60f,  5.60f }, 55.0f,  { 1.0f, 1.35f, 1.0f });

    // =========================================================================
    // 6. ALTAR SHRINE TREASURE CHEST, CENTRAL MEDALLION & STORYTELLING PROPS
    // =========================================================================
    // Main Altar Treasure Chest (facing +Z toward entrance)
    addInstance(ModelId::Chest, { 0.0f, 1.50f, -7.75f }, 0.0f);

    // Altar flanking candles
    addCandleCluster(ModelId::Candle02, { -1.65f, 1.50f, -7.15f },  18.0f, 0.3f);
    addCandleCluster(ModelId::Candle01, { -2.10f, 1.50f, -7.65f }, -10.0f, 1.4f);
    addCandleCluster(ModelId::Candle02, {  1.65f, 1.50f, -7.15f }, -24.0f, 2.7f);
    addCandleCluster(ModelId::Candle01, {  2.10f, 1.50f, -7.65f },  32.0f, 4.1f);

    // Staircase base flanking candles
    addCandleCluster(ModelId::Candle02, { -3.55f, 0.0f, -3.55f },  40.0f, 0.8f);
    addCandleCluster(ModelId::Candle02, {  3.55f, 0.0f, -3.55f }, -35.0f, 3.2f);

    // Central Nave Ritual Hexagon Stone Slab (height 0.288m at scaleY=0.24) + Candles
    addInstance(ModelId::Hexagon, { 0.0f, 0.0f, 1.55f }, 30.0f, { 0.56f, 0.24f, 0.56f });
    addCandleCluster(ModelId::Candle02, { -0.95f, 0.288f, 1.05f },  12.0f, 1.9f);
    addCandleCluster(ModelId::Candle01, {  0.98f, 0.288f, 1.10f }, -45.0f, 4.6f);
    addCandleCluster(ModelId::Candle03, {  0.05f, 0.288f, 2.45f },  72.0f, 5.4f);

    // West Aisle: Hanging Wall Table (top bench surface at Y = 0.72 + 0.30 = 1.02m) + Candles
    addInstance(ModelId::WallTable, { -6.72f, 0.72f, 4.50f }, 90.0f);
    addCandleCluster(ModelId::Candle03, { -6.55f, 1.02f, 4.05f },  20.0f, 2.2f);
    addCandleCluster(ModelId::Candle01, { -6.52f, 1.02f, 4.88f }, -15.0f, 5.0f);

    // West Aisle: Storage Barrels & Stacked Crates
    addInstance(ModelId::Barrel, { -6.25f, 0.0f,  7.55f },  14.0f, { 0.96f, 1.02f, 0.96f });
    addInstance(ModelId::Barrel, { -5.12f, 0.0f,  7.85f }, -32.0f, { 0.92f, 0.94f, 0.92f });
    addInstance(ModelId::Barrel, { -6.40f, 0.0f,  6.38f },  58.0f, { 0.95f, 0.98f, 0.95f });

    addInstance(ModelId::Box,    { -6.35f, 0.0f,  0.40f },   6.0f);
    addInstance(ModelId::Box,    { -6.28f, 0.0f,  1.68f },  -8.0f);
    addInstance(ModelId::Box,    { -6.30f, 1.20f, 1.02f },  21.0f, { 0.90f, 0.90f, 0.90f });

    // NW Corner: Barrels & Crate
    addInstance(ModelId::Barrel, { -6.25f, 0.0f, -7.55f },  22.0f);
    addInstance(ModelId::Barrel, { -5.18f, 0.0f, -7.35f }, -40.0f, { 0.90f, 0.92f, 0.90f });
    addInstance(ModelId::Box,    { -6.30f, 0.0f, -6.15f },  12.0f);

    // East Aisle: Floor Spike Trap bordered by low stone curbs + Warning Candles
    addInstance(ModelId::Spikes,       { 6.00f, 0.0f, -1.50f }, 0.0f, { 0.92f, 0.78f, 0.92f });
    addInstance(ModelId::WallBorder01, { 6.00f, 0.0f, -3.05f }, 0.0f, { 0.85f, 0.40f, 0.45f });
    addInstance(ModelId::WallBorder01, { 6.00f, 0.0f,  0.05f }, 0.0f, { 0.85f, 0.40f, 0.45f });
    addCandleCluster(ModelId::Candle01, { 4.92f, 0.0f, -2.55f }, -20.0f, 3.6f);
    addCandleCluster(ModelId::Candle03, { 4.95f, 0.0f, -0.45f },  35.0f, 0.9f);

    // NE Alcove: Side Treasure Chest + Crate
    addInstance(ModelId::Chest, { 6.05f, 0.0f, -7.35f }, -38.0f, { 0.88f, 0.88f, 0.88f });
    addCandleCluster(ModelId::Candle01, { 5.25f, 0.0f, -7.85f }, 15.0f, 4.8f);

    // SE Storage Corner: Crates & Barrels
    addInstance(ModelId::Box,    { 6.25f, 0.0f,  7.55f }, -10.0f);
    addInstance(ModelId::Box,    { 5.02f, 0.0f,  7.75f },  14.0f, { 0.92f, 0.92f, 0.92f });
    addInstance(ModelId::Box,    { 6.12f, 1.20f, 7.55f },  26.0f, { 0.86f, 0.86f, 0.86f });
    addInstance(ModelId::Barrel, { 6.32f, 0.0f,  6.10f }, -28.0f);

    // South Entrance Flanking Candles
    addCandleCluster(ModelId::Candle02, { -1.85f, 0.0f, 8.10f },  25.0f, 1.2f);
    addCandleCluster(ModelId::Candle02, {  1.85f, 0.0f, 8.10f }, -25.0f, 3.9f);

    // Iron Wall Ring Accents (Wall_Decor_01) along West & East stone piers
    addInstance(ModelId::WallDecor01, { -7.38f, 1.65f, -4.50f },  90.0f);
    addInstance(ModelId::WallDecor01, { -7.38f, 1.65f,  1.50f },  90.0f);
    addInstance(ModelId::WallDecor01, {  7.38f, 1.65f, -4.50f }, -90.0f);
    addInstance(ModelId::WallDecor01, {  7.38f, 1.65f,  4.50f }, -90.0f);

    // Subtle scattered stone debris along outer edges
    addInstance(ModelId::Debris, {  5.55f, 0.0f,  2.85f },  64.0f, { 0.90f, 0.85f, 0.90f });
    addInstance(ModelId::Debris, { -2.45f, 0.0f, -6.25f }, 145.0f, { 0.75f, 0.80f, 0.75f });

    // =========================================================================
    // 7. EIGHT ANIMATED FLICKERING POINT LIGHTS (WARM TORCH / CANDLE GLOW)
    // =========================================================================
    m_pointLights = {{
        // 0: Central Hanging Chandelier (centered on the chandelier candle ring)
        { {  0.00f, 4.42f, -0.35f }, 15.5f, { 1.00f, 0.72f, 0.38f }, 1.85f, 0.0f, 5.2f, 0.08f },
        // 1: Altar Left Candle Cluster
        { { -1.70f, 2.18f, -7.20f },  9.0f, { 1.00f, 0.64f, 0.28f }, 1.35f, 1.3f, 6.8f, 0.12f },
        // 2: Altar Right Candle Cluster
        { {  1.70f, 2.18f, -7.20f },  9.0f, { 1.00f, 0.66f, 0.30f }, 1.35f, 2.9f, 6.3f, 0.12f },
        // 3: Central Ritual Hexagon Slab Candles
        { {  0.00f, 0.96f,  1.55f },  8.5f, { 1.00f, 0.68f, 0.32f }, 1.05f, 4.1f, 7.1f, 0.10f },
        // 4: West Wall Table Candles
        { { -6.42f, 1.56f,  4.45f },  7.8f, { 1.00f, 0.62f, 0.26f }, 1.15f, 0.7f, 6.5f, 0.12f },
        // 5: East Spike Trap Alcove Candles
        { {  5.02f, 0.85f, -1.50f },  7.5f, { 1.00f, 0.60f, 0.24f }, 1.10f, 3.5f, 7.4f, 0.12f },
        // 6: South Entrance Left Candles
        { { -1.85f, 0.82f,  8.05f },  8.5f, { 1.00f, 0.64f, 0.28f }, 1.05f, 2.1f, 6.0f, 0.11f },
        // 7: South Entrance Right Candles
        { {  1.85f, 0.82f,  8.05f },  8.5f, { 1.00f, 0.64f, 0.28f }, 1.05f, 5.2f, 6.6f, 0.11f }
    }};
}

void DungeonScene::fillPointLights(FrameUBO& ubo, float elapsedTime, float intensityScale) const noexcept {
    const float clampedScale = std::max(intensityScale, 0.0f);
    for (size_t i = 0; i < MAX_POINT_LIGHTS; ++i) {
        const auto& light = m_pointLights[i];
        const float waveA = std::sin(elapsedTime * light.flickerSpeed + light.flickerPhase);
        const float waveB = std::sin(elapsedTime * (light.flickerSpeed * 1.73f) + light.flickerPhase * 2.1f);
        const float flicker = 1.0f + (waveA * 0.65f + waveB * 0.35f) * light.flickerAmount;

        ubo.pointLightPosRadius[i] = glm::vec4(light.position, light.radius);
        ubo.pointLightColorIntensity[i] = glm::vec4(light.color, light.baseIntensity * flicker * clampedScale);
    }
}

void DungeonScene::drawShadowPass(
    VkCommandBuffer cmd,
    VkPipelineLayout layout,
    int32_t debugView,
    uint32_t& outDrawCalls,
    uint32_t& outTriangles) const noexcept {
    PushConstants pc{};
    pc.debugView = debugView;

    for (const auto& inst : m_instances) {
        if (!inst.castsShadow) {
            continue;
        }
        const PreparedModel& model = m_models[static_cast<size_t>(inst.modelId)];
        pc.model = inst.model;
        for (const auto& part : model.parts) {
            pc.materialType = part.materialType;
            pc.textureIndex = part.textureLayer;
            vkCmdPushConstants(
                cmd,
                layout,
                VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                0,
                sizeof(PushConstants),
                &pc
            );
            part.mesh.bindAndDraw(cmd);
            ++outDrawCalls;
            outTriangles += part.mesh.getTriangleCount();
        }
    }
}

void DungeonScene::drawMainPass(
    VkCommandBuffer cmd,
    VkPipelineLayout layout,
    int32_t debugView,
    float elapsedTime,
    uint32_t& outDrawCalls,
    uint32_t& outTriangles) const noexcept {
    PushConstants pc{};
    pc.debugView = debugView;

    for (const auto& inst : m_instances) {
        const PreparedModel& model = m_models[static_cast<size_t>(inst.modelId)];
        pc.model = inst.model;
        for (const auto& part : model.parts) {
            pc.materialType = part.materialType;
            pc.textureIndex = part.textureLayer;
            vkCmdPushConstants(
                cmd,
                layout,
                VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                0,
                sizeof(PushConstants),
                &pc
            );
            part.mesh.bindAndDraw(cmd);
            ++outDrawCalls;
            outTriangles += part.mesh.getTriangleCount();
        }
    }

    // Emissive animated candle flames
    pc.materialType = 6;
    pc.textureIndex = 0;
    for (const auto& flame : m_flames) {
        const float wobble = std::sin(elapsedTime * 9.5f + flame.phase);
        const float swayX = std::sin(elapsedTime * 6.2f + flame.phase * 1.3f) * 0.008f;
        const float swayZ = std::cos(elapsedTime * 5.7f + flame.phase * 0.9f) * 0.008f;
        const float scaleXZ = flame.scale * (0.92f + 0.10f * wobble);
        const float scaleY  = flame.scale * (0.95f + 0.18f * wobble);

        glm::mat4 model(1.0f);
        model = glm::translate(model, flame.basePos + glm::vec3(swayX, 0.0f, swayZ));
        model = glm::rotate(model, elapsedTime * 1.2f + flame.phase, glm::vec3(0.0f, 1.0f, 0.0f));
        model = glm::scale(model, glm::vec3(scaleXZ, scaleY, scaleXZ));

        pc.model = model;
        vkCmdPushConstants(
            cmd,
            layout,
            VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
            0,
            sizeof(PushConstants),
            &pc
        );
        m_flameMesh.bindAndDraw(cmd);
        ++outDrawCalls;
        outTriangles += m_flameMesh.getTriangleCount();
    }
}
