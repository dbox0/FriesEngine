#include "HdrImage.h"

#include <algorithm>
#include <cmath>

#include <glm/gtc/packing.hpp>
#include <stb_image.h>

namespace assets
{

namespace
{

// Half floats overflow to infinity above 65504, and one infinite texel turns every filtered bake into NaN.
constexpr float MaxRadiance = 65000.0f;

}

std::optional<HdrImage> loadHdr(const std::filesystem::path &path, std::string &error)
{
    int width = 0;
    int height = 0;
    int channels = 0;
    float *pixels = stbi_loadf(path.string().c_str(), &width, &height, &channels, 4);
    if (!pixels) {
        error = stbi_failure_reason();
        return std::nullopt;
    }

    HdrImage image{ .width = static_cast<uint32_t>(width), .height = static_cast<uint32_t>(height) };
    const size_t count = static_cast<size_t>(width) * static_cast<size_t>(height) * 4;
    image.texels.resize(count);
    for (size_t i = 0; i < count; ++i) {
        const float value = std::isfinite(pixels[i]) ? std::clamp(pixels[i], 0.0f, MaxRadiance) : 0.0f;
        image.texels[i] = glm::packHalf1x16(value);
    }
    stbi_image_free(pixels);
    return image;
}

}
