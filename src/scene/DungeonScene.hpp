#pragma once

#include "core/Image.hpp"
#include "core/Pipeline.hpp"
#include "scene/Mesh.hpp"

#include <vulkan/vulkan.h>
#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <vector>

class Context;

/**
 * @brief Animated dungeon torch/candle point light definition.
 */
struct DungeonPointLight {
    glm::vec3 position{0.0f};
    float radius{8.0f};
    glm::vec3 color{1.0f, 0.65f, 0.28f};
    float baseIntensity{1.5f};
    float flickerPhase{0.0f};
    float flickerSpeed{6.0f};
    float flickerAmount{0.15f};
};

/**
 * @brief Modular PSX Gothic Dungeon Crypt Room owning its FBX models, texture array,
 *        draw instances, emissive candle flames, and flickering point lights.
 */
class DungeonScene {
public:
    explicit DungeonScene(const Context& context);
    ~DungeonScene();

    DungeonScene(const DungeonScene&) = delete;
    DungeonScene& operator=(const DungeonScene&) = delete;

    DungeonScene(DungeonScene&&) = delete;
    DungeonScene& operator=(DungeonScene&&) = delete;

    void cleanup() noexcept;

    /**
     * @brief Populates the FrameUBO point light array with animated flickering candle/chandelier lights.
     */
    void fillPointLights(FrameUBO& ubo, float elapsedTime, float intensityScale) const noexcept;

    /**
     * @brief Records all shadow-casting dungeon geometry into the directional shadow depth pass.
     */
    void drawShadowPass(
        VkCommandBuffer cmd,
        VkPipelineLayout layout,
        int32_t debugView,
        uint32_t& outDrawCalls,
        uint32_t& outTriangles) const noexcept;

    /**
     * @brief Records all dungeon architecture, props, and flickering candle flames into the main pass.
     */
    void drawMainPass(
        VkCommandBuffer cmd,
        VkPipelineLayout layout,
        int32_t debugView,
        float elapsedTime,
        uint32_t& outDrawCalls,
        uint32_t& outTriangles) const noexcept;

    [[nodiscard]] VkImageView getTextureView() const noexcept { return m_textureArray.getView(); }
    [[nodiscard]] VkSampler getSampler() const noexcept { return m_sampler; }

private:
    enum class ModelId : size_t {
        FloorTiles = 0,
        Wall01,
        Wall02,
        SkullWall,
        WindowedWall01,
        WindowedWall02,
        DoorFrame01,
        DoorFrame02,
        Door01,
        Door02,
        Door03,
        WallRuin,
        WallBorder01,
        WallDecor01,
        WallTable,
        Block,
        BlockHalf,
        Pillar,
        PillarCollapsed01,
        PillarCollapsed02,
        Arch,
        ArchFence,
        ArchRoof,
        StairsWide,
        Chandelier,
        Chain,
        Chest,
        Barrel,
        Box,
        Candle01,
        Candle02,
        Candle03,
        Spikes,
        Debris,
        Hexagon,
        Count
    };

    struct MaterialBinding {
        int32_t materialType{4}; // 4 = TexturedOpaque, 5 = TexturedCutout
        int32_t textureLayer{0};
    };

    struct PreparedSubMesh {
        Mesh mesh;
        int32_t materialType{4};
        int32_t textureLayer{0};
    };

    struct PreparedModel {
        std::vector<PreparedSubMesh> parts;
        glm::vec3 size{0.0f};
    };

    struct DungeonInstance {
        glm::mat4 model{1.0f};
        ModelId modelId{ModelId::FloorTiles};
        bool castsShadow{true};
    };

    struct FlameInstance {
        glm::vec3 basePos{0.0f};
        float scale{1.0f};
        float phase{0.0f};
    };

    VkDevice m_device{VK_NULL_HANDLE};
    Image m_textureArray;
    VkSampler m_sampler{VK_NULL_HANDLE};

    std::array<PreparedModel, static_cast<size_t>(ModelId::Count)> m_models{};
    Mesh m_flameMesh;
    std::vector<DungeonInstance> m_instances;
    std::vector<FlameInstance> m_flames;
    std::array<DungeonPointLight, MAX_POINT_LIGHTS> m_pointLights{};

    void loadTextures(const Context& context);
    void loadModels(const Context& context);
    void buildCryptRoom();

    void addInstance(
        ModelId id,
        const glm::vec3& position,
        float yawDegrees = 0.0f,
        const glm::vec3& scale = {1.0f, 1.0f, 1.0f},
        bool castsShadow = true);

    void addCandleCluster(ModelId candleId, const glm::vec3& position, float yawDegrees, float phaseOffset);

    [[nodiscard]] static MaterialBinding resolveMaterialBinding(const std::string& materialName) noexcept;
};
