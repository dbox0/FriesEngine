#pragma once
#include <cstdint>
#include <filesystem>
#include <vector>

#include <glm/vec4.hpp>

#include "PipelineRegistry.h"
#include "assets/HdrImage.h"
#include "gfx/Resources.h"
#include "gfx/Vk.h"

class ResourceStore;

namespace gfx
{
class Context;
class GpuProfiler;
class StagingUploader;
}

namespace render
{

class Environment
{
public:
    static constexpr uint32_t CubeSize   = 512;
    static constexpr VkFormat CubeFormat = VK_FORMAT_R16G16B16A16_SFLOAT;

    Environment(gfx::Context &ctx, gfx::StagingUploader &uploader, ResourceStore &resources, PipelineRegistry &pipelines)
        : m_ctx(ctx), m_uploader(uploader), m_resources(resources), m_pipelines(pipelines) {}
    Environment(const Environment &) = delete;
    Environment &operator=(const Environment &) = delete;

    void init(const std::filesystem::path &shaderDir, VkPipelineLayout layout);
    void shutdown();

    void setSource(const assets::HdrImage &image);
    void clearSource();

    // Records the bake if anything changed. The global set must already be bound for compute.
    void recordBake(VkCommandBuffer cmd, gfx::GpuProfiler &profiler);

    uint32_t cubeSlot() const    { return m_cube.sampledSlot; }
    uint32_t samplerSlot() const { return m_samplerSlot; }

private:
    struct Cube
    {
        gfx::Image               image;
        uint32_t                 sampledSlot = 0;
        std::vector<VkImageView> mipViews;       // one 2D-array view per mip, for storage writes
        std::vector<uint32_t>    storageSlots;
    };

    Cube createCube(uint32_t size, uint32_t mips, VkImageUsageFlags extraUsage, const char *name);
    void retireCube(Cube &cube);
    void retireSource();
    uint32_t pipelineVersions() const;

    void recordFill(VkCommandBuffer cmd, glm::vec4 color);
    void recordFromEquirect(VkCommandBuffer cmd);
    void recordMipChain(VkCommandBuffer cmd);

    gfx::Context         &m_ctx;
    gfx::StagingUploader &m_uploader;
    ResourceStore        &m_resources;
    PipelineRegistry &m_pipelines;

    VkPipelineLayout m_layout = VK_NULL_HANDLE;
    PipelineId       m_fillPipeline;
    PipelineId       m_equirectPipeline;
    uint32_t         m_samplerSlot = 0;
    uint32_t         m_equirectSamplerSlot = 0;

    gfx::Image m_source;
    uint32_t   m_sourceSlot = 0;

    Cube     m_cube;
    bool     m_dirty = true;
    uint32_t m_bakedVersions = 0;
};

}
