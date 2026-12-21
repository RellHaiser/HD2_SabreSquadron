// Direct3D 8's fixed-function pipeline as one vertex shader and one pixel shader, driven by uniforms
// (gfx/fixed/fixed_device.cpp fills them from the device's states). One source for every API:
// - compiled to DXIL (Direct3D 12) and SPIR-V (Vulkan) by build.py, with SDL_GPU's bindings: vertex
//   uniforms b0 space1 (Vulkan set 1), fragment samplers t/s0-2 space2 (set 2) and the scene's depth
//   t/s3 (soft particles; the sun's shadow map for a draw that takes sun shadows), an animated water
//   texture's next frame t/s4, fragment uniforms b0
//   space3 (set 3), the lighting b1 space3 (per-pixel lighting: the vertex block's first part, pushed
//   again) and the sun shadows' casters b2 space3. build.py compiles each entry point with its
//   stage alone defined, VERTEX_STAGE or PIXEL_STAGE, as the OpenGL driver does;
// - compiled as GLSL 3.30 by the OpenGL driver (gfx/opengl), with GLSL and one of VERTEX_STAGE or
//   PIXEL_STAGE defined. So it keeps to what both languages take: no integer as a condition, no scalar
//   assigned to a vector, no C cast, no array initialiser; the macros below cover the rest.
//
// Vertex inputs, whatever the vertex format (missing ones come from a buffer of defaults):
//   0 position (xyz, or xyzw pre-transformed: screen x, y, z, 1/w), 1 normal, 2 diffuse, 3 specular
//   (D3DCOLOR: read as B, G, R, A), 4 and 5 the first two texture coordinate sets.
//
// The rules followed are Direct3D 9's documented fixed-function ones (Direct3D 8's are the same):
// lighting in camera space, colour sources, attenuation and spot falloff; vertex fog (and the
// specular alpha as the fog of pre-transformed vertices); texture stages with their arguments and
// modifiers, each result clamped; alpha test on 8-bit alpha. Pixel centres are Direct3D 9's (at
// whole coordinates): positions move half a pixel. With LS3DF.ini PerPixelLighting the same lighting
// runs for each pixel instead of each vertex, on the camera-space position and normal between them.
// With LS3DF.ini SunShadows a draw that takes them is darkened where a caster of the sun's shadow map is
// between it and the light, as the engine's projected shadows darkened what they fell on. With LS3DF.ini
// WaterReflections a water draw shows the scene mirrored in its plane (drawn before, slot 2), as much as
// Fresnel's law has water reflect at the angle it is seen, rippled by its own texture. With LS3DF.ini
// WaterMotion still water's texture drifts and sways (a second, larger layer of it moving across shifts where it
// is read), and with WaterGlint the sun glints on the waves its brightness gives. With WaterFrameBlend an
// animated water texture fades from its frame into the next (slot 4) as the animation goes, instead of jumping;
// where the frames' picture drifts, each is read moved along with it, so the picture glides.

#define MAX_LIGHTS 8
#define STAGES 3

#ifdef GLSL
#define float2 vec2
#define float3 vec3
#define float4 vec4
#define int4 ivec4
#define float4x4 mat4
#define lerp mix
#define frac fract
#define saturate(x) clamp((x), 0.0, 1.0)
#define ddx dFdx
#define ddy dFdy
#define mul(v, m) ((v) * (m))
#define const
#define SEM(x)
#define UNROLL
#define ROW_MAJOR
#define BLOCK(name, b, space) layout(std140, row_major) uniform name
#else
#define SEM(x) : x
#define UNROLL [unroll]
#define ROW_MAJOR row_major
#define BLOCK(name, b, space) cbuffer name : register(b, space)
#if !defined(VERTEX_STAGE) && !defined(PIXEL_STAGE)
#define VERTEX_STAGE
#define PIXEL_STAGE
#endif
// A stage's texture and sampler: one combined image sampler in Vulkan, SDL_GPU's binding.
#ifdef __spirv__
#define VK_SAMPLER(n) [[vk::combinedImageSampler]][[vk::binding(n, 2)]]
#else
#define VK_SAMPLER(n)
#endif
#endif

// ---- vertex uniforms

struct S_light {
    float4 diffuse, specular, ambient;
    float4 position;            // camera space
    float4 direction;           // camera space, normalised (where the light points)
    float4 range_falloff_att0_att1;
    float4 att2_cosTheta_cosPhi_type;   // (half angles); type 1 point, 2 spot, 3 directional
};

// What lighting reads: the vertex block's first part, so the pixel stage can have it too (per-pixel
// lighting): OpenGL's pixel stage declares the whole vertex block, SDL_GPU's gets these bytes pushed again.
struct S_lighting {
    float4 globalAmbient;
    float4 materialDiffuse, materialAmbient, materialSpecular, materialEmissive;
    float4 materialPower;       // x
    int4 materialSource;        // diffuse, specular, ambient, emissive: 0 material, 1 diffuse, 2 specular
    int4 lightCount;            // x; y: the flags (mode.w)
    S_light lights[MAX_LIGHTS];
};

#if defined(VERTEX_STAGE) || defined(GLSL)
BLOCK(VertexUniforms, b0, space1)
{
    S_lighting lighting;
    ROW_MAJOR float4x4 worldView;
    ROW_MAJOR float4x4 projection;
    ROW_MAJOR float4x4 textureMatrix[STAGES];
    float4 rows[4];             // programmable: oPos.x, y, z, w as dot products with these
    float4 viewport;            // pre-transformed: x, y, 2 / width, -2 / height
    float4 pixelOffset;         // half a pixel in clip space (x, y) and its depth range (z: min, w: max - min)
    int4 mode;                  // x: 0 transformed, 1 pre-transformed, 2 programmable; y: lighting;
                                // z: fog (0 none, 1 exp, 2 exp2, 3 linear; 4: from specular alpha); w: flags
    int4 texGen[STAGES];        // x: coordinate set, y: generation (0, 1 normal, 2 position, 3 reflection),
                                // z: transform flags (count, 256 projected)
    float4 fog;                 // start, end, density, 1 / (end - start)
};
#else
BLOCK(LightingUniforms, b1, space3)
{
    S_lighting lighting;
};
#endif

// mode.w flags
#define F_NORMAL 1
#define F_DIFFUSE 2
#define F_SPECULAR 4
#define F_NORMALIZE 8
#define F_LOCALVIEWER 16
#define F_SPECULARENABLE 32
#define F_PERPIXEL 64           // LS3DF.ini PerPixelLighting: the lighting is the pixel stage's

struct VSIn {
    float4 position SEM(TEXCOORD0);
    float3 normal SEM(TEXCOORD1);
    float4 diffuse SEM(TEXCOORD2);
    float4 specular SEM(TEXCOORD3);
    float4 tex0 SEM(TEXCOORD4);
    float4 tex1 SEM(TEXCOORD5);
};

struct VSOut {
    float4 position SEM(SV_Position);
    float4 diffuse SEM(TEXCOORD0);
    float4 specular SEM(TEXCOORD1);    // a: the fog factor
    float4 tex0 SEM(TEXCOORD2);
    float4 tex1 SEM(TEXCOORD3);
    float4 tex2 SEM(TEXCOORD4);
    float4 litPosition SEM(TEXCOORD5);  // camera-space position (transformed draws); w: per-pixel lighting, the vertex
                                        // specular's alpha
    float4 litNormal SEM(TEXCOORD6);    // per-pixel lighting: camera-space normal; w: its length
};

float4 Source(int source, float4 material, float4 diffuse, float4 specular, int flags)
{
    if (source == 1 && (flags & F_DIFFUSE) != 0)
        return diffuse;
    if (source == 2 && (flags & F_SPECULAR) != 0)
        return specular;
    return material;
}

// Direct3D's lighting of a point (camera space; `n` as the vertex had it) with the vertex's colours: the lit
// diffuse colour (alpha: the diffuse source's) and specular colour, each clamped.
void Light(float3 cameraPosition, float3 n, float4 vertexDiffuse, float4 vertexSpecular, out float4 litDiffuse,
           out float4 litSpecular)
{
    const int flags = lighting.lightCount.y;
    const float4 cd = Source(lighting.materialSource.x, lighting.materialDiffuse, vertexDiffuse, vertexSpecular, flags);
    const float4 cs = Source(lighting.materialSource.y, lighting.materialSpecular, vertexDiffuse, vertexSpecular, flags);
    const float4 ca = Source(lighting.materialSource.z, lighting.materialAmbient, vertexDiffuse, vertexSpecular, flags);
    const float4 ce = Source(lighting.materialSource.w, lighting.materialEmissive, vertexDiffuse, vertexSpecular, flags);
    float3 ambient = lighting.globalAmbient.rgb;
    float3 diffuse = float3(0, 0, 0), specular = float3(0, 0, 0);
    for (int i = 0; i < lighting.lightCount.x; ++i) {
        const S_light l = lighting.lights[i];
        const int type = int(l.att2_cosTheta_cosPhi_type.w);
        float3 toLight;
        float attenuation = 1;
        if (type == 3) {
            toLight = -l.direction.xyz;
        } else {
            const float3 d = l.position.xyz - cameraPosition;
            const float distance = length(d);
            toLight = d / max(distance, 1e-20);
            if (distance > l.range_falloff_att0_att1.x)
                attenuation = 0;
            else {
                const float a = l.range_falloff_att0_att1.z + l.range_falloff_att0_att1.w * distance +
                                l.att2_cosTheta_cosPhi_type.x * distance * distance;
                attenuation = a > 0.0 ? 1.0 / a : 1.0;
            }
            if (type == 2) {
                const float rho = dot(-toLight, l.direction.xyz);
                const float cosTheta = l.att2_cosTheta_cosPhi_type.y, cosPhi = l.att2_cosTheta_cosPhi_type.z;
                float spot;
                if (rho > cosTheta)
                    spot = 1;
                else if (rho <= cosPhi)
                    spot = 0;
                else
                    spot = pow(saturate((rho - cosPhi) / (cosTheta - cosPhi)), l.range_falloff_att0_att1.y);
                attenuation *= spot;
            }
        }
        ambient += l.ambient.rgb * attenuation;
        const float nl = dot(n, toLight);
        if (nl > 0.0) {
            diffuse += l.diffuse.rgb * (nl * attenuation);
            if ((flags & F_SPECULARENABLE) != 0) {
                const float3 toViewer = (flags & F_LOCALVIEWER) != 0 ? normalize(-cameraPosition) : float3(0, 0, -1);
                const float nh = dot(n, normalize(toViewer + toLight));
                if (nh > 0.0 && lighting.materialPower.x > 0.0)
                    specular += l.specular.rgb * (pow(nh, lighting.materialPower.x) * attenuation);
            }
        }
    }
    litDiffuse = float4(saturate(ca.rgb * ambient + cd.rgb * diffuse + ce.rgb), saturate(cd.a));
    litSpecular = float4(saturate(cs.rgb * specular), 0);
}

#ifdef VERTEX_STAGE

float4 TexCoord(int stage, VSIn v, float3 cameraPosition, float3 cameraNormal)
{
    const int4 g = texGen[stage];
    float4 t;
    if (g.y == 1)
        t = float4(cameraNormal, 1);
    else if (g.y == 2)
        t = float4(cameraPosition, 1);
    else if (g.y == 3) {
        const float3 e = normalize(cameraPosition);
        t = float4(e - 2 * dot(e, cameraNormal) * cameraNormal, 1);
    } else
        t = g.x == 0 ? float4(v.tex0.xy, 1, 1) : float4(v.tex1.xy, 1, 1);
    const int count = g.z & 255;
    if (count != 0) {
        // (A 2-element coordinate is (u, v, 1, 0) to the matrix, as Direct3D extends it.)
        float4 in4 = g.y == 0 ? float4(t.xy, 1, 0) : t;
        t = mul(in4, textureMatrix[stage]);
        if ((g.z & 256) != 0) {
            const float q = count == 2 ? t.y : count == 3 ? t.z : t.w;
            t = float4(t.xy, 1, q);
        } else
            t.w = 1;
    } else
        t.w = 1;
    return t;
}

VSOut VSMain(VSIn v)
{
    VSOut o;
    const int flags = mode.w;
    const float4 vertexDiffuse = v.diffuse.zyxw;
    const float4 vertexSpecular = v.specular.zyxw;
    float3 cameraPosition = float3(0, 0, 0);
    float3 cameraNormal = float3(0, 0, 1);
    float fogFactor = 1;
    o.litPosition = float4(0, 0, 0, 0);
    o.litNormal = float4(0, 0, 0, 0);

    if (mode.x == 1) {
        // Pre-transformed: screen position and 1 / w.
        const float w = v.position.w != 0.0 ? 1.0 / v.position.w : 1.0;
        const float2 ndc = float2((v.position.x + 0.5 - viewport.x) * viewport.z - 1.0,
                                  (v.position.y + 0.5 - viewport.y) * viewport.w + 1.0);
        const float z = (v.position.z - pixelOffset.z) / (pixelOffset.w != 0.0 ? pixelOffset.w : 1.0);
        o.position = float4(ndc * w, z * w, w);
        o.diffuse = (flags & F_DIFFUSE) != 0 ? vertexDiffuse : float4(1, 1, 1, 1);
        o.specular = (flags & F_SPECULAR) != 0 ? vertexSpecular : float4(0, 0, 0, 0);
        if (mode.z != 0)
            fogFactor = o.specular.a;
    } else {
        if (mode.x == 2) {
            const float4 p = float4(v.position.xyz, 1);
            o.position = float4(dot(p, rows[0]), dot(p, rows[1]), dot(p, rows[2]), dot(p, rows[3]));
            cameraPosition = p.xyz;
        } else {
            const float4 p = mul(float4(v.position.xyz, 1), worldView);
            cameraPosition = p.xyz;
            o.position = mul(p, projection);
            cameraNormal = mul(float4(v.normal, 0), worldView).xyz;
            if ((flags & F_NORMALIZE) != 0)
                cameraNormal = normalize(cameraNormal);
        }
        // Half a pixel, as Direct3D 9's pixel centres are.
        o.position.xy += pixelOffset.xy * o.position.w;
        o.litPosition = float4(cameraPosition, 0);      // (sun shadows read it; per-pixel lighting too)

        if (mode.y != 0 && (flags & F_NORMAL) != 0) {
            if ((flags & F_PERPIXEL) != 0) {
                // (The pixel stage lights it, from these.)
                o.diffuse = vertexDiffuse;
                o.specular = vertexSpecular;
                o.litPosition = float4(cameraPosition, vertexSpecular.a);
                o.litNormal = float4(cameraNormal, length(cameraNormal));
            } else {
                Light(cameraPosition, cameraNormal, vertexDiffuse, vertexSpecular, o.diffuse, o.specular);
            }
        } else {
            o.diffuse = (flags & F_DIFFUSE) != 0 ? vertexDiffuse : float4(1, 1, 1, 1);
            o.specular = (flags & F_SPECULAR) != 0 ? vertexSpecular : float4(0, 0, 0, 0);
        }
        // Vertex fog on the camera-space depth.
        const float depth = abs(cameraPosition.z);
        if (mode.z == 3)
            fogFactor = saturate((fog.y - depth) * fog.w);
        else if (mode.z == 1)
            fogFactor = saturate(exp(-fog.z * depth));
        else if (mode.z == 2)
            fogFactor = saturate(exp(-(fog.z * depth) * (fog.z * depth)));
        else if (mode.z == 4)
            fogFactor = o.specular.a;
    }
    o.specular.a = fogFactor;
    o.tex0 = TexCoord(0, v, cameraPosition, cameraNormal);
    o.tex1 = TexCoord(1, v, cameraPosition, cameraNormal);
    o.tex2 = TexCoord(2, v, cameraPosition, cameraNormal);
    return o;
}
#endif

// ---- pixel uniforms

#ifdef PIXEL_STAGE
BLOCK(PixelUniforms, b0, space3)
{
    int4 colorStage[STAGES];    // op, arg1, arg2, (bound: has a texture)
    int4 alphaStage[STAGES];    // op, arg1, arg2, -
    float4 bumpMatrix[STAGES];  // BUMPENVMAT00, 01, 10, 11
    float4 textureFactor;
    float4 fogColor;
    int4 pixelFlags;            // x: fog, y: specular, z: alpha test function (1 never ... 8 always, 0 off), w: alpha ref (0-255)
    int4 coverage;              // x: the alpha test is alpha to coverage; y: bit s, stage s is a lightmap (cubic);
                                // z: a soft particle's fade (0 none, 1 alpha, 2 colour, 3 towards white, 4 grey);
                                // w: lit here (per-pixel lighting)
    float4 soft;                // a soft particle's: the scene's projection _33, _43, 1 / its fade distance
    int4 shadow;                // x: the draw takes sun shadows; y, z: from which casters (bit k: caster k, then 32 + k)
    float4 shadowRows[3];       // camera space to the light's: x, y, z as dot products with (position, 1)
    float4 water;               // a water draw's reflection: x the most (0: none), y, z: 1 / the back buffer's width
                                // and height, w: the ripples' reach (reflection coordinates at camera depth 1 for a
                                // unit of its texture's change)
    float4 waterPlane;          // the water's normal in camera space
    int4 waterFlags;            // x: its texture's stage, y: its alpha weighs its blend, z: it moves, w: the sun
                                // glints on it
    float4 waterMotion;         // still water's: x, y its texture's drift; z, w the swaying layer's
    float4 waterWave;           // x: the swaying layer's scale, y: how far it sways the texture (for a unit of
                                // its change over 2 texels), z: the waves' height for a unit of brightness (m),
                                // w: the glint's sharpness
    float4 waterSun;            // x, y, z: towards the sun (camera space), w: the glint's strength
    float4 waterSunColor;
    float4 waterUp;             // up (camera space)
    float4 dither;              // LS3DF.ini LodFades: x, y the pattern's range of the pixels kept; z: 1, it applies
    float4 waterFrame;          // LS3DF.ini WaterFrameBlend: x how far to the next frame (slot 4), y the stage of the
                                // frame, z: 1, it fades between them
    float4 waterDrift;          // x, y: how far the frame's picture moves into the next's (texture coordinates)
};

// LS3DF.ini SunShadows: the frame's casters (S_shadowUniforms). Each has a tile of the shadow map (slot 3), its
// depth along the light; a point takes a caster's shadow where its tile covers it and it is in the caster's
// volume (the engine's projected shadow's: from its start along the light, fading to nothing over its length).
#define MAX_SUN_CASTERS 64
BLOCK(ShadowUniforms, b2, space3)
{
    float4 sun;                 // x: casters, y: light-space z at the map's depth 0, z: the map's depth for a unit
                                // of it, w: the bias, in the map's depth
    float4 casterMap[MAX_SUN_CASTERS];  // light-space x, y to the map's texels: x * map.x + map.z, y * map.y + map.w
    float4 casterTile[MAX_SUN_CASTERS]; // where a point takes the caster's shadow: x0, y0, x1, y1 (texels)
    float4 casterFade[MAX_SUN_CASTERS]; // the volume's start (light-space z), 1 / its length, the intensity, the
                                        // facing limit (a surface facing away from the light more takes none)
};

#ifdef GLSL
uniform sampler2D texture0, texture1, texture2;
uniform sampler2D texture3;     // the scene's depth (soft particles), or the sun's shadow map (sun shadows)
uniform sampler2D texture4;     // an animated water texture's next frame (LS3DF.ini WaterFrameBlend)
#else
VK_SAMPLER(0) Texture2D texture0 : register(t0, space2);
VK_SAMPLER(0) SamplerState sampler0 : register(s0, space2);
VK_SAMPLER(1) Texture2D texture1 : register(t1, space2);
VK_SAMPLER(1) SamplerState sampler1 : register(s1, space2);
VK_SAMPLER(2) Texture2D texture2 : register(t2, space2);
VK_SAMPLER(2) SamplerState sampler2 : register(s2, space2);
VK_SAMPLER(3) Texture2D texture3 : register(t3, space2);       // the scene's depth (soft particles), or the sun's shadow map
VK_SAMPLER(3) SamplerState sampler3 : register(s3, space2);
VK_SAMPLER(4) Texture2D texture4 : register(t4, space2);       // an animated water texture's next frame
VK_SAMPLER(4) SamplerState sampler4 : register(s4, space2);
#endif

float4 Argument(int a, float4 diffuse, float4 current, float4 tex, float4 specular, float4 temp)
{
    float4 r;
    switch (a & 15) {
    case 0: r = diffuse; break;
    case 1: r = current; break;
    case 2: r = tex; break;
    case 3: r = textureFactor; break;
    case 4: r = specular; break;
    default: r = temp; break;
    }
    if ((a & 0x20) != 0)
        r = r.aaaa;
    if ((a & 0x10) != 0)
        r = 1.0 - r;
    return r;
}

float4 Operate(int op, float4 a1, float4 a2, float4 diffuse, float4 current, float4 tex)
{
    switch (op) {
    case 2: return a1;
    case 3: return a2;
    case 4: return a1 * a2;
    case 5: return a1 * a2 * 2.0;
    case 6: return a1 * a2 * 4.0;
    case 7: return a1 + a2;
    case 8: return a1 + a2 - 0.5;
    case 9: return (a1 + a2 - 0.5) * 2.0;
    case 10: return a1 - a2;
    case 11: return a1 + a2 - a1 * a2;
    case 12: return lerp(a2, a1, diffuse.a);
    case 13: return lerp(a2, a1, tex.a);
    case 14: return lerp(a2, a1, textureFactor.a);
    case 15: return a1 + a2 * (1.0 - tex.a);
    case 16: return lerp(a2, a1, current.a);
    case 18: return float4(a1.rgb + a1.a * a2.rgb, a1.a);
    case 19: return float4(a1.rgb * a2.rgb + a1.a, a1.a);
    case 20: return float4((1.0 - a1.a) * a2.rgb + a1.rgb, a1.a);
    case 21: return float4((1.0 - a1.rgb) * a2.rgb + a1.a, a1.a);
    case 24: {
        const float d = saturate(dot(a1.rgb - 0.5, a2.rgb - 0.5) * 4.0);
        return float4(d, d, d, d);
    }
    default: return current;
    }
}

bool AlphaPasses(float alpha, int func, int reference)
{
    const int a = int(floor(saturate(alpha) * 255.0 + 0.5));
    switch (func) {
    case 1: return false;
    case 2: return a < reference;
    case 3: return a == reference;
    case 4: return a <= reference;
    case 5: return a > reference;
    case 6: return a != reference;
    case 7: return a >= reference;
    default: return true;
    }
}

float4 Bilinear(int stage, float2 uv)
{
#ifdef GLSL
    if (stage == 0)
        return texture(texture0, uv);
    if (stage == 1)
        return texture(texture1, uv);
    return texture(texture2, uv);
#else
    if (stage == 0)
        return texture0.Sample(sampler0, uv);
    if (stage == 1)
        return texture1.Sample(sampler1, uv);
    return texture2.Sample(sampler2, uv);
#endif
}

// A stage's texture size (its first level), in texels.
float2 TextureSize(int stage)
{
#ifdef GLSL
    if (stage == 0)
        return vec2(textureSize(texture0, 0));
    if (stage == 1)
        return vec2(textureSize(texture1, 0));
    return vec2(textureSize(texture2, 0));
#else
    uint w, h;
    if (stage == 0)
        texture0.GetDimensions(w, h);
    else if (stage == 1)
        texture1.GetDimensions(w, h);
    else
        texture2.GetDimensions(w, h);
    return float2(float(w), float(h));
#endif
}

// The cubic B-spline filter (LS3DF.ini BicubicLightmaps) as four bilinear samples, each between the two
// texels whose weights it carries (GPU Gems 2, chapter 20). It reads a texel past the 2 x 2 bilinear
// footprint on each side, which the lightmap atlas leaves as a border of the patch's edge texels.
float4 Cubic(int stage, float2 uv)
{
    const float2 size = TextureSize(stage);
    const float2 p = uv * size - 0.5;
    const float2 f = frac(p);
    const float2 i = p - f;
    const float2 f2 = f * f;
    const float2 f3 = f2 * f;
    const float2 w0 = (1.0 - 3.0 * f + 3.0 * f2 - f3) / 6.0;
    const float2 w1 = (4.0 - 6.0 * f2 + 3.0 * f3) / 6.0;
    const float2 w2 = (1.0 + 3.0 * f + 3.0 * f2 - 3.0 * f3) / 6.0;
    const float2 w3 = f3 / 6.0;
    const float2 g0 = w0 + w1;
    const float2 g1 = w2 + w3;
    // (Texel centres are at + 0.5.)
    const float2 c0 = (i - 0.5 + w1 / g0) / size;
    const float2 c1 = (i + 1.5 + w3 / g1) / size;
    return g0.y * (g0.x * Bilinear(stage, float2(c0.x, c0.y)) + g1.x * Bilinear(stage, float2(c1.x, c0.y))) +
           g1.y * (g0.x * Bilinear(stage, float2(c0.x, c1.y)) + g1.x * Bilinear(stage, float2(c1.x, c1.y)));
}

float2 Projected(float4 t)
{
    return t.xy / (t.w != 0.0 ? t.w : 1.0);
}

float4 Sample(int stage, float4 t, float2 offset)
{
    const float2 uv = Projected(t) + offset;
    // (A uniform's choice: the samples stay in uniform control flow.)
    if ((coverage.y & (1 << stage)) != 0)
        return Cubic(stage, uv);
    return Bilinear(stage, uv);
}

// (LS3DF.ini WaterFrameBlend.) An animated water texture's next frame.
float4 NextFrame(float2 uv)
{
#ifdef GLSL
    return texture(texture4, uv);
#else
    return texture4.Sample(sampler4, uv);
#endif
}

// (LS3DF.ini WaterFrameBlend.) Where an animated water texture's frame is read, as its picture drifts towards the
// next frame's (none for another stage, or without the option), and where the next frame is read: from as far
// behind as is left to go.
float2 FrameShift(int stage)
{
    return waterFrame.z != 0.0 && int(waterFrame.y) == stage ? -waterFrame.x * waterDrift.xy : float2(0.0, 0.0);
}

float2 NextFrameShift()
{
    return (1.0 - waterFrame.x) * waterDrift.xy;
}

// The water texture where it is read, `offset` from the stage's coordinates: between its animation's frames if it
// fades between them (LS3DF.ini WaterFrameBlend).
float4 WaterSample(int stage, float4 t, float2 offset)
{
    const float4 frame = Sample(stage, t, offset + FrameShift(stage));
    if (waterFrame.z != 0.0 && int(waterFrame.y) == stage)
        return lerp(frame, NextFrame(Projected(t) + offset + NextFrameShift()), waterFrame.x);
    return frame;
}

// The opaque scene's window z at a pixel (its centre, as the position gives it); for a draw that takes sun shadows,
// the shadow map's depth at a texel. Depth is Direct3D's window z on every API, and its rows Direct3D's (OpenGL's
// vertex stage turns y over), so a texel is fetched alike.
float SceneDepth(float2 pixel)
{
#ifdef GLSL
    return texelFetch(texture3, ivec2(pixel), 0).r;
#else
    return texture3.Load(int3(int2(pixel), 0)).r;
#endif
}

// LS3DF.ini SoftParticles: how much of a particle's pixel is kept, from how far the scene behind it is (as
// distances from the camera, from window z through the scene's projection). 1 where it is clear of the scene.
float SoftFade(float4 position)
{
    const float sceneZ = soft.y / (SceneDepth(position.xy) - soft.x);
    const float particleZ = soft.y / (position.z - soft.x);
    return saturate((sceneZ - particleZ) * soft.z);
}

// LS3DF.ini LodFades: a pixel's place in an 8 x 8 ordered (Bayer) pattern, 0 - 1. Each 8 x 8 block holds every
// one of the 64 places once, spread evenly, so a share of them is a fine, even screen of the pixels.
float DitherPlace(float2 pixel)
{
    const int x = int(pixel.x) & 7;
    const int y = int(pixel.y) & 7;
    const int a = x ^ y;
    const int b = ((a & 1) << 5) | ((y & 1) << 4) | ((a & 2) << 2) | ((y & 2) << 1) | ((a & 4) >> 1) | ((y & 4) >> 2);
    return (float(b) + 0.5) / 64.0;
}

// LS3DF.ini SunShadows. The weight of texel `i` (0 - 3) of the four along an axis around a point (`f` its fraction
// past the second): a 3 x 3 box of bilinear samples, as one.
float ShadowWeight(int i, float f)
{
    return i == 0 ? 1.0 - f : (i == 3 ? f : 1.0);
}

// How much of the light reaches a point (camera space; `dx`, `dy` its change to the next pixels): each caster
// whose shadow the draw takes and whose volume holds the point darkens it by the share of its tile's texels
// around the point that are nearer the light, as much as the engine's projected shadow did there (its
// intensity, faded along the volume). A surface facing away from the light more than the caster's limit takes
// none, as the engine's projection left those faces out. Where shadows overlap (a soldier's in a vehicle's) the
// darkest one is taken, not each in turn: the engine's projected shadows, drawn one over another, darkened
// twice there.
float SunLight(float3 position, float3 dx, float3 dy)
{
    const float4 p = float4(position, 1.0);
    const float3 lp = float3(dot(p, shadowRows[0]), dot(p, shadowRows[1]), dot(p, shadowRows[2]));
    // The face's normal, turned to the camera (at the origin), against the light's direction (+z in its space).
    float3 n = cross(dx, dy);
    const float nn = dot(n, n);
    n = nn > 0.0 ? n * (1.0 / sqrt(nn)) : float3(0.0, 0.0, 0.0);
    if (dot(n, position) > 0.0)
        n = -n;
    const float away = dot(n, shadowRows[2].xyz);
    const float depth = (lp.z - sun.y) * sun.z - sun.w;
    float light = 1.0;
    const int count = int(sun.x);
    for (int k = 0; k < count; ++k) {
        const int word = k < 32 ? shadow.y : shadow.z;
        if (((word >> (k & 31)) & 1) == 0)
            continue;
        const float4 map = casterMap[k];
        const float4 tile = casterTile[k];
        const float2 uv = lp.xy * map.xy + map.zw;
        if (uv.x < tile.x || uv.y < tile.y || uv.x > tile.z || uv.y > tile.w)
            continue;
        const float4 fade = casterFade[k];
        const float along = (lp.z - fade.x) * fade.y;
        if (along < 0.0 || along > 1.0)
            continue;
        const float facing = saturate((fade.w - away) * 10.0 + 0.5);
        // (Texel centres are at whole coordinates: the casters were drawn pre-transformed, as Direct3D 9's.)
        const float2 base = floor(uv);
        const float2 f = uv - base;
        float covered = 0.0;
        for (int y = 0; y < 4; ++y) {
            for (int x = 0; x < 4; ++x) {
                const float d = SceneDepth(base + float2(float(x - 1), float(y - 1)));
                covered += d < depth ? ShadowWeight(x, f.x) * ShadowWeight(y, f.y) : 0.0;
            }
        }
        light = min(light, 1.0 - fade.z * (1.0 - along) * facing * (covered / 9.0));
    }
    return light;
}

float4 PSMain(VSOut i) SEM(SV_Target)
{
    // (Outside any branch: a derivative needs its neighbours.)
    const float3 positionDx = ddx(i.litPosition.xyz);
    const float3 positionDy = ddy(i.litPosition.xyz);
    float4 diffuse = i.diffuse;
    float3 litSpecular = i.specular.rgb;
    if (coverage.w != 0) {
        // Per-pixel lighting (LS3DF.ini): the normal as the vertices had it, its length kept (Direct3D lights a
        // normal that is not unit length as it is), its direction between theirs.
        const float3 between = i.litNormal.xyz;
        const float3 n = dot(between, between) > 0.0 ? normalize(between) * i.litNormal.w : float3(0, 0, 0);
        float4 lit;
        Light(i.litPosition.xyz, n, i.diffuse, float4(i.specular.rgb, i.litPosition.w), diffuse, lit);
        litSpecular = lit.rgb;
    }
    const float4 specular = float4(litSpecular, 1);
    float4 current = diffuse;
    const float4 temp = float4(0, 0, 0, 0);
    float2 bump = float2(0, 0);
    float4 tc[STAGES];
    tc[0] = i.tex0;
    tc[1] = i.tex1;
    tc[2] = i.tex2;
    // Still water that moves (LS3DF.ini WaterMotion): where its texture is read, shifted by its drift and by the
    // brightness changes of the larger layer drifting across.
    const int ws = waterFlags.x;
    const float3 luma = float3(0.299, 0.587, 0.114);
    float2 waterShift = float2(0.0, 0.0);
    if (waterFlags.z != 0) {
        const float2 texel = 1.0 / max(TextureSize(ws), float2(1.0, 1.0));
        const float2 b = Projected(tc[ws]) * waterWave.x + waterMotion.zw;
        const float b0 = dot(Bilinear(ws, b).rgb, luma);
        const float bu = dot(Bilinear(ws, b + float2(2.0 * texel.x, 0.0)).rgb, luma);
        const float bv = dot(Bilinear(ws, b + float2(0.0, 2.0 * texel.y)).rgb, luma);
        waterShift = waterMotion.xy + float2(bu - b0, bv - b0) * waterWave.y;
    }
    // An animated water texture that fades between its frames (LS3DF.ini WaterFrameBlend): the next frame where
    // its stage reads, as far in as the animation has gone. (A uniform branch: the samples keep their derivatives.)
    const int fs = int(waterFrame.y);
    float4 nextFrame = float4(0.0, 0.0, 0.0, 0.0);
    if (waterFrame.z != 0.0)
        nextFrame = NextFrame(Projected(tc[fs]) + (fs == ws ? waterShift : float2(0.0, 0.0)) + NextFrameShift());
    // Every stage's texture is sampled outside any branch: a sample in divergent control flow has no
    // reliable derivatives, and Vulkan's drivers then pick the smallest mip level. (An unbound stage
    // samples white.)
    bool on = true;
    UNROLL for (int s = 0; s < STAGES; ++s) {
        const int4 c = colorStage[s];
        const int4 a = alphaStage[s];
        float4 tex = Sample(s, tc[s], bump + (s == ws ? waterShift : float2(0.0, 0.0)) + FrameShift(s));
        if (waterFrame.z != 0.0 && s == fs)
            tex = lerp(tex, nextFrame, waterFrame.x);
        // DISABLE ends the stages; so does a stage that reads a texture it does not have (Direct3D's
        // drivers treat it as disabled).
        const bool readsTexture = (c.y & 15) == 2 || (c.z & 15) == 2 || (a.x != 1 && ((a.y & 15) == 2 || (a.z & 15) == 2));
        on = on && c.x != 1 && !(c.w == 0 && readsTexture);
        const bool bumpStage = on && (c.x == 22 || c.x == 23);
        if (on && !bumpStage) {
            const float4 colour = Operate(c.x, Argument(c.y, diffuse, current, tex, specular, temp),
                                          Argument(c.z, diffuse, current, tex, specular, temp), diffuse, current, tex);
            float alpha = current.a;
            if (a.x != 1) {
                const float4 r = Operate(a.x, Argument(a.y, diffuse, current, tex, specular, temp),
                                         Argument(a.z, diffuse, current, tex, specular, temp), diffuse, current, tex);
                alpha = r.a;
            }
            current = saturate(float4(colour.rgb, alpha));
        }
        // BUMPENVMAP: the next stage's coordinates move by the matrix times this texel's (du, dv).
        const float4 m = bumpMatrix[s];
        bump = bumpStage ? float2(m.x * tex.x + m.z * tex.y, m.y * tex.x + m.w * tex.y) : float2(0, 0);
    }
    if (pixelFlags.y != 0)
        current.rgb = saturate(current.rgb + litSpecular);
    // Alpha to coverage (LS3DF.ini): the alpha becomes how much of this pixel is on the passing side of
    // the reference, so the edge is one pixel wide at any distance, and the samples cover that much. What
    // is wholly on the failing side still goes.
    const float alphaWidth = fwidth(current.a);
    if (coverage.x != 0) {
        current.a = saturate((current.a - float(pixelFlags.w) / 255.0) / max(alphaWidth, 0.0001) + 0.5);
        if (current.a <= 0.0)
            discard;
    } else if (pixelFlags.z != 0 && !AlphaPasses(current.a, pixelFlags.z, pixelFlags.w)) {
        discard;
    }
    // A level of detail cross-fading with the next (LS3DF.ini LodFades): only its share of the pattern; the other
    // level keeps the rest.
    if (dither.z != 0.0) {
        const float place = DitherPlace(i.position.xy);
        if (place < dither.x || place >= dither.y)
            discard;
    }
    // Sun shadows (LS3DF.ini): darkened before the fog, as the engine's shadow, drawn over the fogged picture with
    // its colour fogged, darkened it.
    float sunLit = 1.0;
    if (shadow.x != 0) {
        sunLit = SunLight(i.litPosition.xyz, positionDx, positionDy);
        current.rgb *= sunLit;
    }
    // The water texture's brightness changes over 2 texels, where it is read: its ripples, its waves.
    float2 waterChange = float2(0.0, 0.0);
    if (water.x > 0.0 || waterFlags.w != 0) {
        const float2 texel = 1.0 / max(TextureSize(ws), float2(1.0, 1.0));
        const float l0 = dot(WaterSample(ws, tc[ws], waterShift).rgb, luma);
        const float lu = dot(WaterSample(ws, tc[ws], waterShift + float2(2.0 * texel.x, 0.0)).rgb, luma);
        const float lv = dot(WaterSample(ws, tc[ws], waterShift + float2(0.0, 2.0 * texel.y)).rgb, luma);
        waterChange = float2(lu - l0, lv - l0);
    }
    // The sun's glint on still water (LS3DF.ini WaterGlint): the waves' slope from the texture's brightness (its
    // directions in camera space from how the texture coordinates change across the pixel), a sharp highlight of
    // the sun where they face halfway between it and the eye, as much as Fresnel's law has water reflect there;
    // none in the sun's shadows. Before the fog.
    if (waterFlags.w != 0) {
        const float2 uv = Projected(tc[ws]);
        const float2 uvDx = ddx(uv);
        const float2 uvDy = ddy(uv);
        const float3 up = waterUp.xyz;
        const float3 acrossDy = cross(positionDy, up);
        const float3 acrossDx = cross(up, positionDx);
        const float det = dot(positionDx, acrossDy);
        float3 slope = float3(0.0, 0.0, 0.0);
        if (abs(det) > 1e-12) {
            const float3 alongU = (acrossDy * uvDx.x + acrossDx * uvDy.x) / det;
            const float3 alongV = (acrossDy * uvDx.y + acrossDx * uvDy.y) / det;
            const float2 texel = 1.0 / max(TextureSize(ws), float2(1.0, 1.0));
            const float2 perUnit = waterChange / (2.0 * texel);
            slope = waterWave.z * (perUnit.x * alongU + perUnit.y * alongV);
        }
        const float3 n = normalize(up - slope);
        const float3 eye = normalize(-i.litPosition.xyz);
        const float3 halfway = normalize(waterSun.xyz + eye);
        const float facing = saturate(dot(n, halfway));
        const float f = 0.02 + 0.98 * pow(1.0 - saturate(dot(halfway, eye)), 5.0);
        const float glint = pow(facing, waterWave.w) * f * saturate(dot(n, waterSun.xyz) * 4.0);
        current.rgb = saturate(current.rgb + waterSunColor.rgb * (glint * waterSun.w * sunLit));
    }
    if (pixelFlags.x != 0)
        current.rgb = lerp(fogColor.rgb, current.rgb, saturate(i.specular.a));
    // Water (LS3DF.ini WaterReflections): the scene mirrored in its plane, as much as Fresnel's law has water (an
    // index of 1.33: 2 % seen from straight above) reflect at this angle, the most the option's. Its ripples: where
    // its texture brightens and darkens, the reflection is read that much aside (less the farther it is). On
    // see-through water what it reflects covers what is behind it too, as alpha.
    if (water.x > 0.0) {
        const float2 ripple = waterChange * (water.w / max(i.litPosition.z, 1.0));
        const float3 reflected = Bilinear(2, i.position.xy * water.yz + ripple).rgb;
        const float facing = saturate(abs(dot(waterPlane.xyz, normalize(-i.litPosition.xyz))));
        const float f = (0.02 + 0.98 * pow(1.0 - facing, 5.0)) * water.x;
        if (waterFlags.y != 0) {
            const float a = current.a + f - current.a * f;
            current.rgb = a > 0.0 ? (current.rgb * (current.a * (1.0 - f)) + reflected * f) / a : current.rgb;
            current.a = a;
        } else {
            current.rgb = lerp(current.rgb, reflected, f);
        }
    }
    // Soft particles (LS3DF.ini): faded as their blend takes it, so what is behind shows as it would with less.
    if (coverage.z != 0) {
        const float f = SoftFade(i.position);
        if (coverage.z == 1)
            current.a *= f;
        else if (coverage.z == 2)
            current *= f;
        else if (coverage.z == 3)
            current.rgb = lerp(float3(1.0, 1.0, 1.0), current.rgb, f);
        else
            current.rgb = lerp(float3(0.5, 0.5, 0.5), current.rgb, f);
    }
    return current;
}
#endif

// ---- OpenGL's entry points

#if defined(GLSL) && defined(VERTEX_STAGE)
layout(location = 0) in vec4 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec4 inDiffuse;
layout(location = 3) in vec4 inSpecular;
layout(location = 4) in vec4 inTex0;
layout(location = 5) in vec4 inTex1;
out vec4 vDiffuse, vSpecular, vTex0, vTex1, vTex2, vLitPosition, vLitNormal;
void main()
{
    VSIn v;
    v.position = inPosition;
    v.normal = inNormal;
    v.diffuse = inDiffuse;
    v.specular = inSpecular;
    v.tex0 = inTex0;
    v.tex1 = inTex1;
    VSOut o = VSMain(v);
    // OpenGL's clip depth is -w to w, Direct3D's 0 to w. And y turned over: OpenGL's window y runs up,
    // so this draws the back buffer with its row 0 first, as Direct3D's. An edge exactly on a pixel
    // centre (a pre-transformed quad's often is) then falls as by Direct3D's top-left rule.
    gl_Position = vec4(o.position.x, -o.position.y, 2.0 * o.position.z - o.position.w, o.position.w);
    vDiffuse = o.diffuse;
    vSpecular = o.specular;
    vTex0 = o.tex0;
    vTex1 = o.tex1;
    vTex2 = o.tex2;
    vLitPosition = o.litPosition;
    vLitNormal = o.litNormal;
}
#endif

#if defined(GLSL) && defined(PIXEL_STAGE)
in vec4 vDiffuse, vSpecular, vTex0, vTex1, vTex2, vLitPosition, vLitNormal;
layout(location = 0) out vec4 outColour;
void main()
{
    VSOut i;
    i.position = gl_FragCoord;
    i.diffuse = vDiffuse;
    i.specular = vSpecular;
    i.tex0 = vTex0;
    i.tex1 = vTex1;
    i.tex2 = vTex2;
    i.litPosition = vLitPosition;
    i.litNormal = vLitNormal;
    outColour = PSMain(i);
}
#endif
