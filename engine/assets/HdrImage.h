#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace assets
{

// An equirectangular radiance image, RGBA16F texels, ready to upload.
struct HdrImage
{
    uint32_t              width  = 0;
    uint32_t              height = 0;
    std::vector<uint16_t> texels;   // 4 halfs per pixel
};

std::optional<HdrImage> loadHdr(const std::filesystem::path &path, std::string &error);

}
