// The glow around the scene's brightest parts (LS3DF.ini [Render] Bloom; gfx/fixed/fixed_device.h). From the finished
// scene (with the weapon in the hand, before the HUD), in targets of 16-bit floats, each half the size of the one before:
// - PSDown: the next smaller one, each pixel from 13 bilinear samples around it (five overlapping 4 x 4 boxes), so a
//   small highlight does not flicker as it moves. The first one takes only what is bright: a colour's share grows
//   smoothly from none at the threshold to all of it at full brightness (by its largest channel: the hue is kept);
// - PSUp: from the smallest back up, each smoothed (a 3 x 3 tent) over the next larger one and weighed against it by
//   its alpha, so that the largest ends as the plain mean of them all: a tight glow and a wide one.
// resample.hlsl lays the result over the scene.
//
// One source like occlusion.hlsl, for the same compilers, with SDL_GPU's bindings: fragment samplers t/s0 space2
// (Vulkan set 2), fragment uniforms b0 space3 (set 3). OpenGL compiles it as GLSL 3.30 with GLSL, one of
// VERTEX_STAGE or PIXEL_STAGE, and BLOOM_PASS (0 down, 1 up). As there, the targets have Direct3D's rows on every API:
// a pixel's window position is its place in the picture from the top, on OpenGL too (its vertex stage turns y over).

#ifdef GLSL
#define float2 vec2
#define float3 vec3
#define float4 vec4
#define saturate(x) clamp((x), 0.0, 1.0)
#define const
#define READ(uv) textureLod(picture, uv, 0.0)
#else
#ifdef __spirv__
#define VK_SAMPLER(n) [[vk::combinedImageSampler]][[vk::binding(n, 2)]]
#else
#define VK_SAMPLER(n)
#endif
#define READ(uv) picture.SampleLevel(pictureSampler, uv, 0)
#endif

#ifdef GLSL
#ifdef VERTEX_STAGE
void main()
{
    vec2 p = vec2(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? -3.0 : 1.0);
    gl_Position = vec4(p.x, -p.y, 0.0, 1.0);
}
#endif
#else
float4 VSMain(uint id : SV_VertexID) : SV_Position
{
    const float2 p = float2(id == 1 ? 3.0 : -1.0, id == 2 ? -3.0 : 1.0);
    return float4(p, 0.0, 1.0);
}
#endif

#if !defined(GLSL) || defined(PIXEL_STAGE)

#ifdef GLSL
layout(std140) uniform BloomUniforms
#else
cbuffer BloomUniforms : register(b0, space3)
#endif
{
    float4 size;                // x, y: 1 / the target's width and height; z, w: 1 / the source's
    float4 shape;               // down: x: 1, only what is bright (the first); y: the threshold, z: 1 / (1 - it).
                                // up: w: its share against the target's
};

#ifdef GLSL
uniform sampler2D picture;
layout(location = 0) out vec4 outColour;
#else
VK_SAMPLER(0) Texture2D picture : register(t0, space2);
VK_SAMPLER(0) SamplerState pictureSampler : register(s0, space2);
#endif

float3 Bright(float2 uv)
{
    const float3 c = READ(uv).rgb;
    if (shape.x == 0.0)
        return c;
    const float share = saturate((max(c.r, max(c.g, c.b)) - shape.y) * shape.z);
    return c * (share * share);
}

float4 Down(float2 p)
{
    const float2 uv = p * size.xy;
    const float2 d = size.zw;
    // The box over the middle (half the weight), then the four around it that share its corners.
    float3 sum = (Bright(uv + float2(-d.x, -d.y)) + Bright(uv + float2(d.x, -d.y)) + Bright(uv + float2(-d.x, d.y)) +
                  Bright(uv + float2(d.x, d.y))) * 0.125;
    sum += (Bright(uv + float2(-2.0 * d.x, -2.0 * d.y)) + Bright(uv + float2(2.0 * d.x, -2.0 * d.y)) +
            Bright(uv + float2(-2.0 * d.x, 2.0 * d.y)) + Bright(uv + float2(2.0 * d.x, 2.0 * d.y))) * 0.03125;
    sum += (Bright(uv + float2(0.0, -2.0 * d.y)) + Bright(uv + float2(0.0, 2.0 * d.y)) +
            Bright(uv + float2(-2.0 * d.x, 0.0)) + Bright(uv + float2(2.0 * d.x, 0.0))) * 0.0625;
    sum += Bright(uv) * 0.125;
    return float4(sum, 1.0);
}

float4 Up(float2 p)
{
    const float2 uv = p * size.xy;
    const float2 d = size.zw;
    float3 sum = READ(uv).rgb * 4.0;
    sum += (READ(uv + float2(-d.x, 0.0)).rgb + READ(uv + float2(d.x, 0.0)).rgb + READ(uv + float2(0.0, -d.y)).rgb +
            READ(uv + float2(0.0, d.y)).rgb) * 2.0;
    sum += READ(uv + float2(-d.x, -d.y)).rgb + READ(uv + float2(d.x, -d.y)).rgb + READ(uv + float2(-d.x, d.y)).rgb +
           READ(uv + float2(d.x, d.y)).rgb;
    return float4(sum * 0.0625, shape.w);
}

#ifdef GLSL
void main()
{
#if BLOOM_PASS == 0
    outColour = Down(gl_FragCoord.xy);
#else
    outColour = Up(gl_FragCoord.xy);
#endif
}
#else
float4 PSDown(float4 position : SV_Position) : SV_Target
{
    return Down(position.xy);
}
float4 PSUp(float4 position : SV_Position) : SV_Target
{
    return Up(position.xy);
}
#endif

#endif
