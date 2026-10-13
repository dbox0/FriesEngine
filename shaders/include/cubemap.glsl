#ifndef CUBEMAP_GLSL
#define CUBEMAP_GLSL

vec3 cubeDirection(uint face, uvec2 texel, uint size)
{
    vec2 uv = (vec2(texel) + 0.5) / float(size) * 2.0 - 1.0;
    vec3 direction;
    switch (face) {
    case 0u: direction = vec3( 1.0, -uv.y, -uv.x); break;
    case 1u: direction = vec3(-1.0, -uv.y,  uv.x); break;
    case 2u: direction = vec3( uv.x,  1.0,  uv.y); break;
    case 3u: direction = vec3( uv.x, -1.0, -uv.y); break;
    case 4u: direction = vec3( uv.x, -uv.y,  1.0); break;
    default: direction = vec3(-uv.x, -uv.y, -1.0); break;
    }
    return normalize(direction);
}

#endif
