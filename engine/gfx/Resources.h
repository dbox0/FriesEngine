#pragma once
#include "Vk.h"

namespace gfx
{

struct Buffer
{
    VkBuffer        buffer     = VK_NULL_HANDLE;
    VmaAllocation   allocation = nullptr;
    VkDeviceSize    size       = 0;
    VkDeviceAddress address    = 0;         // set when created with SHADER_DEVICE_ADDRESS usage
    void           *mapped     = nullptr;   // set for host-visible buffers
};

struct Image
{
    VkImage       image      = VK_NULL_HANDLE;
    VkImageView   view       = VK_NULL_HANDLE;
    VmaAllocation allocation = nullptr;
    VkFormat      format     = VK_FORMAT_UNDEFINED;
    VkExtent2D    extent{};
    uint32_t      mipLevels   = 1;
    uint32_t      arrayLayers = 1;
};

struct ImageDesc
{
    VkExtent2D        extent{};
    VkFormat          format    = VK_FORMAT_UNDEFINED;
    VkImageUsageFlags usage     = 0;
    uint32_t          mipLevels = 1;
    bool              cube      = false;   // 6 layers, cube-compatible, default view of type CUBE
};

inline uint32_t fullMipCount(uint32_t size)
{
    uint32_t count = 1;
    while (size > 1) {
        size /= 2;
        ++count;
    }
    return count;
}

struct ImageLevel
{
    const void  *data = nullptr;
    VkDeviceSize size = 0;
    VkExtent2D   extent{};
};
    enum class MemoryIntent { GpuOnly, Upload, Readback };
}
