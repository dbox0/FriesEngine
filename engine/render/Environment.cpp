#include "Environment.h"

#include <format>

#include "ResourceStore.h"
#include "gfx/Barriers.h"
#include "gfx/Context.h"
#include "gfx/GpuProfiler.h"
#include "gfx/StagingUploader.h"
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
    m_equirectPipeline = m_pipelines.addCompute("equirect_to_cube", shaderDir / "equirect_to_cube.comp", layout);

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

    VkSamplerCreateInfo equirectSampler = samplerInfo;
    equirectSampler.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;   // longitude wraps
    equirectSampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    equirectSampler.maxLod = 0.0f;
    m_equirectSamplerSlot = m_resources.samplerSlot(m_resources.addSampler(equirectSampler));

    m_cube = createCube(CubeSize, gfx::fullMipCount(CubeSize),
                        VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, "environment cube");
}

void Environment::shutdown()
{
    retireSource();
    retireCube(m_cube);
}

void Environment::setSource(const assets::HdrImage &image)
{
    retireSource();
    m_source = m_ctx.createImage({ image.width, image.height }, VK_FORMAT_R16G16B16A16_SFLOAT,
                                 VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, "environment source");
    const gfx::ImageLevel level
    {
        .data = image.texels.data(),
        .size = image.texels.size() * sizeof(uint16_t),
        .extent = { image.width, image.height }
    };
    m_uploader.uploadImage(m_source, { &level, 1 });
    m_sourceSlot = m_resources.registerSampledView(m_source.view);
    m_dirty = true;
}

void Environment::clearSource()
{
    retireSource();
    m_dirty = true;
}

void Environment::retireSource()
{
    if (!m_source.image) {
        return;
    }
    m_resources.releaseSampledView(m_sourceSlot);
    m_ctx.retire(m_source);
    m_source = gfx::Image{};
    m_sourceSlot = 0;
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
    return m_pipelines.version(m_fillPipeline) + m_pipelines.version(m_equirectPipeline);
}

void Environment::recordBake(VkCommandBuffer cmd, gfx::GpuProfiler &profiler)
{
    if (!m_dirty && m_bakedVersions == pipelineVersions()) {
        return;
    }
    const gfx::GpuProfiler::Scope scope(profiler, cmd, "Environment bake");

    if (m_source.image) {
        recordFromEquirect(cmd);
        recordMipChain(cmd);
    } else {
        recordFill(cmd, glm::vec4(0.5f, 0.5f, 0.5f, 1.0f));
    }

    m_dirty = false;
    m_bakedVersions = pipelineVersions();
}

void Environment::recordFill(VkCommandBuffer cmd, glm::vec4 color)
{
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
        const CubeFillConstants constants
        {
            .targetSlot = m_cube.storageSlots[mip],
            .size = size,
            .mode = CUBE_FILL_UNIFORM,
            .color = color
        };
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
}

void Environment::recordFromEquirect(VkCommandBuffer cmd)
{
    gfx::transition(cmd, {
        .image = m_cube.image.image,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout = VK_IMAGE_LAYOUT_GENERAL,
        .srcStage = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
        .dstStage = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
        .dstAccess = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
        .baseMip = 0,
        .mipCount = 1
    });

    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, m_pipelines.get(m_equirectPipeline));
    const EquirectConstants constants
    {
        .sourceSlot = m_sourceSlot,
        .samplerSlot = m_equirectSamplerSlot,
        .targetSlot = m_cube.storageSlots[0],
        .size = CubeSize
    };
    vkCmdPushConstants(cmd, m_layout, VK_SHADER_STAGE_ALL, 0, sizeof(constants), &constants);
    vkCmdDispatch(cmd, groupsFor(CubeSize), groupsFor(CubeSize), 6);
}

// Blits each mip from the one above. Every barrier names exactly one mip of all six faces.
void Environment::recordMipChain(VkCommandBuffer cmd)
{
    gfx::transition(cmd, {
        .image = m_cube.image.image,
        .oldLayout = VK_IMAGE_LAYOUT_GENERAL,
        .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        .srcStage = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
        .srcAccess = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
        .dstStage = VK_PIPELINE_STAGE_2_BLIT_BIT,
        .dstAccess = VK_ACCESS_2_TRANSFER_READ_BIT,
        .baseMip = 0,
        .mipCount = 1
    });

    for (uint32_t mip = 1; mip < m_cube.image.mipLevels; ++mip) {
        gfx::transition(cmd, {
            .image = m_cube.image.image,
            .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
            .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .srcStage = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
            .dstStage = VK_PIPELINE_STAGE_2_BLIT_BIT,
            .dstAccess = VK_ACCESS_2_TRANSFER_WRITE_BIT,
            .baseMip = mip,
            .mipCount = 1
        });

        const auto source = static_cast<int32_t>(std::max(1u, CubeSize >> (mip - 1)));
        const auto target = static_cast<int32_t>(std::max(1u, CubeSize >> mip));
        const VkImageBlit2 region
        {
            .sType = VK_STRUCTURE_TYPE_IMAGE_BLIT_2,
            .srcSubresource{ .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT, .mipLevel = mip - 1, .layerCount = 6 },
            .srcOffsets{ {}, { source, source, 1 } },
            .dstSubresource{ .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT, .mipLevel = mip, .layerCount = 6 },
            .dstOffsets{ {}, { target, target, 1 } }
        };
        const VkBlitImageInfo2 blit
        {
            .sType = VK_STRUCTURE_TYPE_BLIT_IMAGE_INFO_2,
            .srcImage = m_cube.image.image,
            .srcImageLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            .dstImage = m_cube.image.image,
            .dstImageLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .regionCount = 1,
            .pRegions = &region,
            .filter = VK_FILTER_LINEAR
        };
        vkCmdBlitImage2(cmd, &blit);

        gfx::transition(cmd, {
            .image = m_cube.image.image,
            .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            .srcStage = VK_PIPELINE_STAGE_2_BLIT_BIT,
            .srcAccess = VK_ACCESS_2_TRANSFER_WRITE_BIT,
            .dstStage = VK_PIPELINE_STAGE_2_BLIT_BIT,
            .dstAccess = VK_ACCESS_2_TRANSFER_READ_BIT,
            .baseMip = mip,
            .mipCount = 1
        });
    }

    gfx::transition(cmd, {
        .image = m_cube.image.image,
        .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        .srcStage = VK_PIPELINE_STAGE_2_BLIT_BIT,
        .srcAccess = VK_ACCESS_2_TRANSFER_WRITE_BIT,
        .dstStage = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
        .dstAccess = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT
    });
}

}
