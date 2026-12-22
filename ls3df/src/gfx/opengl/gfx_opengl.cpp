// The OpenGL 3.3 renderer of the fixed-function render device (gfx/fixed/fixed_device.h), for GPUs and
// drivers without Direct3D 12, Vulkan or Metal. Chosen with LS3DF.ini [Render] OpenGL=1 (gfx/gfx.cpp);
// SDL3 makes the core-profile context and finds the functions at run time.
//
// The shaders are the same source as SDL_GPU's (sdlgpu/shaders/fixed_function.hlsl), compiled by the
// driver. Where OpenGL differs from Direct3D:
// - The shader moves clip depth to OpenGL's -w to w and turns y over. The back buffer (a framebuffer
//   object of the device's size) therefore has Direct3D's rows: row 0 is the picture's top, viewports
//   and scissors are as Direct3D gives them, a read-back's rows are in order, and rasterising ties
//   fall as Direct3D's do. Turned over, Direct3D's clockwise front faces are counter-clockwise.
// - Present scales the back buffer into the window, turning it back over.
// With multisampling a frame draws into a second framebuffer of renderbuffers, kept from run to run, and
// each run ends by resolving it into the back buffer. With ambient occlusion the frame's scene first draws
// its depth alone into a depth texture (a multisampled one cannot be read; soft particles read it too, on unit 3,
// so it is made and drawn for them alone as well, and so does see-through water's shore), and the occlusion's passes
// come after the scene. With LS3DF.ini WaterReflections the scene is first drawn mirrored in the water's plane into
// a framebuffer of half the size, whose colour the water's draws read (unit 2).
// Every call is on the render thread: the device only reaches a renderer from there.
#include "gfx/opengl/opengl_device.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "platform/win_types.h"
#if LS3D_POSIX && defined(_WIN32) && !defined(APIENTRY)
#define APIENTRY    // (a LS3D_FORCE_POSIX check on Windows: SDL_opengl.h would include windows.h)
#endif
#include <SDL3/SDL_opengl.h>

#include "core/enhance.h"
#include "diag/events.h"
#include "gfx/fixed/fixed_device.h"
#include "gfx/gpu_report.h"
#include "platform/sdl3/sdl3_api.h"
#include "sdlgpu_shaders.h"

#ifndef GL_COMPRESSED_RGBA_S3TC_DXT1_EXT
#define GL_COMPRESSED_RGBA_S3TC_DXT1_EXT 0x83F1
#define GL_COMPRESSED_RGBA_S3TC_DXT3_EXT 0x83F2
#define GL_COMPRESSED_RGBA_S3TC_DXT5_EXT 0x83F3
#endif
#ifndef GL_TEXTURE_MAX_ANISOTROPY
#define GL_TEXTURE_MAX_ANISOTROPY 0x84FE
#endif

namespace ls3d::gfx {

namespace {

using namespace fixed;
using sdl3::api;

// The texture unit of an animated water texture's next frame (LS3DF.ini WaterFrameBlend; the stages, then the scene's
// depth or the sun's shadow map, come first).
constexpr GLuint kNextFrameUnit = 4;

// OpenGL 1.1's functions (declared by the header, found at run time like the rest).
#define LS3D_GL_11(X)                                                                                        \
    X(glEnable) X(glDisable) X(glClear) X(glClearColor) X(glClearDepth) X(glViewport) X(glScissor)           \
    X(glDepthMask) X(glDepthFunc) X(glDepthRange) X(glColorMask) X(glBlendFunc) X(glCullFace) X(glFrontFace) \
    X(glPolygonMode) X(glPolygonOffset) X(glPixelStorei) X(glReadPixels) X(glReadBuffer) X(glGenTextures)    \
    X(glDeleteTextures) X(glBindTexture) X(glTexImage2D) X(glTexParameteri) X(glDrawArrays) X(glDrawElements) \
    X(glGetIntegerv) X(glGetString) X(glFinish) X(glDrawBuffer)

#define LS3D_GL_LATER(X)                                                                                     \
    X(PFNGLACTIVETEXTUREPROC, glActiveTexture)                                                               \
    X(PFNGLCOMPRESSEDTEXIMAGE2DPROC, glCompressedTexImage2D)                                                 \
    X(PFNGLGENBUFFERSPROC, glGenBuffers)                                                                     \
    X(PFNGLDELETEBUFFERSPROC, glDeleteBuffers)                                                               \
    X(PFNGLBINDBUFFERPROC, glBindBuffer)                                                                     \
    X(PFNGLBUFFERDATAPROC, glBufferData)                                                                     \
    X(PFNGLBINDBUFFERRANGEPROC, glBindBufferRange)                                                           \
    X(PFNGLGENVERTEXARRAYSPROC, glGenVertexArrays)                                                           \
    X(PFNGLDELETEVERTEXARRAYSPROC, glDeleteVertexArrays)                                                     \
    X(PFNGLBINDVERTEXARRAYPROC, glBindVertexArray)                                                           \
    X(PFNGLENABLEVERTEXATTRIBARRAYPROC, glEnableVertexAttribArray)                                           \
    X(PFNGLDISABLEVERTEXATTRIBARRAYPROC, glDisableVertexAttribArray)                                         \
    X(PFNGLVERTEXATTRIBPOINTERPROC, glVertexAttribPointer)                                                   \
    X(PFNGLVERTEXATTRIB4FPROC, glVertexAttrib4f)                                                             \
    X(PFNGLCREATESHADERPROC, glCreateShader)                                                                 \
    X(PFNGLDELETESHADERPROC, glDeleteShader)                                                                 \
    X(PFNGLSHADERSOURCEPROC, glShaderSource)                                                                 \
    X(PFNGLCOMPILESHADERPROC, glCompileShader)                                                               \
    X(PFNGLGETSHADERIVPROC, glGetShaderiv)                                                                   \
    X(PFNGLGETSHADERINFOLOGPROC, glGetShaderInfoLog)                                                         \
    X(PFNGLCREATEPROGRAMPROC, glCreateProgram)                                                               \
    X(PFNGLDELETEPROGRAMPROC, glDeleteProgram)                                                               \
    X(PFNGLATTACHSHADERPROC, glAttachShader)                                                                 \
    X(PFNGLLINKPROGRAMPROC, glLinkProgram)                                                                   \
    X(PFNGLGETPROGRAMIVPROC, glGetProgramiv)                                                                 \
    X(PFNGLGETPROGRAMINFOLOGPROC, glGetProgramInfoLog)                                                       \
    X(PFNGLUSEPROGRAMPROC, glUseProgram)                                                                     \
    X(PFNGLGETUNIFORMLOCATIONPROC, glGetUniformLocation)                                                     \
    X(PFNGLUNIFORM1IPROC, glUniform1i)                                                                       \
    X(PFNGLGETUNIFORMBLOCKINDEXPROC, glGetUniformBlockIndex)                                                 \
    X(PFNGLUNIFORMBLOCKBINDINGPROC, glUniformBlockBinding)                                                   \
    X(PFNGLGENFRAMEBUFFERSPROC, glGenFramebuffers)                                                           \
    X(PFNGLDELETEFRAMEBUFFERSPROC, glDeleteFramebuffers)                                                     \
    X(PFNGLBINDFRAMEBUFFERPROC, glBindFramebuffer)                                                           \
    X(PFNGLFRAMEBUFFERTEXTURE2DPROC, glFramebufferTexture2D)                                                 \
    X(PFNGLFRAMEBUFFERRENDERBUFFERPROC, glFramebufferRenderbuffer)                                           \
    X(PFNGLCHECKFRAMEBUFFERSTATUSPROC, glCheckFramebufferStatus)                                             \
    X(PFNGLGENRENDERBUFFERSPROC, glGenRenderbuffers)                                                         \
    X(PFNGLDELETERENDERBUFFERSPROC, glDeleteRenderbuffers)                                                   \
    X(PFNGLBINDRENDERBUFFERPROC, glBindRenderbuffer)                                                         \
    X(PFNGLRENDERBUFFERSTORAGEPROC, glRenderbufferStorage)                                                   \
    X(PFNGLRENDERBUFFERSTORAGEMULTISAMPLEPROC, glRenderbufferStorageMultisample)                             \
    X(PFNGLBLITFRAMEBUFFERPROC, glBlitFramebuffer)                                                           \
    X(PFNGLGENSAMPLERSPROC, glGenSamplers)                                                                   \
    X(PFNGLDELETESAMPLERSPROC, glDeleteSamplers)                                                             \
    X(PFNGLBINDSAMPLERPROC, glBindSampler)                                                                   \
    X(PFNGLSAMPLERPARAMETERIPROC, glSamplerParameteri)                                                       \
    X(PFNGLSAMPLERPARAMETERFPROC, glSamplerParameterf)                                                       \
    X(PFNGLGETSTRINGIPROC, glGetStringi)

struct S_gl {
#define LS3D_GL_MEMBER(name) decltype(&::name) name;
    LS3D_GL_11(LS3D_GL_MEMBER)
#undef LS3D_GL_MEMBER
#define LS3D_GL_MEMBER(type, name) type name;
    LS3D_GL_LATER(LS3D_GL_MEMBER)
#undef LS3D_GL_MEMBER
    PFNGLDEBUGMESSAGECALLBACKPROC glDebugMessageCallback;   // (4.3: only for SDLGPUDebug, when there)
    // (3.3's timer queries, for the diagnostic GPU times only: none, and there are none.)
    PFNGLGENQUERIESPROC glGenQueries;
    PFNGLDELETEQUERIESPROC glDeleteQueries;
    PFNGLQUERYCOUNTERPROC glQueryCounter;
    PFNGLGETQUERYOBJECTIVPROC glGetQueryObjectiv;
    PFNGLGETQUERYOBJECTUI64VPROC glGetQueryObjectui64v;
    PFNGLGETINTEGER64VPROC glGetInteger64v;
    // (LS3DF.ini OpenGLStreaming: 3.0's mapping and 3.2's fences; none, and the buffers are made anew a frame.)
    PFNGLMAPBUFFERRANGEPROC glMapBufferRange;
    PFNGLUNMAPBUFFERPROC glUnmapBuffer;
    PFNGLBUFFERSUBDATAPROC glBufferSubData;
    PFNGLFENCESYNCPROC glFenceSync;
    PFNGLCLIENTWAITSYNCPROC glClientWaitSync;
    PFNGLDELETESYNCPROC glDeleteSync;
} gl;

GLuint Id(const void *handle) { return static_cast<GLuint>(reinterpret_cast<uintptr_t>(handle)); }
void *Handle(GLuint id) { return reinterpret_cast<void *>(static_cast<uintptr_t>(id)); }

GLenum BlendFactor(uint8_t d3d)
{
    switch (d3d) {
    case D3DBLEND_ZERO: return GL_ZERO;
    case D3DBLEND_ONE: return GL_ONE;
    case D3DBLEND_SRCCOLOR: return GL_SRC_COLOR;
    case D3DBLEND_INVSRCCOLOR: return GL_ONE_MINUS_SRC_COLOR;
    case D3DBLEND_SRCALPHA: return GL_SRC_ALPHA;
    case D3DBLEND_INVSRCALPHA: return GL_ONE_MINUS_SRC_ALPHA;
    case D3DBLEND_DESTALPHA: return GL_DST_ALPHA;
    case D3DBLEND_INVDESTALPHA: return GL_ONE_MINUS_DST_ALPHA;
    case D3DBLEND_DESTCOLOR: return GL_DST_COLOR;
    case D3DBLEND_INVDESTCOLOR: return GL_ONE_MINUS_DST_COLOR;
    case D3DBLEND_SRCALPHASAT: return GL_SRC_ALPHA_SATURATE;
    default: return GL_ONE;
    }
}

GLenum Primitive(uint8_t d3d)
{
    switch (d3d) {
    case D3DPT_POINTLIST: return GL_POINTS;
    case D3DPT_LINELIST: return GL_LINES;
    case D3DPT_LINESTRIP: return GL_LINE_STRIP;
    case D3DPT_TRIANGLESTRIP: return GL_TRIANGLE_STRIP;
    default: return GL_TRIANGLES;
    }
}

GLint Address(uint8_t d3d)
{
    switch (d3d) {
    case D3DTADDRESS_MIRROR: return GL_MIRRORED_REPEAT;
    case D3DTADDRESS_CLAMP:
    case D3DTADDRESS_BORDER:
    case D3DTADDRESS_MIRRORONCE: return GL_CLAMP_TO_EDGE;
    default: return GL_REPEAT;
    }
}

void APIENTRY DebugMessage(GLenum, GLenum type, GLuint, GLenum, GLsizei, const GLchar *message, const void *)
{
    if (type == GL_DEBUG_TYPE_ERROR)
        Trace("OpenGL error: %s", message);
}

class RendererOpenGL final : public Renderer {
public:
    bool MakeDevice(HWND hwnd) override
    {
        window = static_cast<SDL_Window *>(EngineWindow(hwnd, true, &ownWindow));
        if (!window) {
            EnhancementLog("LS3DF.ini OpenGL: no SDL window for the engine's (%s)", api.SDL_GetError());
            GpuCrumb("OpenGL: no SDL window: %s", api.SDL_GetError());
            return false;
        }
        api.SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        api.SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        api.SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        api.SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, Enhancements().sdlGpuDebug ? SDL_GL_CONTEXT_DEBUG_FLAG : 0);
        context = api.SDL_GL_CreateContext(window);
        if (!context) {
            EnhancementLog("LS3DF.ini OpenGL: no OpenGL 3.3 context (%s)", api.SDL_GetError());
            GpuCrumb("OpenGL: no 3.3 context: %s", api.SDL_GetError());
            ReleaseDevice();
            return false;
        }
        bool found = true;
#define LS3D_GL_LOAD(name) \
        found &= (gl.name = reinterpret_cast<decltype(gl.name)>(api.SDL_GL_GetProcAddress(#name))) != nullptr;
        LS3D_GL_11(LS3D_GL_LOAD)
#undef LS3D_GL_LOAD
#define LS3D_GL_LOAD(type, name) \
        found &= (gl.name = reinterpret_cast<type>(api.SDL_GL_GetProcAddress(#name))) != nullptr;
        LS3D_GL_LATER(LS3D_GL_LOAD)
#undef LS3D_GL_LOAD
        if (!found) {
            EnhancementLog("LS3DF.ini OpenGL: the driver lacks OpenGL 3.3's functions");
            GpuCrumb("OpenGL: the driver lacks OpenGL 3.3's functions");
            ReleaseDevice();
            return false;
        }
        gl.glDebugMessageCallback = reinterpret_cast<PFNGLDEBUGMESSAGECALLBACKPROC>(api.SDL_GL_GetProcAddress("glDebugMessageCallback"));
        gl.glGenQueries = reinterpret_cast<PFNGLGENQUERIESPROC>(api.SDL_GL_GetProcAddress("glGenQueries"));
        gl.glDeleteQueries = reinterpret_cast<PFNGLDELETEQUERIESPROC>(api.SDL_GL_GetProcAddress("glDeleteQueries"));
        gl.glQueryCounter = reinterpret_cast<PFNGLQUERYCOUNTERPROC>(api.SDL_GL_GetProcAddress("glQueryCounter"));
        gl.glGetQueryObjectiv = reinterpret_cast<PFNGLGETQUERYOBJECTIVPROC>(api.SDL_GL_GetProcAddress("glGetQueryObjectiv"));
        gl.glGetQueryObjectui64v = reinterpret_cast<PFNGLGETQUERYOBJECTUI64VPROC>(api.SDL_GL_GetProcAddress("glGetQueryObjectui64v"));
        gl.glGetInteger64v = reinterpret_cast<PFNGLGETINTEGER64VPROC>(api.SDL_GL_GetProcAddress("glGetInteger64v"));
        gl.glMapBufferRange = reinterpret_cast<PFNGLMAPBUFFERRANGEPROC>(api.SDL_GL_GetProcAddress("glMapBufferRange"));
        gl.glUnmapBuffer = reinterpret_cast<PFNGLUNMAPBUFFERPROC>(api.SDL_GL_GetProcAddress("glUnmapBuffer"));
        gl.glBufferSubData = reinterpret_cast<PFNGLBUFFERSUBDATAPROC>(api.SDL_GL_GetProcAddress("glBufferSubData"));
        gl.glFenceSync = reinterpret_cast<PFNGLFENCESYNCPROC>(api.SDL_GL_GetProcAddress("glFenceSync"));
        gl.glClientWaitSync = reinterpret_cast<PFNGLCLIENTWAITSYNCPROC>(api.SDL_GL_GetProcAddress("glClientWaitSync"));
        gl.glDeleteSync = reinterpret_cast<PFNGLDELETESYNCPROC>(api.SDL_GL_GetProcAddress("glDeleteSync"));
        streaming = Enhancements().openGlStreaming && gl.glMapBufferRange && gl.glUnmapBuffer && gl.glBufferSubData &&
                    gl.glFenceSync && gl.glClientWaitSync && gl.glDeleteSync;
        if (Enhancements().openGlStreaming)
            EnhancementLog(streaming ? "LS3DF.ini OpenGLStreaming: each frame's vertices, indices and uniforms through fixed, fenced buffers"
                                     : "LS3DF.ini OpenGLStreaming: the driver lacks glMapBufferRange or fences, buffers made anew a frame");
        if (Enhancements().sdlGpuDebug && gl.glDebugMessageCallback) {
            gl.glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
            gl.glDebugMessageCallback(DebugMessage, nullptr);
        }
        // The extensions used.
        GLint extensions = 0;
        gl.glGetIntegerv(GL_NUM_EXTENSIONS, &extensions);
        for (GLint i = 0; i < extensions; ++i) {
            const char *name = reinterpret_cast<const char *>(gl.glGetStringi(GL_EXTENSIONS, static_cast<GLuint>(i)));
            if (!std::strcmp(name, "GL_EXT_texture_compression_s3tc"))
                s3tc = true;
            else if (!std::strcmp(name, "GL_EXT_texture_filter_anisotropic") || !std::strcmp(name, "GL_ARB_texture_filter_anisotropic"))
                anisotropic = true;
        }
        if (!MakeProgram()) {
            ReleaseDevice();
            return false;
        }
        presentProgram = LinkProgram(kPresentSource);
        if (!presentProgram) {
            ReleaseDevice();
            return false;
        }
        gl.glUniform1i(gl.glGetUniformLocation(presentProgram, "picture"), 0);
        gl.glUniform1i(gl.glGetUniformLocation(presentProgram, "ramp"), 1);
        gl.glGenTextures(1, &rampTexture);
        gl.glBindTexture(GL_TEXTURE_2D, rampTexture);
        gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
        gl.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 256, 1, 0, GL_BGRA, GL_UNSIGNED_BYTE, nullptr);
        gl.glGenSamplers(1, &presentSampler);
        gl.glSamplerParameteri(presentSampler, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        gl.glSamplerParameteri(presentSampler, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        gl.glSamplerParameteri(presentSampler, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl.glSamplerParameteri(presentSampler, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        rampLoaded = false;
        if (Enhancements().occlusion) {
            const char *const passes[3] = {"#define OCCLUSION_PASS 0\n", "#define OCCLUSION_PASS 1\n", "#define OCCLUSION_PASS 2\n"};
            for (int i = 0; i < 3; ++i) {
                occlusionPrograms[i] = LinkProgram(kOcclusionSource, passes[i]);
                if (!occlusionPrograms[i])
                    continue;
                gl.glUniformBlockBinding(occlusionPrograms[i], gl.glGetUniformBlockIndex(occlusionPrograms[i], "OcclusionUniforms"), 2);
                gl.glUniform1i(gl.glGetUniformLocation(occlusionPrograms[i], "depthTexture"), 0);
                gl.glUniform1i(gl.glGetUniformLocation(occlusionPrograms[i], "occlusionTexture"), 1);
            }
            gl.glGenBuffers(1, &occlusionBuffer);
        }
        // LS3DF.ini RenderScale, Sharpening: what resamples the scene into the back buffer (its block at binding 2,
        // the occlusion's, bound as it draws).
        if (SceneScaleWanted()) {
            resampleProgram = LinkProgram(kResampleSource);
            if (resampleProgram) {
                gl.glUniformBlockBinding(resampleProgram, gl.glGetUniformBlockIndex(resampleProgram, "ResampleUniforms"), 2);
                gl.glUniform1i(gl.glGetUniformLocation(resampleProgram, "scene"), 0);
                gl.glUniform1i(gl.glGetUniformLocation(resampleProgram, "bloom"), 1);
                gl.glGenBuffers(1, &resampleBuffer);
            } else {
                EnhancementLog("LS3DF.ini RenderScale, Sharpening, Bloom, ToneCurve: the shaders do not compile, drawing without");
            }
        }
        // LS3DF.ini Bloom: its passes down and up (their block at binding 2 too, in the resampling's buffer).
        if (BloomWanted()) {
            const char *const passes[2] = {"#define BLOOM_PASS 0\n", "#define BLOOM_PASS 1\n"};
            for (int i = 0; i < 2; ++i) {
                bloomPrograms[i] = LinkProgram(kBloomSource, passes[i]);
                if (!bloomPrograms[i]) {
                    EnhancementLog("LS3DF.ini Bloom: the shaders do not compile, drawing without");
                    continue;
                }
                gl.glUniformBlockBinding(bloomPrograms[i], gl.glGetUniformBlockIndex(bloomPrograms[i], "BloomUniforms"), 2);
                gl.glUniform1i(gl.glGetUniformLocation(bloomPrograms[i], "picture"), 0);
            }
        }
        if (Enhancements().occlusion || Enhancements().softParticles || Enhancements().sunShadows || Enhancements().waterShoreline) {
            gl.glGenSamplers(1, &nearestSampler);
            gl.glSamplerParameteri(nearestSampler, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            gl.glSamplerParameteri(nearestSampler, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            gl.glSamplerParameteri(nearestSampler, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            gl.glSamplerParameteri(nearestSampler, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
        // The sun's shadow map (LS3DF.ini SunShadows): a depth texture, a tile for each caster, and what it is drawn
        // into; the casters' volumes for the draws that read it (a block of its own, written every frame).
        gl.glGenBuffers(1, &shadowBuffer);
        if (Enhancements().sunShadows) {
            gl.glActiveTexture(GL_TEXTURE0);
            gl.glGenTextures(1, &sunMapTexture);
            gl.glBindTexture(GL_TEXTURE_2D, sunMapTexture);
            gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
            gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            gl.glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT32F, kSunMapSize, kSunMapSize, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
            gl.glGenFramebuffers(1, &sunMapFramebuffer);
            gl.glBindFramebuffer(GL_FRAMEBUFFER, sunMapFramebuffer);
            gl.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, sunMapTexture, 0);
            gl.glDrawBuffer(GL_NONE);
            gl.glReadBuffer(GL_NONE);
            sunMap = gl.glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
            gl.glBindFramebuffer(GL_FRAMEBUFFER, 0);
            if (!sunMap) {
                EnhancementLog("LS3DF.ini SunShadows: the shadow map cannot be made, drawing without");
                ReleaseSunMap();
            }
        }
        gl.glGenVertexArrays(1, &vao);
        gl.glBindVertexArray(vao);
        gl.glGenBuffers(1, &vertexBuffer);
        gl.glGenBuffers(1, &indexBuffer);
        gl.glGenBuffers(1, &uniformBuffer);
        gl.glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer);
        gl.glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
        gl.glBindBuffer(GL_UNIFORM_BUFFER, uniformBuffer);
        gl.glGetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &uniformAlignment);
        if (streaming) {
            // (Made now, while the game starts: made the first time a frame needed it, mid-mission, a region of
            // 10 - 16 MB cost a frame 230 - 300 ms in the game. These hold the busiest scenes seen, 15.6 MB.)
            StreamReserve(0, GL_ARRAY_BUFFER, vertexBuffer, kStreamReserve[0]);
            StreamReserve(1, GL_ELEMENT_ARRAY_BUFFER, indexBuffer, kStreamReserve[1]);
            StreamReserve(2, GL_UNIFORM_BUFFER, uniformBuffer, kStreamReserve[2]);
        }
        // The vertex inputs a format lacks: normal 0, diffuse white, specular 0, coordinates 0.
        gl.glVertexAttrib4f(1, 0, 0, 0, 1);
        gl.glVertexAttrib4f(2, 1, 1, 1, 1);
        gl.glVertexAttrib4f(3, 0, 0, 0, 0);
        gl.glVertexAttrib4f(4, 0, 0, 0, 1);
        gl.glVertexAttrib4f(5, 0, 0, 0, 1);
        // A stage without a texture reads white.
        gl.glGenTextures(1, &whiteTexture);
        gl.glBindTexture(GL_TEXTURE_2D, whiteTexture);
        const uint8_t white[4] = {255, 255, 255, 255};
        gl.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, white);
        gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
        gl.glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        gl.glPixelStorei(GL_PACK_ALIGNMENT, 1);
        gl.glFrontFace(GL_CCW);     // (Direct3D's clockwise, turned over: the module's comment)
        const char *version = reinterpret_cast<const char *>(gl.glGetString(GL_VERSION));
        EnhancementLog("LS3DF.ini OpenGL: drawing with OpenGL %s", version ? version : "?");
        Trace("device: OpenGL %s", version ? version : "?");
        // (Port enhancement) The GPU's identity for log.txt and the crash report (gfx/gpu_report.h).
        const char *vendor = reinterpret_cast<const char *>(gl.glGetString(GL_VENDOR));
        const char *renderer = reinterpret_cast<const char *>(gl.glGetString(GL_RENDERER));
        const int sdl = api.SDL_GetVersion ? api.SDL_GetVersion() : 0;
        GpuIdentity("OpenGL %s on %s (%s), SDL %d.%d.%d", version ? version : "?", renderer ? renderer : "?",
                    vendor ? vendor : "?", SDL_VERSIONNUM_MAJOR(sdl), SDL_VERSIONNUM_MINOR(sdl), SDL_VERSIONNUM_MICRO(sdl));
        GpuCrumb("device made");
        return true;
    }

    void ReleaseDevice() override
    {
        if (context) {
            GpuCrumb("device released");
            for (S_gpuTimer &t : gpuTimers) {
                if (t.queries[0])
                    gl.glDeleteQueries(2, t.queries);
                t = S_gpuTimer();
            }
            gpuOpen = nullptr;
            for (auto &s : samplers)
                gl.glDeleteSamplers(1, &s.second);
            samplers.clear();
            if (presentSampler)
                gl.glDeleteSamplers(1, &presentSampler), presentSampler = 0;
            if (rampTexture)
                gl.glDeleteTextures(1, &rampTexture), rampTexture = 0;
            if (presentProgram)
                gl.glDeleteProgram(presentProgram), presentProgram = 0;
            for (GLuint &p : occlusionPrograms)
                if (p)
                    gl.glDeleteProgram(p), p = 0;
            if (occlusionBuffer)
                gl.glDeleteBuffers(1, &occlusionBuffer), occlusionBuffer = 0;
            if (resampleProgram)
                gl.glDeleteProgram(resampleProgram), resampleProgram = 0;
            if (resampleBuffer)
                gl.glDeleteBuffers(1, &resampleBuffer), resampleBuffer = 0;
            for (GLuint &p : bloomPrograms)
                if (p)
                    gl.glDeleteProgram(p), p = 0;
            if (nearestSampler)
                gl.glDeleteSamplers(1, &nearestSampler), nearestSampler = 0;
            ReleaseSunMap();
            if (shadowBuffer)
                gl.glDeleteBuffers(1, &shadowBuffer), shadowBuffer = 0;
            ReleaseTargets();
            for (GLsync &f : streamFences)
                if (f)
                    gl.glDeleteSync(f), f = nullptr;
            for (size_t &c : streamCapacity)
                c = 0;
            for (GLuint *b : {&vertexBuffer, &indexBuffer, &uniformBuffer})
                if (*b)
                    gl.glDeleteBuffers(1, b), *b = 0;
            if (vao)
                gl.glDeleteVertexArrays(1, &vao), vao = 0;
            if (whiteTexture)
                gl.glDeleteTextures(1, &whiteTexture), whiteTexture = 0;
            if (program)
                gl.glDeleteProgram(program), program = 0;
            api.SDL_GL_DestroyContext(context);
            context = nullptr;
        }
        if (ownWindow)
            api.SDL_DestroyWindow(window);
        window = nullptr;
        ownWindow = false;
        s3tc = anisotropic = false;
    }

    bool MakeTargets(const D3DPRESENT_PARAMETERS &p) override
    {
        present = p;
        FitWindow(window, p);
        const GLsizei w = static_cast<GLsizei>(p.BackBufferWidth), h = static_cast<GLsizei>(p.BackBufferHeight);
        gl.glGenFramebuffers(1, &framebuffer);
        gl.glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        gl.glActiveTexture(GL_TEXTURE0);
        gl.glGenTextures(1, &colorTarget);
        gl.glBindTexture(GL_TEXTURE_2D, colorTarget);
        gl.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_BGRA, GL_UNSIGNED_BYTE, nullptr);
        gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
        gl.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colorTarget, 0);
        // As many samples as were wanted and the driver can do, the targets made with them or else without.
        GLint most = 1;
        gl.glGetIntegerv(GL_MAX_SAMPLES, &most);
        samples = std::min(SamplesWanted(p), static_cast<int>(most));
        samples = samples >= 8 ? 8 : samples >= 4 ? 4 : samples >= 2 ? 2 : 1;
        if (samples > 1 && !MakeMultisampled(w, h, p.EnableAutoDepthStencil != FALSE)) {
            EnhancementLog("LS3DF.ini MSAA: the multisampled back buffer cannot be made, drawing without");
            ReleaseMultisampled();
            samples = 1;
        }
        gl.glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        if (samples == 1 && p.EnableAutoDepthStencil) {
            gl.glGenRenderbuffers(1, &depthTarget);
            gl.glBindRenderbuffer(GL_RENDERBUFFER, depthTarget);
            gl.glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, w, h);
            gl.glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depthTarget);
        }
        if (const GLenum status = gl.glCheckFramebufferStatus(GL_FRAMEBUFFER); status != GL_FRAMEBUFFER_COMPLETE) {
            EnhancementLog("LS3DF.ini OpenGL: the back buffer cannot be made");
            char reason[48];
            std::snprintf(reason, sizeof reason, "framebuffer status 0x%04X", status);
            GpuFailure("the back buffer", reason);
            return false;
        }
        drawFramebuffer = samples > 1 ? multisampledFramebuffer : framebuffer;
        sceneWidth = p.BackBufferWidth;
        sceneHeight = p.BackBufferHeight;
        MakeSceneTargets(p.EnableAutoDepthStencil != FALSE);
        MakeBloomTargets();
        MakeOcclusionTargets(static_cast<GLsizei>(sceneWidth), static_cast<GLsizei>(sceneHeight), p.EnableAutoDepthStencil != FALSE);
        MakeReflectionTargets(p.EnableAutoDepthStencil != FALSE);
        gl.glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        gl.glDisable(GL_SCISSOR_TEST);
        gl.glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        gl.glDepthMask(GL_TRUE);
        gl.glClearColor(0, 0, 0, 0);
        gl.glClearDepth(1);
        gl.glClear(samples > 1 ? GL_COLOR_BUFFER_BIT : GL_COLOR_BUFFER_BIT | (p.EnableAutoDepthStencil ? GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT : 0));
        if (samples > 1) {
            gl.glBindFramebuffer(GL_FRAMEBUFFER, multisampledFramebuffer);
            gl.glClear(GL_COLOR_BUFFER_BIT | (p.EnableAutoDepthStencil ? GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT : 0));
        }
        // (OpenGL has no mailbox: without waiting, the driver and the compositor decide.)
        const E_presentMode mode = ChoosePresentMode(p);
        api.SDL_GL_SetSwapInterval(mode == PRESENT_VSYNC ? 1 : 0);
        Trace("present mode: %s", mode == PRESENT_VSYNC ? "vsync" : "no waiting");
        GpuCrumb("targets made: %ux%u, %d samples, %s", p.BackBufferWidth, p.BackBufferHeight, samples,
                 mode == PRESENT_VSYNC ? "vsync" : "no waiting");
        return true;
    }
    void ReleaseTargets() override
    {
        if (framebuffer)
            GpuCrumb("targets released");
        if (framebuffer)
            gl.glDeleteFramebuffers(1, &framebuffer), framebuffer = 0;
        if (colorTarget)
            gl.glDeleteTextures(1, &colorTarget), colorTarget = 0;
        if (depthTarget)
            gl.glDeleteRenderbuffers(1, &depthTarget), depthTarget = 0;
        ReleaseMultisampled();
        ReleaseBloomTargets();
        ReleaseSceneTargets();
        ReleaseOcclusionTargets();
        ReleaseReflectionTargets();
        drawFramebuffer = 0;
    }
    void WaitIdle() override { gl.glFinish(); }
    bool SupportsFormat(E_gpuFormat f) override { return (f != GF_BC1 && f != GF_BC2 && f != GF_BC3) || s3tc; }
    void ReleaseTexture(void *texture) override
    {
        const GLuint id = Id(texture);
        gl.glDeleteTextures(1, &id);
    }

    void UploadTexture(S_texture *t) override
    {
        bool convert;
        const E_gpuFormat format = GpuFormat(t->format, &convert);
        gl.glActiveTexture(GL_TEXTURE0);
        if (!t->gpu) {
            GLuint id = 0;
            gl.glGenTextures(1, &id);
            t->gpu = Handle(id);
            gl.glBindTexture(GL_TEXTURE_2D, id);
            gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, static_cast<GLint>(t->levels) - 1);
            Trace("texture %ux%u, %u levels, D3D format %u -> %d", t->width, t->height, t->levels,
                  static_cast<unsigned>(t->format), static_cast<int>(format));
        } else {
            gl.glBindTexture(GL_TEXTURE_2D, Id(t->gpu));
        }
        std::vector<uint8_t> scratch;
        for (UINT l = 0; l < t->levels; ++l) {
            const S_surface &s = t->surfaces[l];
            const std::vector<uint8_t> &bytes = LevelBytes(*t, l, &scratch);
            const GLsizei w = static_cast<GLsizei>(s.width), h = static_cast<GLsizei>(s.height);
            const GLint level = static_cast<GLint>(l);
            switch (format) {
            case GF_BC1:
            case GF_BC2:
            case GF_BC3:
                gl.glCompressedTexImage2D(GL_TEXTURE_2D, level,
                                          format == GF_BC1   ? GL_COMPRESSED_RGBA_S3TC_DXT1_EXT
                                          : format == GF_BC2 ? GL_COMPRESSED_RGBA_S3TC_DXT3_EXT
                                                             : GL_COMPRESSED_RGBA_S3TC_DXT5_EXT,
                                          w, h, 0, static_cast<GLsizei>(bytes.size()), bytes.data());
                break;
            case GF_RG8_SNORM:
                gl.glTexImage2D(GL_TEXTURE_2D, level, GL_RG8_SNORM, w, h, 0, GL_RG, GL_BYTE, bytes.data());
                break;
            default:
                gl.glTexImage2D(GL_TEXTURE_2D, level, GL_RGBA8, w, h, 0, GL_BGRA, GL_UNSIGNED_BYTE, bytes.data());
                break;
            }
            stats->uploadBytes += bytes.size();
        }
        stats->uploadBatches += 1;
    }

    // ---- the diagnostic GPU times ([Diagnostics] Events): two GL_TIMESTAMP queries a render job, its
    // first command and the end of its present (or read-back), read only when the driver has them, a
    // few jobs later: nothing here waits for the GPU. A job whose times are not in by the time its slot
    // comes round again is given up (EV_GPU_TIMER_LOST).
    struct S_gpuTimer {
        GLuint queries[2] = {};
        int64_t handedOver = 0;     // QueryPerformanceCounter when the end was stamped
        uint32_t job = 0;
        bool ended = false;         // both stamped, waiting for the results
    };
    static constexpr int kGpuTimers = 8;
    S_gpuTimer gpuTimers[kGpuTimers];
    S_gpuTimer *gpuOpen = nullptr;  // begun, its end not yet stamped
    int gpuNext = 0;
    // The GPU's clock less QueryPerformanceCounter's, in ns: glGetInteger64v(GL_TIMESTAMP) between two
    // QPC reads, their middle. That read costs a frame some 0.85 ms on this driver (it waits), so it is
    // done once every kGpuCalibration jobs, not every job (measured: A3's benchmark).
    static constexpr uint32_t kGpuCalibration = 64;
    int64_t gpuOffset = 0;
    uint32_t gpuSinceCalibration = kGpuCalibration;
    static int64_t QpcNs(int64_t qpc)
    {
        static const int64_t frequency = platform::CounterFrequency();
        return qpc / frequency * 1000000000 + qpc % frequency * 1000000000 / frequency;
    }
    bool GpuTiming() const
    {
        return diag::Enabled() && gl.glQueryCounter && gl.glGetQueryObjectui64v && gl.glGetQueryObjectiv && gl.glGenQueries &&
               gl.glGetInteger64v;
    }
    void GpuCollect()
    {
        for (S_gpuTimer &t : gpuTimers) {
            if (!t.ended)
                continue;
            GLint ready = 0;
            gl.glGetQueryObjectiv(t.queries[1], GL_QUERY_RESULT_AVAILABLE, &ready);
            if (!ready)
                continue;
            GLuint64 begin = 0, end = 0;
            gl.glGetQueryObjectui64v(t.queries[0], GL_QUERY_RESULT, &begin);
            gl.glGetQueryObjectui64v(t.queries[1], GL_QUERY_RESULT, &end);
            diag::Mark(diag::EV_GPU_FRAME, t.job, end > begin ? end - begin : 0);
            const int64_t handed = QpcNs(t.handedOver) + gpuOffset;      // (on the GPU's clock)
            const int64_t lag = static_cast<int64_t>(end) - handed;
            diag::Mark(diag::EV_GPU_LAG, t.job, lag > 0 ? static_cast<uint64_t>(lag) : 0);
            t.ended = false;
        }
    }
    void GpuBegin()
    {
        if (!GpuTiming())
            return;
        GpuCollect();
        if (!gpuOpen) {
            S_gpuTimer &t = gpuTimers[gpuNext];
            gpuNext = (gpuNext + 1) % kGpuTimers;
            if (t.ended) {
                diag::Mark(diag::EV_GPU_TIMER_LOST, t.job);
                t.ended = false;
            }
            if (!t.queries[0])
                gl.glGenQueries(2, t.queries);
            gpuOpen = &t;
        }
        gpuOpen->job = diag::g_renderJob;
        gl.glQueryCounter(gpuOpen->queries[0], GL_TIMESTAMP);
    }
    void GpuEnd()
    {
        if (!gpuOpen || !GpuTiming())
            return;
        gl.glQueryCounter(gpuOpen->queries[1], GL_TIMESTAMP);
        gpuOpen->handedOver = platform::Counter();
        if (++gpuSinceCalibration >= kGpuCalibration) {
            gpuSinceCalibration = 0;
            GLint64 gpuNow = 0;
            const int64_t before = platform::Counter();
            gl.glGetInteger64v(GL_TIMESTAMP, &gpuNow);
            const int64_t after = platform::Counter();
            gpuOffset = static_cast<int64_t>(gpuNow) - QpcNs((before + after) / 2);
        }
        gpuOpen->ended = true;
        gpuOpen = nullptr;
    }

    bool Run(const S_frame &frame) override
    {
        GpuBegin();
        gl.glBindFramebuffer(GL_FRAMEBUFFER, drawFramebuffer);
        gl.glUseProgram(program);
        gl.glEnable(GL_SCISSOR_TEST);
        gl.glDepthRange(0, 1);
        // The frame's vertices, indices and uniform blocks (each its own range of one buffer).
        const uint32_t job = diag::g_renderJob;
        if (streaming)
            StreamNextRegion();
        diag::Mark(diag::EV_GL_GEOMETRY_BEGIN, job);
        if (streaming) {
            vertexBase = StreamWrite(0, GL_ARRAY_BUFFER, vertexBuffer, frame.vertices.data(), frame.vertices.size());
            indexBase = StreamWrite(1, GL_ELEMENT_ARRAY_BUFFER, indexBuffer, frame.indices.data(), frame.indices.size() * 2);
        } else {
            gl.glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(frame.vertices.size()), frame.vertices.data(), GL_STREAM_DRAW);
            gl.glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(frame.indices.size() * 2), frame.indices.data(), GL_STREAM_DRAW);
            vertexBase = indexBase = 0;
        }
        diag::Mark(diag::EV_GL_GEOMETRY_END, job, frame.vertices.size() + frame.indices.size() * 2);
        diag::Mark(diag::EV_GL_UNIFORMS_BEGIN, job);
        const auto align = [&](size_t n) { return (n + uniformAlignment - 1) / uniformAlignment * uniformAlignment; };
        const size_t vertexStride = align(sizeof(S_vertexUniforms)), pixelStride = align(sizeof(S_pixelUniforms));
        const size_t pixelStart = vertexStride * frame.vertexBlocks.size();
        uniformBytes.resize(pixelStart + pixelStride * frame.pixelBlocks.size());
        for (size_t i = 0; i < frame.vertexBlocks.size(); ++i)
            std::memcpy(uniformBytes.data() + i * vertexStride, &frame.vertexBlocks[i], sizeof(S_vertexUniforms));
        for (size_t i = 0; i < frame.pixelBlocks.size(); ++i)
            std::memcpy(uniformBytes.data() + pixelStart + i * pixelStride, &frame.pixelBlocks[i], sizeof(S_pixelUniforms));
        if (streaming) {
            uniformBase = StreamWrite(2, GL_UNIFORM_BUFFER, uniformBuffer, uniformBytes.data(), uniformBytes.size());
        } else {
            gl.glBufferData(GL_UNIFORM_BUFFER, static_cast<GLsizeiptr>(uniformBytes.size()), uniformBytes.data(), GL_STREAM_DRAW);
            uniformBase = 0;
        }
        diag::Mark(diag::EV_GL_UNIFORMS_END, job, uniformBytes.size());

        // What the draws that take sun shadows read of the casters (LS3DF.ini SunShadows; bound whatever the frame:
        // the program has the block); the casters, each into its tile of the map.
        gl.glBindBuffer(GL_UNIFORM_BUFFER, shadowBuffer);
        gl.glBufferData(GL_UNIFORM_BUFFER, sizeof frame.sun.uniforms, &frame.sun.uniforms, GL_STREAM_DRAW);
        gl.glBindBufferRange(GL_UNIFORM_BUFFER, 3, shadowBuffer, 0, sizeof frame.sun.uniforms);
        gl.glBindBuffer(GL_UNIFORM_BUFFER, uniformBuffer);
        frameVertexStride = vertexStride;
        framePixelStride = pixelStride;
        framePixelStart = pixelStart;
        const uint32_t count = static_cast<uint32_t>(frame.commands.size());
        frameSunMap = frame.sun.count && sunMap;
        frameSceneDepth = false;            // (the casters' pass reads no scene depth)
        if (frameSunMap) {
            gl.glBindFramebuffer(GL_FRAMEBUFFER, sunMapFramebuffer);
            gl.glDisable(GL_SCISSOR_TEST);
            gl.glDepthMask(GL_TRUE);
            gl.glClearDepth(1);
            gl.glClear(GL_DEPTH_BUFFER_BIT);
            DrawCommands(frame, frame.sun.commands, 0, static_cast<uint32_t>(frame.sun.commands.size()), true);
            gl.glBindFramebuffer(GL_FRAMEBUFFER, drawFramebuffer);
        }
        // The scene mirrored in the water (LS3DF.ini WaterReflections).
        frameReflection = false;
        if (frame.reflection.active && reflectionFramebuffer) {
            gl.glBindFramebuffer(GL_FRAMEBUFFER, reflectionFramebuffer);
            gl.glDisable(GL_SCISSOR_TEST);
            gl.glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            gl.glDepthMask(GL_TRUE);
            gl.glClearColor(frame.reflection.clear[0], frame.reflection.clear[1], frame.reflection.clear[2], 1);
            gl.glClearDepth(1);
            gl.glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            DrawCommands(frame, frame.reflection.commands, 0, static_cast<uint32_t>(frame.reflection.commands.size()), false);
            gl.glBindFramebuffer(GL_FRAMEBUFFER, drawFramebuffer);
            frameReflection = true;
        }
        // LS3DF.ini RenderScale, Sharpening: the scene drawn into its own targets, then resampled into the back buffer.
        // (A run drawn on the back buffer then has no scene depth or occlusion: those are of the scene's size.)
        const bool scaledRun = sceneScaled && frame.scaledEnd > 0;
        const bool sceneSized = scaledRun || !sceneScaled;
        const float sx = scaledRun ? static_cast<float>(sceneWidth) / present.BackBufferWidth : 1.0f;
        const float sy = scaledRun ? static_cast<float>(sceneHeight) / present.BackBufferHeight : 1.0f;
        // The scene's depth alone, for the ambient occlusion and the soft particles.
        frameSceneDepth = frame.occlusion.active && sceneDepth && sceneSized;
        if (frameSceneDepth) {
            gl.glBindFramebuffer(GL_FRAMEBUFFER, occlusionFramebuffers[0]);
            gl.glDisable(GL_SCISSOR_TEST);
            gl.glDepthMask(GL_TRUE);
            gl.glClearDepth(1);
            gl.glClear(GL_DEPTH_BUFFER_BIT);
            DrawCommands(frame, frame.commands, 0, frame.occlusion.split, true, sx, sy);
            gl.glBindFramebuffer(GL_FRAMEBUFFER, drawFramebuffer);
        }
        if (scaledRun) {
            RunScaled(frame, frame.occlusion.active && occlusionReady, sx, sy);
        } else if (frame.occlusion.active && occlusionReady && sceneSized) {
            const uint32_t split = frame.occlusion.split;
            DrawCommands(frame, frame.commands, 0, split, false);
            diag::Mark(diag::EV_GL_OCCLUSION_BEGIN, job);
            RunOcclusionPasses(frame.occlusion, drawFramebuffer);
            diag::Mark(diag::EV_GL_OCCLUSION_END, job);
            gl.glBindFramebuffer(GL_FRAMEBUFFER, drawFramebuffer);
            DrawCommands(frame, frame.commands, split, count, false);
        } else {
            DrawCommands(frame, frame.commands, 0, count, false);
        }
        if (samples > 1) {
            gl.glDisable(GL_SCISSOR_TEST);
            gl.glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            gl.glBindFramebuffer(GL_READ_FRAMEBUFFER, multisampledFramebuffer);
            gl.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffer);
            const GLint w = static_cast<GLint>(present.BackBufferWidth), h = static_cast<GLint>(present.BackBufferHeight);
            diag::Mark(diag::EV_GL_RESOLVE_BEGIN, job);
            gl.glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
            diag::Mark(diag::EV_GL_RESOLVE_END, job);
        }
        if (streaming)
            streamFences[streamRegion] = gl.glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        return true;
    }

    // (LS3DF.ini RenderScale, Sharpening.) A run whose commands up to frame.scaledEnd are the scene's: those into the
    // scene's framebuffer (its occlusion there too; resolved into its texture), then on the back buffer's framebuffer
    // the scene resampled over all of it and the rest of the run (the HUD, which follows a depth clear of its own).
    void RunScaled(const S_frame &frame, bool occlusion, float sx, float sy)
    {
        const uint32_t job = diag::g_renderJob;
        gl.glBindFramebuffer(GL_FRAMEBUFFER, sceneDrawFramebuffer);
        if (!sceneCleared) {
            gl.glDisable(GL_SCISSOR_TEST);
            gl.glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            gl.glDepthMask(GL_TRUE);
            gl.glClearColor(0, 0, 0, 0);
            gl.glClearDepth(1);
            gl.glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
            sceneCleared = true;
        }
        if (occlusion) {
            const uint32_t split = frame.occlusion.split;
            DrawCommands(frame, frame.commands, 0, split, false, sx, sy);
            diag::Mark(diag::EV_GL_OCCLUSION_BEGIN, job);
            RunOcclusionPasses(frame.occlusion, sceneDrawFramebuffer);
            diag::Mark(diag::EV_GL_OCCLUSION_END, job);
            gl.glBindFramebuffer(GL_FRAMEBUFFER, sceneDrawFramebuffer);
            DrawCommands(frame, frame.commands, split, frame.scaledEnd, false, sx, sy);
        } else {
            DrawCommands(frame, frame.commands, 0, frame.scaledEnd, false, sx, sy);
        }
        const GLint w = static_cast<GLint>(present.BackBufferWidth), h = static_cast<GLint>(present.BackBufferHeight);
        const GLint sw = static_cast<GLint>(sceneWidth), sh = static_cast<GLint>(sceneHeight);
        gl.glDisable(GL_SCISSOR_TEST);
        gl.glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        if (sceneMultisampledFramebuffer) {
            gl.glBindFramebuffer(GL_READ_FRAMEBUFFER, sceneMultisampledFramebuffer);
            gl.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, sceneFramebuffer);
            gl.glBlitFramebuffer(0, 0, sw, sh, 0, 0, sw, sh, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        }
        if (bloom)
            RunBloomPasses();
        // The back buffer: its depth cleared, the scene resampled over all of it, then the rest of the run.
        gl.glBindFramebuffer(GL_FRAMEBUFFER, drawFramebuffer);
        gl.glDepthMask(GL_TRUE);
        gl.glClearDepth(1);
        gl.glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
        gl.glDisable(GL_DEPTH_TEST);
        gl.glDisable(GL_CULL_FACE);
        gl.glDisable(GL_BLEND);
        gl.glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
        gl.glDisable(GL_POLYGON_OFFSET_FILL);
        gl.glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        gl.glViewport(0, 0, w, h);
        gl.glActiveTexture(GL_TEXTURE1);        // (without the glow the shader does not read it)
        gl.glBindTexture(GL_TEXTURE_2D, bloom ? bloomTextures[0] : sceneTexture);
        gl.glBindSampler(1, presentSampler);
        gl.glActiveTexture(GL_TEXTURE0);
        gl.glBindTexture(GL_TEXTURE_2D, sceneTexture);
        gl.glBindSampler(0, presentSampler);
        gl.glUseProgram(resampleProgram);
        const S_resampleUniforms u = ResampleUniforms(sceneWidth, sceneHeight, present.BackBufferWidth, present.BackBufferHeight, bloom);
        gl.glBindBuffer(GL_UNIFORM_BUFFER, resampleBuffer);
        gl.glBufferData(GL_UNIFORM_BUFFER, sizeof u, &u, GL_STREAM_DRAW);
        gl.glBindBufferRange(GL_UNIFORM_BUFFER, 2, resampleBuffer, 0, sizeof u);
        gl.glBindBuffer(GL_UNIFORM_BUFFER, uniformBuffer);
        gl.glDrawArrays(GL_TRIANGLES, 0, 3);
        frameSceneDepth = false;            // (the HUD reads no scene depth)
        DrawCommands(frame, frame.commands, frame.scaledEnd, static_cast<uint32_t>(frame.commands.size()), false);
    }

    // ---- LS3DF.ini OpenGLStreaming: the frame's vertices, indices and uniform blocks written into buffers made
    // once, each of kStreamRegions regions of a capacity; a render job writes the next region (mapped
    // unsynchronized: nothing waits there) and fences it when its commands are in. Before a region is written
    // again, its fence must have signalled: normally long since (it is three jobs old); if not, the wait is the
    // GPU being that far behind, and is marked (gl_stream_wait). A frame bigger than a region makes the buffer
    // anew, larger (rare: the capacity only grows).
    static constexpr int kStreamRegions = 3;
    void StreamNextRegion()
    {
        streamRegion = (streamRegion + 1) % kStreamRegions;
        GLsync &fence = streamFences[streamRegion];
        if (!fence)
            return;
        if (gl.glClientWaitSync(fence, 0, 0) == GL_TIMEOUT_EXPIRED) {
            diag::Mark(diag::EV_GL_STREAM_WAIT_BEGIN, diag::g_renderJob);
            while (gl.glClientWaitSync(fence, GL_SYNC_FLUSH_COMMANDS_BIT, 1000000000ull) == GL_TIMEOUT_EXPIRED) {
            }
            diag::Mark(diag::EV_GL_STREAM_WAIT_END, diag::g_renderJob);
        }
        gl.glDeleteSync(fence);
        fence = nullptr;
    }
    // Regions of at least `bytes` for stream `s`, rounded to 1 MB (whole regions, the uniform blocks' alignment
    // kept): the buffer made anew, three regions long; the old storage is the driver's to keep until the GPU is done.
    static constexpr size_t kStreamReserve[3] = {16u << 20, 4u << 20, 2u << 20};     // vertices, indices, uniform blocks
    void StreamReserve(int s, GLenum target, GLuint buffer, size_t bytes)
    {
        const size_t mb = size_t(1) << 20;
        streamCapacity[s] = (bytes + mb - 1) / mb * mb;
        gl.glBindBuffer(target, buffer);
        gl.glBufferData(target, static_cast<GLsizeiptr>(streamCapacity[s] * kStreamRegions), nullptr, GL_STREAM_DRAW);
        for (GLsync &f : streamFences)
            if (f)
                gl.glDeleteSync(f), f = nullptr;
    }
    // `bytes` of `data` into this job's region of stream `s` (bound to `target`); its offset in the buffer.
    size_t StreamWrite(int s, GLenum target, GLuint buffer, const void *data, size_t bytes)
    {
        gl.glBindBuffer(target, buffer);
        if (bytes > streamCapacity[s]) {
            // (Rare: a frame bigger than any region so far. At least half again, so it happens seldom.)
            StreamReserve(s, target, buffer, std::max(bytes + bytes / 4, streamCapacity[s] + streamCapacity[s] / 2));
        }
        const size_t base = streamCapacity[s] * static_cast<size_t>(streamRegion);
        if (!bytes)
            return base;
        void *to = gl.glMapBufferRange(target, static_cast<GLintptr>(base), static_cast<GLsizeiptr>(bytes),
                                       GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_RANGE_BIT | GL_MAP_UNSYNCHRONIZED_BIT);
        if (to) {
            std::memcpy(to, data, bytes);
            gl.glUnmapBuffer(target);
        } else {
            gl.glBufferSubData(target, static_cast<GLintptr>(base), static_cast<GLsizeiptr>(bytes), data);
        }
        return base;
    }

    // Commands [first, last) of a frame's `commands` (its own, or its sun shadows' casters) into the framebuffer bound;
    // `depthOnly`: those that write depth.
    // `sx`, `sy`: the target's pixels for one of the back buffer's (LS3DF.ini RenderScale: the scene's targets).
    void DrawCommands(const S_frame &frame, const std::vector<S_command> &commands, uint32_t first, uint32_t last, bool depthOnly,
                      float sx = 1.0f, float sy = 1.0f)
    {
        const bool scaled = sx != 1.0f || sy != 1.0f;
        // (Diagnostics: the run's begin and end.)
        struct S_marks {
            uint32_t job, commands;
            S_marks(uint32_t j, uint32_t n) : job(j), commands(n) { diag::Mark(diag::EV_GL_DRAWS_BEGIN, job); }
            ~S_marks() { diag::Mark(diag::EV_GL_DRAWS_END, job, commands); }
        } marks(diag::g_renderJob, last - first);
        gl.glUseProgram(program);
        gl.glEnable(GL_SCISSOR_TEST);
        // Unit 3, the scene's depth that a soft particle reads (white, as far as can be, without it; and while it is
        // the target), or for a draw that takes sun shadows the shadow map (LS3DF.ini SunShadows).
        const GLuint sceneUnit3 = frameSceneDepth && !depthOnly ? occlusionTextures[0] : whiteTexture;
        GLuint boundUnit3 = sceneUnit3;
        gl.glActiveTexture(GL_TEXTURE0 + kStages);
        gl.glBindTexture(GL_TEXTURE_2D, sceneUnit3);
        gl.glBindSampler(kStages, nearestSampler);
        const size_t vertexStride = frameVertexStride, pixelStride = framePixelStride, pixelStart = framePixelStart;
        bool haveKey = false;
        S_pipelineKey bound = {};
        const S_layout *boundLayout = nullptr;
        S_viewport boundViewport = {-1, -1, -1, -1, -1, -1};
        S_scissor boundScissor = {-1, -1, -1, -1};
        uint32_t boundVertexUniforms = ~0u, boundPixelUniforms = ~0u;
        GLuint boundTextures[kStages] = {~0u, ~0u, ~0u}, boundSamplers[kStages] = {~0u, ~0u, ~0u};
        // Unit 4, an animated water texture's next frame (LS3DF.ini WaterFrameBlend): bound for the draws that read it.
        GLuint boundUnit4 = ~0u, boundSampler4 = ~0u;
        for (uint32_t index = first; index < last; ++index) {
            const S_command &c = commands[index];
            if (depthOnly && !(c.key.depthTest && c.key.depthWrite))
                continue;
            if (c.nextFrame && c.nextFrame->gpu && !depthOnly) {
                const GLuint texture = Id(c.nextFrame->gpu), sampler = Sampler(c.nextSampler);
                if (texture != boundUnit4) {
                    gl.glActiveTexture(GL_TEXTURE0 + kNextFrameUnit);
                    gl.glBindTexture(GL_TEXTURE_2D, texture);
                    boundUnit4 = texture;
                }
                if (sampler != boundSampler4) {
                    gl.glBindSampler(kNextFrameUnit, sampler);
                    boundSampler4 = sampler;
                }
            }
            const GLuint unit3 = c.shadowed && frameSunMap && !depthOnly ? sunMapTexture : sceneUnit3;
            if (unit3 != boundUnit3) {
                gl.glActiveTexture(GL_TEXTURE0 + kStages);
                gl.glBindTexture(GL_TEXTURE_2D, unit3);
                boundUnit3 = unit3;
            }
            if (!haveKey || !(c.key == bound)) {
                ApplyKey(c.key);
                bound = c.key;
                haveKey = true;
            }
            if (std::memcmp(&c.viewport, &boundViewport, sizeof boundViewport) != 0) {
                if (scaled) {
                    // (Its edges rounded to the target's pixels, as the scissor's are.)
                    const S_viewport v = ScaledViewport(c.viewport, sx, sy);
                    const GLint x0 = static_cast<GLint>(std::floor(v.x + 0.5f)), y0 = static_cast<GLint>(std::floor(v.y + 0.5f));
                    gl.glViewport(x0, y0, static_cast<GLsizei>(std::floor(v.x + v.w + 0.5f)) - x0,
                                  static_cast<GLsizei>(std::floor(v.y + v.h + 0.5f)) - y0);
                } else {
                    gl.glViewport(static_cast<GLint>(c.viewport.x), static_cast<GLint>(c.viewport.y),
                                  static_cast<GLsizei>(c.viewport.w), static_cast<GLsizei>(c.viewport.h));
                }
                gl.glDepthRange(c.viewport.minZ, c.viewport.maxZ);
                boundViewport = c.viewport;
            }
            if (std::memcmp(&c.scissor, &boundScissor, sizeof boundScissor) != 0) {
                const S_scissor r = scaled ? ScaledScissor(c.scissor, sx, sy) : c.scissor;
                gl.glScissor(r.x, r.y, r.w, r.h);
                boundScissor = c.scissor;
            }
            // (A water draw reads the reflection at unit 2: LS3DF.ini WaterReflections.)
            const bool readsReflection = c.water && frameReflection && !depthOnly;
            for (int s = 0; s < kStages; ++s) {
                const bool reflected = readsReflection && s == 2;
                const GLuint texture = reflected                                ? reflectionTexture
                                       : c.textures[s] && c.textures[s]->gpu ? Id(c.textures[s]->gpu)
                                                                               : whiteTexture;
                if (texture != boundTextures[s]) {
                    gl.glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(s));
                    gl.glBindTexture(GL_TEXTURE_2D, texture);
                    boundTextures[s] = texture;
                }
                const GLuint sampler = Sampler(reflected ? kReflectionSampler : c.samplers[s]);
                if (sampler != boundSamplers[s]) {
                    gl.glBindSampler(static_cast<GLuint>(s), sampler);
                    boundSamplers[s] = sampler;
                }
            }
            if (c.vertexUniforms != boundVertexUniforms) {
                gl.glBindBufferRange(GL_UNIFORM_BUFFER, 0, uniformBuffer, static_cast<GLintptr>(uniformBase + c.vertexUniforms * vertexStride),
                                     sizeof(S_vertexUniforms));
                boundVertexUniforms = c.vertexUniforms;
            }
            if (c.pixelUniforms != boundPixelUniforms) {
                gl.glBindBufferRange(GL_UNIFORM_BUFFER, 1, uniformBuffer,
                                     static_cast<GLintptr>(uniformBase + pixelStart + c.pixelUniforms * pixelStride),
                                     sizeof(S_pixelUniforms));
                boundPixelUniforms = c.pixelUniforms;
            }
            SetAttributes(*c.layout, c.key.stride, static_cast<uint32_t>(vertexBase + c.vertexOffset), c.layout != boundLayout);
            boundLayout = c.layout;
            if (c.indexed)
                gl.glDrawElements(Primitive(c.key.primitive), static_cast<GLsizei>(c.count), GL_UNSIGNED_SHORT,
                                  reinterpret_cast<const void *>(indexBase + static_cast<uintptr_t>(c.indexOffset) * 2));
            else
                gl.glDrawArrays(Primitive(c.key.primitive), 0, static_cast<GLsizei>(c.count));
        }
    }

    void Present(const D3DGAMMARAMP *ramp) override
    {
        int w = 0, h = 0;
        api.SDL_GetWindowSizeInPixels(window, &w, &h);
        gl.glDisable(GL_SCISSOR_TEST);
        gl.glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        gl.glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
        gl.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        gl.glClearColor(0, 0, 0, 1);            // (black bars, a picture's shape kept)
        gl.glClear(GL_COLOR_BUFFER_BIT);
        const S_rectangle picture = PictureRectangle(w, h, present.BackBufferWidth, present.BackBufferHeight);
        if (ramp) {
            DrawThroughRamp(*ramp, picture, h);
        } else {
            gl.glBlitFramebuffer(0, 0, static_cast<GLint>(present.BackBufferWidth), static_cast<GLint>(present.BackBufferHeight),
                                 picture.x, h - picture.y, picture.x + picture.w, h - picture.y - picture.h, GL_COLOR_BUFFER_BIT,
                                 GL_LINEAR);
        }
        GpuEnd();
        const auto start = std::chrono::steady_clock::now();
        diag::Mark(diag::EV_GL_SWAP_BEGIN);
        const bool swapped = api.SDL_GL_SwapWindow(window);
        diag::Mark(diag::EV_GL_SWAP_END);
        if (swapped)
            GpuPresented();
        else
            GpuFailure("SDL_GL_SwapWindow", api.SDL_GetError());
        // (Port enhancement, LS3DF.ini LowLatency) The driver lets swaps queue up, each frame then shown that much later:
        // wait here for this one, before the game reads its next input (an emulator's "hard GPU sync"). Drivers whose
        // swap call waits for the frame before it themselves (Intel's on Windows) keep that wait, between the input
        // and its picture: there SDL_GPU waits before the input (gfx_sdlgpu.cpp, AcquireEarly).
        if (Enhancements().lowLatency) {
            diag::Mark(diag::EV_PRESENT_WAIT_BEGIN);
            gl.glFinish();
            diag::Mark(diag::EV_PRESENT_WAIT_END);
        }
        stats->acquire += std::chrono::steady_clock::now() - start;
        gl.glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    }

    bool ReadBack(std::vector<uint8_t> *rows) override
    {
        GpuEnd();
        rows->resize(static_cast<size_t>(present.BackBufferWidth) * present.BackBufferHeight * 4);
        gl.glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
        gl.glReadBuffer(GL_COLOR_ATTACHMENT0);
        gl.glReadPixels(0, 0, static_cast<GLsizei>(present.BackBufferWidth), static_cast<GLsizei>(present.BackBufferHeight),
                        GL_BGRA, GL_UNSIGNED_BYTE, rows->data());
        return true;
    }

private:
    // ---- ambient occlusion
    // The scene's depth texture (ambient occlusion or soft particles), and the occlusion's targets.
    void MakeOcclusionTargets(GLsizei w, GLsizei h, bool withDepth)
    {
        occlusionReady = sceneDepth = false;
        const bool ao = occlusionPrograms[0] && occlusionPrograms[1] && occlusionPrograms[2];
        if (!(ao || Enhancements().softParticles || Enhancements().waterShoreline) || !withDepth)
            return;
        gl.glActiveTexture(GL_TEXTURE0);
        gl.glGenTextures(4, occlusionTextures);
        gl.glGenFramebuffers(4, occlusionFramebuffers);
        for (int i = 0; i < (ao ? 4 : 1); ++i) {
            gl.glBindTexture(GL_TEXTURE_2D, occlusionTextures[i]);
            gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
            gl.glBindFramebuffer(GL_FRAMEBUFFER, occlusionFramebuffers[i]);
            if (i == 0) {
                gl.glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT32F, w, h, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
                gl.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, occlusionTextures[i], 0);
                gl.glDrawBuffer(GL_NONE);
                gl.glReadBuffer(GL_NONE);
            } else {
                gl.glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, w, h, 0, GL_RED, GL_UNSIGNED_BYTE, nullptr);
                gl.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, occlusionTextures[i], 0);
            }
            if (gl.glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
                EnhancementLog("LS3DF.ini %s: its targets cannot be made, drawing without",
                               ao ? "AmbientOcclusion" : Enhancements().softParticles ? "SoftParticles" : "WaterShoreline");
                ReleaseOcclusionTargets();
                return;
            }
        }
        sceneDepth = true;
        occlusionReady = ao;
    }
    // The reflection's framebuffer (LS3DF.ini WaterReflections): a colour texture and a depth of ReflectionSize.
    void MakeReflectionTargets(bool withDepth)
    {
        if (!Enhancements().waterReflections || !withDepth)
            return;
        const GLsizei w = static_cast<GLsizei>(ReflectionSize(present.BackBufferWidth));
        const GLsizei h = static_cast<GLsizei>(ReflectionSize(present.BackBufferHeight));
        gl.glActiveTexture(GL_TEXTURE0);
        gl.glGenTextures(1, &reflectionTexture);
        gl.glBindTexture(GL_TEXTURE_2D, reflectionTexture);
        gl.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_BGRA, GL_UNSIGNED_BYTE, nullptr);
        gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
        gl.glGenRenderbuffers(1, &reflectionDepth);
        gl.glBindRenderbuffer(GL_RENDERBUFFER, reflectionDepth);
        gl.glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h);
        gl.glGenFramebuffers(1, &reflectionFramebuffer);
        gl.glBindFramebuffer(GL_FRAMEBUFFER, reflectionFramebuffer);
        gl.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, reflectionTexture, 0);
        gl.glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, reflectionDepth);
        if (gl.glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            EnhancementLog("LS3DF.ini WaterReflections: the reflection's target cannot be made, drawing without");
            ReleaseReflectionTargets();
            return;
        }
        reflection = true;
    }
    void ReleaseReflectionTargets()
    {
        reflection = frameReflection = false;
        if (reflectionFramebuffer)
            gl.glDeleteFramebuffers(1, &reflectionFramebuffer), reflectionFramebuffer = 0;
        if (reflectionTexture)
            gl.glDeleteTextures(1, &reflectionTexture), reflectionTexture = 0;
        if (reflectionDepth)
            gl.glDeleteRenderbuffers(1, &reflectionDepth), reflectionDepth = 0;
    }
    void ReleaseSunMap()
    {
        sunMap = frameSunMap = false;
        if (sunMapFramebuffer)
            gl.glDeleteFramebuffers(1, &sunMapFramebuffer), sunMapFramebuffer = 0;
        if (sunMapTexture)
            gl.glDeleteTextures(1, &sunMapTexture), sunMapTexture = 0;
    }
    void ReleaseOcclusionTargets()
    {
        occlusionReady = sceneDepth = frameSceneDepth = false;
        if (occlusionFramebuffers[0]) {
            gl.glDeleteFramebuffers(4, occlusionFramebuffers);
            gl.glDeleteTextures(4, occlusionTextures);
        }
        for (int i = 0; i < 4; ++i)
            occlusionFramebuffers[i] = occlusionTextures[i] = 0;
    }
    // The scene's occlusion made and multiplied into the framebuffer that draws the frame. (DrawCommands
    // sets again all the state this changes: its caches start empty.)
    // `target`: the framebuffer the scene is drawn into (the back buffer's, or with RenderScale the scene's).
    void RunOcclusionPasses(const S_occlusion &o, GLuint target)
    {
        const GLsizei w = static_cast<GLsizei>(sceneWidth), h = static_cast<GLsizei>(sceneHeight);
        gl.glDisable(GL_SCISSOR_TEST);
        gl.glDisable(GL_DEPTH_TEST);
        gl.glDisable(GL_CULL_FACE);
        gl.glDisable(GL_BLEND);
        gl.glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
        gl.glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        gl.glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        gl.glViewport(0, 0, w, h);
        gl.glBindSampler(0, nearestSampler);
        gl.glBindSampler(1, nearestSampler);
        gl.glActiveTexture(GL_TEXTURE0);
        gl.glBindTexture(GL_TEXTURE_2D, occlusionTextures[0]);
        const auto pass = [&](GLuint into, GLuint program, GLuint source, float stepX, float stepY) {
            gl.glBindFramebuffer(GL_FRAMEBUFFER, into);
            gl.glActiveTexture(GL_TEXTURE1);
            gl.glBindTexture(GL_TEXTURE_2D, source);
            gl.glUseProgram(program);
            const S_occlusionUniforms u = OcclusionUniforms(o, sceneWidth, sceneHeight, stepX, stepY);
            gl.glBindBuffer(GL_UNIFORM_BUFFER, occlusionBuffer);
            gl.glBufferData(GL_UNIFORM_BUFFER, sizeof u, &u, GL_STREAM_DRAW);
            gl.glBindBufferRange(GL_UNIFORM_BUFFER, 2, occlusionBuffer, 0, sizeof u);
            gl.glDrawArrays(GL_TRIANGLES, 0, 3);
        };
        pass(occlusionFramebuffers[1], occlusionPrograms[0], occlusionTextures[2], 0, 0);
        pass(occlusionFramebuffers[2], occlusionPrograms[1], occlusionTextures[1], 1, 0);
        pass(occlusionFramebuffers[3], occlusionPrograms[1], occlusionTextures[2], 0, 1);
        gl.glEnable(GL_BLEND);
        gl.glBlendFunc(GL_DST_COLOR, GL_ZERO);
        pass(target, occlusionPrograms[2], occlusionTextures[3], 0, 0);
        gl.glDisable(GL_BLEND);
        gl.glBindBuffer(GL_UNIFORM_BUFFER, uniformBuffer);
    }

    // ---- the scene's targets (LS3DF.ini RenderScale, Sharpening): its texture, which the resampling reads, and
    // framebuffer, of SceneSize with a depth if the back buffer has one; with multisampling a framebuffer of as many
    // samples is drawn into and resolved into it.
    void MakeSceneTargets(bool withDepth)
    {
        if (!SceneScaleWanted() || !resampleProgram)
            return;
        UINT width, height;
        SceneSize(present.BackBufferWidth, present.BackBufferHeight, &width, &height);
        const GLsizei w = static_cast<GLsizei>(width), h = static_cast<GLsizei>(height);
        gl.glActiveTexture(GL_TEXTURE0);
        gl.glGenTextures(1, &sceneTexture);
        gl.glBindTexture(GL_TEXTURE_2D, sceneTexture);
        gl.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_BGRA, GL_UNSIGNED_BYTE, nullptr);
        gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
        gl.glGenFramebuffers(1, &sceneFramebuffer);
        gl.glBindFramebuffer(GL_FRAMEBUFFER, sceneFramebuffer);
        gl.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, sceneTexture, 0);
        bool ok = true;
        if (samples > 1) {
            ok = gl.glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
            gl.glGenFramebuffers(1, &sceneMultisampledFramebuffer);
            gl.glBindFramebuffer(GL_FRAMEBUFFER, sceneMultisampledFramebuffer);
            gl.glGenRenderbuffers(1, &sceneColor);
            gl.glBindRenderbuffer(GL_RENDERBUFFER, sceneColor);
            gl.glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA8, w, h);
            gl.glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, sceneColor);
        }
        if (withDepth) {
            gl.glGenRenderbuffers(1, &sceneDepthTarget);
            gl.glBindRenderbuffer(GL_RENDERBUFFER, sceneDepthTarget);
            if (samples > 1)
                gl.glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_DEPTH24_STENCIL8, w, h);
            else
                gl.glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, w, h);
            gl.glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, sceneDepthTarget);
        }
        if (!ok || gl.glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            EnhancementLog("LS3DF.ini RenderScale, Sharpening, Bloom, ToneCurve: the scene's targets cannot be made, drawing without");
            ReleaseSceneTargets();
            return;
        }
        sceneDrawFramebuffer = samples > 1 ? sceneMultisampledFramebuffer : sceneFramebuffer;
        sceneScaled = true;
        sceneWidth = width;
        sceneHeight = height;
        sceneCleared = false;
    }
    void ReleaseSceneTargets()
    {
        sceneScaled = false;
        for (GLuint *f : {&sceneFramebuffer, &sceneMultisampledFramebuffer})
            if (*f)
                gl.glDeleteFramebuffers(1, f), *f = 0;
        for (GLuint *r : {&sceneColor, &sceneDepthTarget})
            if (*r)
                gl.glDeleteRenderbuffers(1, r), *r = 0;
        if (sceneTexture)
            gl.glDeleteTextures(1, &sceneTexture), sceneTexture = 0;
        sceneDrawFramebuffer = 0;
    }
    // ---- the glow (LS3DF.ini Bloom): its targets (BloomSizes), each a texture and its framebuffer.
    void MakeBloomTargets()
    {
        if (!BloomWanted() || !sceneScaled || !bloomPrograms[0] || !bloomPrograms[1])
            return;
        bloomSizes = BloomSizes(sceneWidth, sceneHeight);
        gl.glActiveTexture(GL_TEXTURE0);
        gl.glGenTextures(bloomSizes.count, bloomTextures);
        gl.glGenFramebuffers(bloomSizes.count, bloomFramebuffers);
        for (int i = 0; i < bloomSizes.count; ++i) {
            gl.glBindTexture(GL_TEXTURE_2D, bloomTextures[i]);
            gl.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, static_cast<GLsizei>(bloomSizes.width[i]),
                            static_cast<GLsizei>(bloomSizes.height[i]), 0, GL_RGBA, GL_FLOAT, nullptr);
            gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
            gl.glBindFramebuffer(GL_FRAMEBUFFER, bloomFramebuffers[i]);
            gl.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, bloomTextures[i], 0);
            if (gl.glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
                EnhancementLog("LS3DF.ini Bloom: its targets cannot be made, drawing without");
                ReleaseBloomTargets();
                return;
            }
        }
        bloom = true;
    }
    void ReleaseBloomTargets()
    {
        bloom = false;
        if (bloomFramebuffers[0]) {
            gl.glDeleteFramebuffers(bloomSizes.count, bloomFramebuffers);
            gl.glDeleteTextures(bloomSizes.count, bloomTextures);
        }
        for (int i = 0; i < kBloomLevels; ++i)
            bloomFramebuffers[i] = bloomTextures[i] = 0;
    }
    // The finished scene's glow into bloomTextures[0]. (The scissor is off and every channel written, as RunScaled left
    // them.)
    void RunBloomPasses()
    {
        gl.glDisable(GL_DEPTH_TEST);
        gl.glDisable(GL_CULL_FACE);
        gl.glDisable(GL_BLEND);
        gl.glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
        gl.glDisable(GL_POLYGON_OFFSET_FILL);
        gl.glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        gl.glBindSampler(0, presentSampler);
        gl.glActiveTexture(GL_TEXTURE0);
        gl.glBindBuffer(GL_UNIFORM_BUFFER, resampleBuffer);
        const auto pass = [&](int level, bool up) {
            gl.glBindFramebuffer(GL_FRAMEBUFFER, bloomFramebuffers[level]);
            gl.glViewport(0, 0, static_cast<GLsizei>(bloomSizes.width[level]), static_cast<GLsizei>(bloomSizes.height[level]));
            gl.glBindTexture(GL_TEXTURE_2D, up ? bloomTextures[level + 1] : level ? bloomTextures[level - 1] : sceneTexture);
            gl.glUseProgram(bloomPrograms[up]);
            const S_bloomUniforms u = BloomUniforms(bloomSizes, sceneWidth, sceneHeight, level, up);
            gl.glBufferData(GL_UNIFORM_BUFFER, sizeof u, &u, GL_STREAM_DRAW);
            gl.glBindBufferRange(GL_UNIFORM_BUFFER, 2, resampleBuffer, 0, sizeof u);
            gl.glDrawArrays(GL_TRIANGLES, 0, 3);
        };
        for (int i = 0; i < bloomSizes.count; ++i)
            pass(i, false);
        gl.glEnable(GL_BLEND);
        gl.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        for (int i = bloomSizes.count - 2; i >= 0; --i)
            pass(i, true);
        gl.glDisable(GL_BLEND);
        gl.glBindBuffer(GL_UNIFORM_BUFFER, uniformBuffer);
    }

    bool MakeMultisampled(GLsizei w, GLsizei h, bool withDepth)
    {
        gl.glGenFramebuffers(1, &multisampledFramebuffer);
        gl.glBindFramebuffer(GL_FRAMEBUFFER, multisampledFramebuffer);
        gl.glGenRenderbuffers(1, &multisampledColor);
        gl.glBindRenderbuffer(GL_RENDERBUFFER, multisampledColor);
        gl.glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA8, w, h);
        gl.glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, multisampledColor);
        if (withDepth) {
            gl.glGenRenderbuffers(1, &multisampledDepth);
            gl.glBindRenderbuffer(GL_RENDERBUFFER, multisampledDepth);
            gl.glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_DEPTH24_STENCIL8, w, h);
            gl.glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, multisampledDepth);
        }
        return gl.glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    }
    void ReleaseMultisampled()
    {
        if (multisampledFramebuffer)
            gl.glDeleteFramebuffers(1, &multisampledFramebuffer), multisampledFramebuffer = 0;
        for (GLuint *r : {&multisampledColor, &multisampledDepth})
            if (*r)
                gl.glDeleteRenderbuffers(1, r), *r = 0;
    }

    // The back buffer into the window through the ramp's table. (Run sets again all the state this
    // changes: a frame's caches start empty.)
    void DrawThroughRamp(const D3DGAMMARAMP &ramp, const S_rectangle &picture, int windowHeight)
    {
        uint8_t texels[sizeof rampTexels];
        RampTexels(ramp, texels);
        gl.glActiveTexture(GL_TEXTURE1);
        gl.glBindTexture(GL_TEXTURE_2D, rampTexture);
        if (!rampLoaded || std::memcmp(texels, rampTexels, sizeof texels) != 0) {
            gl.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 256, 1, 0, GL_BGRA, GL_UNSIGNED_BYTE, texels);
            std::memcpy(rampTexels, texels, sizeof texels);
            rampLoaded = true;
        }
        gl.glActiveTexture(GL_TEXTURE0);
        gl.glBindTexture(GL_TEXTURE_2D, colorTarget);
        gl.glBindSampler(0, presentSampler);
        gl.glBindSampler(1, presentSampler);
        gl.glDisable(GL_BLEND);
        gl.glDisable(GL_DEPTH_TEST);
        gl.glDisable(GL_CULL_FACE);
        gl.glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
        gl.glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        gl.glUseProgram(presentProgram);
        gl.glViewport(picture.x, windowHeight - picture.y - picture.h, picture.w, picture.h);
        gl.glDrawArrays(GL_TRIANGLES, 0, 3);
    }

    bool MakeProgram()
    {
        program = LinkProgram(kFixedFunctionSource);
        if (!program)
            return false;
        gl.glUniformBlockBinding(program, gl.glGetUniformBlockIndex(program, "VertexUniforms"), 0);
        gl.glUniformBlockBinding(program, gl.glGetUniformBlockIndex(program, "PixelUniforms"), 1);
        gl.glUniform1i(gl.glGetUniformLocation(program, "texture0"), 0);
        gl.glUniform1i(gl.glGetUniformLocation(program, "texture1"), 1);
        gl.glUniform1i(gl.glGetUniformLocation(program, "texture2"), 2);
        gl.glUniform1i(gl.glGetUniformLocation(program, "texture3"), 3);
        gl.glUniform1i(gl.glGetUniformLocation(program, "texture4"), kNextFrameUnit);
        gl.glUniformBlockBinding(program, gl.glGetUniformBlockIndex(program, "ShadowUniforms"), 3);
        return true;
    }

    // A source's two stages as a program, in use (0: the reason is logged).
    GLuint LinkProgram(const char *source, const char *extraDefines = "")
    {
        const auto compile = [&](GLenum stage, const char *defines) -> GLuint {
            const GLuint shader = gl.glCreateShader(stage);
            const char *sources[3] = {defines, extraDefines, source};
            gl.glShaderSource(shader, 3, sources, nullptr);
            gl.glCompileShader(shader);
            GLint ok = 0;
            gl.glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
            if (!ok) {
                char log[2048] = {};
                gl.glGetShaderInfoLog(shader, sizeof log, nullptr, log);
                EnhancementLog("LS3DF.ini OpenGL: a shader does not compile: %s", log);
                Trace("shader: %s", log);
                gl.glDeleteShader(shader);
                return 0;
            }
            return shader;
        };
        const GLuint vs = compile(GL_VERTEX_SHADER, "#version 330 core\n#define GLSL\n#define VERTEX_STAGE\n");
        const GLuint ps = compile(GL_FRAGMENT_SHADER, "#version 330 core\n#define GLSL\n#define PIXEL_STAGE\n");
        if (!vs || !ps)
            return 0;
        const GLuint linked = gl.glCreateProgram();
        gl.glAttachShader(linked, vs);
        gl.glAttachShader(linked, ps);
        gl.glLinkProgram(linked);
        gl.glDeleteShader(vs);
        gl.glDeleteShader(ps);
        GLint ok = 0;
        gl.glGetProgramiv(linked, GL_LINK_STATUS, &ok);
        if (!ok) {
            char log[2048] = {};
            gl.glGetProgramInfoLog(linked, sizeof log, nullptr, log);
            EnhancementLog("LS3DF.ini OpenGL: the shaders do not link: %s", log);
            Trace("program: %s", log);
            gl.glDeleteProgram(linked);
            return 0;
        }
        gl.glUseProgram(linked);
        return linked;
    }

    void ApplyKey(const S_pipelineKey &key)
    {
        if (key.alphaToCoverage)
            gl.glEnable(GL_SAMPLE_ALPHA_TO_COVERAGE);
        else
            gl.glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
        if (key.blend) {
            gl.glEnable(GL_BLEND);
            gl.glBlendFunc(BlendFactor(key.srcBlend), BlendFactor(key.dstBlend));
        } else {
            gl.glDisable(GL_BLEND);
        }
        gl.glColorMask((key.writeMask & 1) != 0, (key.writeMask & 2) != 0, (key.writeMask & 4) != 0, (key.writeMask & 8) != 0);
        // (OpenGL writes depth only with its test on, as a Direct3D device with ZENABLE does.)
        if (key.depthTest)
            gl.glEnable(GL_DEPTH_TEST);
        else
            gl.glDisable(GL_DEPTH_TEST);
        gl.glDepthMask(key.depthWrite != 0);
        gl.glDepthFunc(GL_NEVER + (key.depthFunc - D3DCMP_NEVER));
        if (key.cull == D3DCULL_NONE) {
            gl.glDisable(GL_CULL_FACE);
        } else {
            gl.glEnable(GL_CULL_FACE);
            gl.glCullFace(key.cull == D3DCULL_CCW ? GL_BACK : GL_FRONT);
        }
        gl.glPolygonMode(GL_FRONT_AND_BACK, key.fill == D3DFILL_WIREFRAME ? GL_LINE : GL_FILL);
        if (key.zbias) {
            // Direct3D 8's ZBIAS n (0 - 16), as its runtime draws it (Windows' d3d8.dll and dgVoodoo's,
            // measured): nearer by (n + 2) / 8 of the triangle's depth slope, which keeps a decal on sloping
            // ground in front of it, and by about 2n steps of 2^-24. (OpenGL's step is the driver's own: n
            // of them already measure 2n of those or more, so n stays.)
            gl.glEnable(GL_POLYGON_OFFSET_FILL);
            gl.glEnable(GL_POLYGON_OFFSET_LINE);
            gl.glPolygonOffset(-(static_cast<float>(key.zbias) + 2.0f) / 8.0f, -static_cast<float>(key.zbias));
        } else {
            gl.glDisable(GL_POLYGON_OFFSET_FILL);
            gl.glDisable(GL_POLYGON_OFFSET_LINE);
        }
    }

    // The vertex format at this draw's start in the frame's vertices.
    void SetAttributes(const S_layout &layout, uint32_t stride, uint32_t start, bool newLayout)
    {
        if (newLayout) {
            for (GLuint i = 0; i < 6; ++i)
                gl.glDisableVertexAttribArray(i);
            for (const S_layout::S_attribute &a : layout.attributes)
                gl.glEnableVertexAttribArray(a.location);
        }
        for (const S_layout::S_attribute &a : layout.attributes) {
            GLint size = 3;
            GLenum type = GL_FLOAT;
            GLboolean normalized = GL_FALSE;
            switch (a.format) {
            case EL_FLOAT1: size = 1; break;
            case EL_FLOAT2: size = 2; break;
            case EL_FLOAT3: size = 3; break;
            case EL_FLOAT4: size = 4; break;
            case EL_COLOR: size = 4, type = GL_UNSIGNED_BYTE, normalized = GL_TRUE; break;
            case EL_UBYTE4: size = 4, type = GL_UNSIGNED_BYTE; break;
            case EL_SHORT2: size = 2, type = GL_SHORT; break;
            case EL_SHORT4: size = 4, type = GL_SHORT; break;
            }
            gl.glVertexAttribPointer(a.location, size, type, normalized, static_cast<GLsizei>(stride),
                                     reinterpret_cast<const void *>(static_cast<uintptr_t>(start) + a.offset));
        }
    }

    GLuint Sampler(const S_samplerKey &key)
    {
        auto s = samplers.find(key);
        if (s != samplers.end())
            return s->second;
        GLuint sampler = 0;
        gl.glGenSamplers(1, &sampler);
        const bool minLinear = key.minFilter >= D3DTEXF_LINEAR;
        const GLint minFilter = key.mipFilter == D3DTEXF_NONE    ? (minLinear ? GL_LINEAR : GL_NEAREST)
                                : key.mipFilter == D3DTEXF_LINEAR ? (minLinear ? GL_LINEAR_MIPMAP_LINEAR : GL_NEAREST_MIPMAP_LINEAR)
                                                                  : (minLinear ? GL_LINEAR_MIPMAP_NEAREST : GL_NEAREST_MIPMAP_NEAREST);
        gl.glSamplerParameteri(sampler, GL_TEXTURE_MIN_FILTER, minFilter);
        gl.glSamplerParameteri(sampler, GL_TEXTURE_MAG_FILTER, key.magFilter >= D3DTEXF_LINEAR ? GL_LINEAR : GL_NEAREST);
        gl.glSamplerParameteri(sampler, GL_TEXTURE_WRAP_S, Address(key.addressU));
        gl.glSamplerParameteri(sampler, GL_TEXTURE_WRAP_T, Address(key.addressV));
        gl.glSamplerParameterf(sampler, GL_TEXTURE_LOD_BIAS, key.lodBias / 256.0f);
        if (anisotropic && (key.minFilter == D3DTEXF_ANISOTROPIC || key.magFilter == D3DTEXF_ANISOTROPIC) && key.anisotropy > 1)
            gl.glSamplerParameterf(sampler, GL_TEXTURE_MAX_ANISOTROPY, static_cast<float>(key.anisotropy));
        samplers[key] = sampler;
        return sampler;
    }

    SDL_Window *window = nullptr;
    bool ownWindow = false;
    SDL_GLContext context = nullptr;
    D3DPRESENT_PARAMETERS present = {};
    bool s3tc = false, anisotropic = false;
    GLuint program = 0, vao = 0, vertexBuffer = 0, indexBuffer = 0, uniformBuffer = 0, whiteTexture = 0;
    bool streaming = false;                 // LS3DF.ini OpenGLStreaming, and the driver has what it needs
    size_t streamCapacity[3] = {};          // a region's bytes: vertices, indices, uniform blocks
    GLsync streamFences[kStreamRegions] = {};
    int streamRegion = 0;
    size_t vertexBase = 0, indexBase = 0, uniformBase = 0;  // this job's region in each buffer
    GLuint framebuffer = 0, colorTarget = 0, depthTarget = 0;
    GLuint multisampledFramebuffer = 0, multisampledColor = 0, multisampledDepth = 0;
    GLuint drawFramebuffer = 0;         // what a frame draws into: the multisampled one if there is one
    // LS3DF.ini RenderScale, Sharpening: the scene's targets (MakeSceneTargets) and what resamples them.
    GLuint sceneFramebuffer = 0, sceneTexture = 0, sceneMultisampledFramebuffer = 0, sceneColor = 0, sceneDepthTarget = 0;
    GLuint sceneDrawFramebuffer = 0;    // what the scene draws into: the multisampled one if there is one
    GLuint resampleProgram = 0, resampleBuffer = 0;
    // LS3DF.ini Bloom: the glow's targets (MakeBloomTargets), and its passes down and up.
    GLuint bloomPrograms[2] = {}, bloomTextures[kBloomLevels] = {}, bloomFramebuffers[kBloomLevels] = {};
    S_bloomSizes bloomSizes = {};
    bool sceneCleared = false;
    GLuint presentProgram = 0, rampTexture = 0, presentSampler = 0;
    GLuint occlusionPrograms[3] = {}, occlusionBuffer = 0, nearestSampler = 0;
    GLuint occlusionTextures[4] = {}, occlusionFramebuffers[4] = {};    // the depth alone, the raw occlusion, two blurred
    bool occlusionReady = false;
    bool frameSceneDepth = false;       // this frame's scene depth was drawn (occlusionTextures[0])
    GLuint sunMapTexture = 0, sunMapFramebuffer = 0, shadowBuffer = 0;  // LS3DF.ini SunShadows
    bool frameSunMap = false;           // this frame's casters are in the sun's shadow map
    GLuint reflectionFramebuffer = 0, reflectionTexture = 0, reflectionDepth = 0;   // LS3DF.ini WaterReflections
    bool frameReflection = false;       // this frame's reflection is drawn
    size_t frameVertexStride = 0, framePixelStride = 0, framePixelStart = 0;
    uint8_t rampTexels[1024] = {};
    bool rampLoaded = false;
    GLint uniformAlignment = 256;
    std::vector<uint8_t> uniformBytes;
    std::map<S_samplerKey, GLuint> samplers;
};

}  // namespace

Device *OpenGlDevice()
{
    static Device *device;
    if (!device) {
        static RendererOpenGL renderer;
        device = fixed::MakeDevice(&renderer);
    }
    return device;
}

}  // namespace ls3d::gfx
