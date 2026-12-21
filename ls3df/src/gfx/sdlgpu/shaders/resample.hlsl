// The scene drawn at another size, resampled into the back buffer (LS3DF.ini [Render] RenderScale, Sharpening;
// gfx/fixed/fixed_device.h). One pass over the whole back buffer, before the HUD is drawn on it:
// - larger than the back buffer (supersampling): each pixel the mean of its footprint in the scene, from 2 x 2
//   bilinear samples a quarter of the footprint from its centre (at twice the size, exactly the 2 x 2 texels);
// - not larger: one bilinear sample;
// - with sharpening, the result sharpened by the contrast-adaptive filter of AMD's FidelityFX CAS (its cross of
//   four neighbours, each resampled the same way): flat areas and strong edges are left as they are, soft detail
//   is lifted, so no halos.
//
// Alpha is resampled as colour is (the HUD may blend by it), not sharpened.
//
// One source like occlusion.hlsl, for the same compilers, with SDL_GPU's bindings: fragment samplers t/s0 space2
// (Vulkan set 2), fragment uniforms b0 space3 (set 3). OpenGL compiles it as GLSL 3.30 with GLSL and one of
// VERTEX_STAGE or PIXEL_STAGE. As there, the targets have Direct3D's rows on every API: a pixel's window position
// is its place in the picture from the top, on OpenGL too (its vertex stage turns y over).

#ifdef GLSL
#define float2 vec2
#define float3 vec3
#define float4 vec4
#define lerp mix
#define saturate(x) clamp((x), 0.0, 1.0)
#define const
#define READ(uv) textureLod(scene, uv, 0.0)
#else
#ifdef __spirv__
#define VK_SAMPLER(n) [[vk::combinedImageSampler]][[vk::binding(n, 2)]]
#else
#define VK_SAMPLER(n)
#endif
#define READ(uv) scene.SampleLevel(sceneSampler, uv, 0)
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
layout(std140) uniform ResampleUniforms
#else
cbuffer ResampleUniforms : register(b0, space3)
#endif
{
    float4 source;              // the scene's 1 / width, 1 / height, width, height
    float4 shape;               // the scene's pixels for one of the back buffer's (x, y); z: 1, the 2 x 2 samples
                                // (larger than the back buffer); w: the sharpening, 0 - 1
};

#ifdef GLSL
uniform sampler2D scene;
layout(location = 0) out vec4 outColour;
#else
VK_SAMPLER(0) Texture2D scene : register(t0, space2);
VK_SAMPLER(0) SamplerState sceneSampler : register(s0, space2);
#endif

// The back buffer's pixel at `p` (its window position: a pixel's centre is at .5) from the scene.
float4 Resampled(float2 p)
{
    const float2 centre = p * shape.xy;
    if (shape.z == 0.0)
        return READ(centre * source.xy);
    const float2 d = shape.xy * 0.25;
    return (READ((centre + float2(-d.x, -d.y)) * source.xy) + READ((centre + float2(d.x, -d.y)) * source.xy) +
            READ((centre + float2(-d.x, d.y)) * source.xy) + READ((centre + float2(d.x, d.y)) * source.xy)) * 0.25;
}

float4 Pixel(float2 p)
{
    const float4 centre = Resampled(p);
    if (shape.w <= 0.0)
        return centre;
    const float3 c = centre.rgb;
    const float3 n = Resampled(p + float2(0.0, -1.0)).rgb;
    const float3 s = Resampled(p + float2(0.0, 1.0)).rgb;
    const float3 w = Resampled(p + float2(-1.0, 0.0)).rgb;
    const float3 e = Resampled(p + float2(1.0, 0.0)).rgb;
    const float3 lo = min(c, min(min(n, s), min(w, e)));
    const float3 hi = max(c, max(max(n, s), max(w, e)));
    // CAS: the more room the neighbourhood leaves before black or white, against its brightest, the more weight.
    const float3 amount = sqrt(saturate(min(lo, float3(1.0, 1.0, 1.0) - hi) / max(hi, float3(1.0 / 1024.0, 1.0 / 1024.0, 1.0 / 1024.0))));
    const float3 weight = amount * (-1.0 / lerp(8.0, 5.0, shape.w));
    return float4(saturate((c + (n + s + w + e) * weight) / (float3(1.0, 1.0, 1.0) + 4.0 * weight)), centre.a);
}

#ifdef GLSL
void main()
{
    outColour = Pixel(gl_FragCoord.xy);
}
#else
float4 PSMain(float4 position : SV_Position) : SV_Target
{
    return Pixel(position.xy);
}
#endif

#endif
