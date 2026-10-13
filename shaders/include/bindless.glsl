#ifndef BINDLESS_GLSL
#define BINDLESS_GLSL

#extension GL_EXT_nonuniform_qualifier : require

layout(set = 0, binding = 0) uniform texture2D   textures[];
layout(set = 0, binding = 0) uniform textureCube cubeTextures[];
layout(set = 0, binding = 1) uniform sampler     samplers[];
layout(set = 0, binding = 2, rgba16f) uniform writeonly image2DArray storageArrays[];

vec4 sampleTexture(uint ref, vec2 uv)
{
    uint slot = ref & TEXTURE_REF_SLOT_MASK;
    uint samplerSlot = ref >> TEXTURE_REF_SAMPLER_SHIFT;
    return texture(sampler2D(textures[nonuniformEXT(slot)], samplers[nonuniformEXT(samplerSlot)]), uv);
}

vec4 sampleCube(uint slot, uint samplerSlot, vec3 direction, float lod)
{
    return textureLod(samplerCube(cubeTextures[slot], samplers[samplerSlot]), direction, lod);
}

#endif
