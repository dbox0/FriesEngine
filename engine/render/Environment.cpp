#include "Environment.h"

#include <format>

#include "ResourceStore.h"
#include "gfx/Barriers.h"
#include "gfx/Context.h"
#include "gfx/GpuProfiler.h"
#include "shared/GpuTypes.h"

namespace render
{

namespace
{

uint32_t groupsFor(uint32_t size)
{
    return (size + 7) / 8;
}

}

void Environment::init(const std::filesystem::path &shaderDir, VkPipelineLayout layout)
{
    m_layout = layout;
    m_fillPipeline = m_pipelines.addCompute("fill_cube", shaderDir / "fill_cube.comp", layout);

    const VkSamplerCreateInfo samplerInfo
    {
        .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = VK_FILTER_LINEAR,
        .minFilter = VK_FILTER_LINEAR,
        .mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .maxLod = VK_LOD_CLAMP_NONE
    };
    m_samplerSlot = m_resources.samplerSlot(m_resources.addSampler(samplerInfo));

    m_cube = createCube(CubeSize, gfx::fullMipCount(CubeSize), 0, "environment cube");
}

void Environment::shutdown()
{
    retireCube(m_cube);
}

Environment::Cube Environment::createCube(uint32_t size, uint32_t mips, VkImageUsageFlags extraUsage, const char *name)
{
    Cube cube;
    cube.image = m_ctx.createImage(gfx::ImageDesc
    {
        .extent = { size, size },
        .format = CubeFormat,
        .usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | extraUsage,
        .mipLevels = mips,
        .cube = true
    }, name);
    cube.sampledSlot = m_resources.registerSampledView(cube.image.view);
    for (uint32_t mip = 0; mip < mips; ++mip) {
        const std::string viewName = std::format("{} mip {}", name, mip);
        const VkImageView view = m_ctx.createView(cube.image, VK_IMAGE_VIEW_TYPE_2D_ARRAY, mip, 1, viewName.c_str());
        cube.mipViews.push_back(view);
        cube.storageSlots.push_back(m_resources.registerStorageView(view));
    }
    return cube;
}

void Environment::retireCube(Cube &cube)
{
    if (!cube.image.image) {
        return;
    }
    m_resources.releaseSampledView(cube.sampledSlot);
    for (const uint32_t slot : cube.storageSlots) {
        m_resources.releaseStorageView(slot);
    }
    m_ctx.retire([device = m_ctx.device(), views = cube.mipViews] {
        for (const VkImageView view : views) {
            vkDestroyImageView(device, view, nullptr);
        }
    });
    m_ctx.retire(cube.image);
    cube = Cube{};
}

uint32_t Environment::pipelineVersions() const
{
    return m_pipelines.version(m_fillPipeline);
}

void Environment::recordBake(VkCommandBuffer cmd, gfx::GpuProfiler &profiler)
{
    if (!m_dirty && m_bakedVersions == pipelineVersions()) {
        return;
    }
    const gfx::GpuProfiler::Scope scope(profiler, cmd, "Environment bake");

    gfx::transition(cmd, {
        .image = m_cube.image.image,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout = VK_IMAGE_LAYOUT_GENERAL,
        .srcStage = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
        .dstStage = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
        .dstAccess = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT
    });

    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_pipelines.get(m_fillPipeline));
    for (uint32_t mip = 0; mip < m_cube.image.mipLevels; ++mip) {
        const uint32_t size = std::max(1u, CubeSize >> mip);
        const CubeFillConstants constants{ .targetSlot = m_cube.storageSlots[mip], .size = size, .mode = CUBE_FILL_FACES };
        vkCmdPushConstants(cmd, m_layout, VK_SHADER_STAGE_ALL, 0, sizeof(constants), &constants);
        vkCmdDispatch(cmd, groupsFor(size), groupsFor(size), 6);
    }

    gfx::transition(cmd, {
        .image = m_cube.image.image,
        .oldLayout = VK_IMAGE_LAYOUT_GENERAL,
        .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        .srcStage = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
        .srcAccess = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
        .dstStage = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
        .dstAccess = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT
    });

    m_dirty = false;
    m_bakedVersions = pipelineVersions();
}

}
