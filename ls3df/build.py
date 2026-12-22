"""Builds the LS3DF.dll port (x86, MSVC; x64 with --arch x64).

Usage: python build.py [dll] [check] [check64] [gcc] [test] [--debug] [--m32] [--only SUBSTR] [--arch x64]
  dll    (default) compile everything and link build/msvc/LS3DF.dll with ls3df.def
  --arch x64  the same for 64-bit Windows, into build/msvc_x64 and %TEMP%\\ls3df_build_x64: only the
         portable backends (LS3D_PORTABLE: no Direct3D 8, DirectSound, DirectInput, Bink or DirectShow),
         the dependencies from deps\\<name>-x64 (their headers from -x86 when it is missing), and
         ls3df.def's exports by the names x64 gives them (matched by their undecorated forms)
  check  compile every translation unit, no link (fast syntax/type check while porting)
  check64  compile every source and header for x86-64 with Clang (%CLANG%, PATH or LLVM's install),
         syntax only: the 64-bit build's own layouts (src/core/layout.h)
  gcc    compile with %CXX% (default g++) and the POSIX platform, link build/gcc/libls3df.so (the
         portable backends only; --m32 for a 32-bit build). With MinGW it checks the POSIX side on
         Windows (LS3D_FORCE_POSIX, MSVC's own C library names refused) and links
         build/gcc*/LS3DF.dll, which is not a drop-in.
  test   build tests/*.cpp into build/<name>.exe
Intermediate files go to %TEMP%\\ls3df_build: a synced source folder (Google Drive, OneDrive) locks
freshly written files while it uploads them, which breaks cl and link.
Needs Visual Studio with the C++ x86 tools (found with vswhere) and MinGW's dlltool (%DLLTOOL%, PATH
or a common install) for the import libraries of lib/*.def.
"""
import hashlib
import os
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(ROOT, "src")
VSWHERE = r"C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe"
# The target: x86 (the reference) or x64 (--arch x64, only the portable backends).
ARCH = sys.argv[sys.argv.index("--arch") + 1] if "--arch" in sys.argv else "x86"
if ARCH not in ("x86", "x64"):
    sys.exit("--arch: x86 or x64")
WORK = os.path.join(tempfile.gettempdir(), "ls3df_build" + ("" if ARCH == "x86" else "_" + ARCH))
LIBS = ["kernel32.lib", "user32.lib", "gdi32.lib", "ole32.lib", "winmm.lib", "version.lib", "advapi32.lib",
        "dinput8.lib", "dxguid.lib", "dsound.lib", "strmiids.lib"]
# Import libraries made from lib/*.def (binkw32, d3d8, vorbisfile, rw_data): MSVC's lib.exe cannot keep
# the leading underscore of decorated __stdcall export names ("_BinkOpen@8"), MinGW dlltool can.
IMPORT_DEFS = ["binkw32", "d3d8", "rw_data", "vorbisfile"]
# Where to look for it: %DLLTOOL%, PATH, then common 32-bit MinGW installs (MSYS2, Nim's own).
DLLTOOL_PATHS = [r"C:\msys64\mingw32\bin\dlltool.exe", r"C:\mingw32\bin\dlltool.exe",
                 r"C:\nim-2.2.6\dist\mingw32\bin\dlltool.exe"]
def dep_dir(name):
    """deps\\<name>-<arch> next to the checkout; for x64, the x86 one when there is no x64 one (its headers
    compile the same; its libraries are not copied)."""
    deps = os.path.join(os.path.dirname(ROOT), "deps")
    own = os.path.join(deps, "%s-%s" % (name, ARCH))
    return own if ARCH == "x86" or os.path.exists(own) else os.path.join(deps, name + "-x86")


# OpenAL Soft, 32-bit (the sound device's OpenAL backend, docs/sound_device.md): %OPENAL_DIR%, else
# deps\openal-soft-x86 next to the checkout. Its headers are needed to compile; its library
# (bin\OpenAL32.dll) is copied next to the DLL and the tests as soft_oal.dll, which the backend loads
# at run time.
OPENAL_DIR = os.environ.get("OPENAL_DIR") or dep_dir("openal-soft")


def openal_include():
    inc = os.path.join(OPENAL_DIR, "include")
    if not os.path.exists(os.path.join(inc, "AL", "alext.h")):
        sys.exit("OpenAL Soft not found in %s: set OPENAL_DIR to an OpenAL Soft (1.23 or later) 32-bit "
                 "install or binary release (include\\AL, bin\\OpenAL32.dll); see docs/sound_device.md" % OPENAL_DIR)
    return inc


def copy_openal(folder):
    """soft_oal.dll into `folder` (from a built install, or a binary release's bin\\Win32)."""
    for dll in (os.path.join(OPENAL_DIR, "bin", "OpenAL32.dll"), os.path.join(OPENAL_DIR, "bin", "Win32", "soft_oal.dll")):
        if os.path.exists(dll):
            shutil.copyfile(dll, os.path.join(folder, "soft_oal.dll"))
            return


# FFmpeg 7.1, 32-bit shared (the video device's FFmpeg backend, docs/video_device.md): %FFMPEG_DIR%,
# else deps\ffmpeg-x86 next to the checkout. Its headers are needed to compile; its DLLs (bin\*.dll)
# are copied next to the DLL and the tests, and the backend loads them at run time.
FFMPEG_DIR = os.environ.get("FFMPEG_DIR") or dep_dir("ffmpeg")
FFMPEG_DLLS = ["avutil-59.dll", "avcodec-61.dll", "avformat-61.dll", "swscale-8.dll", "swresample-5.dll"]


def ffmpeg_include():
    inc = os.path.join(FFMPEG_DIR, "include")
    if not os.path.exists(os.path.join(inc, "libavformat", "avformat.h")):
        sys.exit("FFmpeg not found in %s: set FFMPEG_DIR to a 32-bit FFmpeg 7.1 shared build (include\\lib*, "
                 "bin\\*.dll); see docs/video_device.md" % FFMPEG_DIR)
    return inc


# SDL 3, 32-bit (the platform's and the input device's SDL3 backends, docs/platform.md): %SDL3_DIR%,
# else deps\sdl3-x86 next to the checkout. Its headers are needed to compile; its library
# (bin\SDL3.dll) is copied next to the DLL and the tests, and the backends load it at run time.
SDL3_DIR = os.environ.get("SDL3_DIR") or dep_dir("sdl3")


# libogg and libvorbis, x64 only (vorbisfile.dll, which LS3DF imports, with ogg.dll and vorbis.dll; the x86 build uses
# the game's): %VORBIS_DIR%, else deps\\vorbis-x64 next to the checkout (bin\\*.dll).
VORBIS_DIR = os.environ.get("VORBIS_DIR") or os.path.join(os.path.dirname(ROOT), "deps", "vorbis-" + ARCH)


def sdl3_include():
    inc = os.path.join(SDL3_DIR, "include")
    if not os.path.exists(os.path.join(inc, "SDL3", "SDL.h")):
        sys.exit("SDL3 not found in %s: set SDL3_DIR to a 32-bit SDL 3 install or development release "
                 "(include\\SDL3, bin\\SDL3.dll); see docs/platform.md" % SDL3_DIR)
    return inc


# The SDL_GPU render backend's shaders (src/gfx/sdlgpu/shaders, docs/render_device.md), compiled by
# dxc into WORK\generated\sdlgpu_shaders.h: DXIL for Direct3D 12 with the Windows SDK's dxc (it
# signs them with its dxil.dll), SPIR-V for Vulkan with the Vulkan SDK's (%VULKAN_SDK%). A missing
# compiler leaves that format out (the backend then offers only the other).
GENERATED = os.path.join(WORK, "generated")
SHADERS = os.path.join(SRC, "gfx", "sdlgpu", "shaders")
SHADER_ENTRIES = [("fixed_function.hlsl", "VSMain", "vs_6_0", "kFixedFunctionVS"),
                  ("fixed_function.hlsl", "PSMain", "ps_6_0", "kFixedFunctionPS"),
                  ("present.hlsl", "VSMain", "vs_6_0", "kPresentVS"),
                  ("present.hlsl", "PSMain", "ps_6_0", "kPresentPS"),
                  ("occlusion.hlsl", "VSMain", "vs_6_0", "kOcclusionVS"),
                  ("occlusion.hlsl", "PSOcclusion", "ps_6_0", "kOcclusionPS"),
                  ("occlusion.hlsl", "PSBlur", "ps_6_0", "kOcclusionBlurPS"),
                  ("occlusion.hlsl", "PSApply", "ps_6_0", "kOcclusionApplyPS"),
                  ("resample.hlsl", "VSMain", "vs_6_0", "kResampleVS"),
                  ("resample.hlsl", "PSMain", "ps_6_0", "kResamplePS"),
                  ("bloom.hlsl", "VSMain", "vs_6_0", "kBloomVS"),
                  ("bloom.hlsl", "PSDown", "ps_6_0", "kBloomDownPS"),
                  ("bloom.hlsl", "PSUp", "ps_6_0", "kBloomUpPS")]


def windows_sdk_dxc():
    root = os.path.join(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)"), "Windows Kits", "10", "bin")
    if not os.path.isdir(root):
        return None
    for version in sorted(os.listdir(root), reverse=True):
        exe = os.path.join(root, version, "x64", "dxc.exe")
        if os.path.exists(exe):
            return exe
    return None


def vulkan_sdk_dxc():
    sdk = os.environ.get("VULKAN_SDK")
    if not sdk:
        try:                            # (set by its installer for new sessions only)
            import winreg
            key = winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE,
                                 r"SYSTEM\CurrentControlSet\Control\Session Manager\Environment")
            sdk = winreg.QueryValueEx(key, "VULKAN_SDK")[0]
        except (ImportError, OSError):   # (no registry off Windows)
            sdk = None
    if sdk:
        for exe in (os.path.join(sdk, "Bin", "dxc.exe"), os.path.join(sdk, "bin", "dxc")):
            if os.path.exists(exe):
                return exe
    if os.name == "nt":
        return None
    # Off Windows: $DXC, else a dxc on the PATH (Microsoft's Linux release, Debian's directx-shader-compiler).
    return os.environ.get("DXC") or shutil.which("dxc")


# The SPIR-V shaders as a build with the Vulkan SDK's dxc made them, kept in the tree for the builds without one
# (Ubuntu 24.04 has no dxc package, Microsoft's Linux release is x86_64 only, and SPIR-V is the same on every CPU):
# <name>Spirv.bin, and stamp.txt, the SHA-256 of the shader sources they were made from. A build with dxc remakes them
# when the sources changed; a build without uses them only while the stamp matches.
SPIRV_KEPT = os.path.join(SRC, "gfx", "sdlgpu", "spirv")


def shader_sources_hash():
    h = hashlib.sha256()
    for f in sorted(os.listdir(SHADERS)):
        h.update(f.encode() + b"\0" + open(os.path.join(SHADERS, f), "rb").read().replace(b"\r\n", b"\n") + b"\0")
    return h.hexdigest()


def build_shaders():
    """WORK/generated/sdlgpu_shaders.h (remade when a shader is newer); False on a compile error."""
    os.makedirs(GENERATED, exist_ok=True)
    header = os.path.join(GENERATED, "sdlgpu_shaders.h")
    sources = [os.path.join(SHADERS, f) for f in os.listdir(SHADERS)] if os.path.isdir(SHADERS) else []
    newest = max([os.path.getmtime(f) for f in sources + [os.path.abspath(__file__)]] or [0])
    if os.path.exists(header) and os.path.getmtime(header) >= newest:
        return True
    compilers = [("Dxil", windows_sdk_dxc(), []), ("Spirv", vulkan_sdk_dxc(), ["-spirv", "-fspv-target-env=vulkan1.0"])]
    stamp = os.path.join(SPIRV_KEPT, "stamp.txt")
    current = shader_sources_hash()
    kept = os.path.exists(stamp) and open(stamp).read().strip() == current
    if not compilers[1][1]:
        print("shaders: no dxc for SPIR-V (VULKAN_SDK, DXC, PATH): %s" % (
            "the kept SPIR-V (gfx/sdlgpu/spirv)" if kept else
            "the kept SPIR-V is of other shader sources, none used: SDL_GPU will not draw with Vulkan"))
    lines = ["// Generated by build.py from src/gfx/sdlgpu/shaders: do not edit.", "#pragma once", "",
             "#include <cstddef>", "#include <cstdint>", ""]
    ok = True
    for suffix, dxc, extra in compilers:
        for source, entry, profile, name in SHADER_ENTRIES:
            data = b""
            if dxc:
                out = os.path.join(GENERATED, "%s%s.bin" % (name, suffix))
                # (fixed_function.hlsl: each entry point with its own stage alone, as OpenGL compiles it.)
                stage = (["-D", "VERTEX_STAGE" if profile.startswith("vs") else "PIXEL_STAGE"]
                         if source == "fixed_function.hlsl" else [])
                r = subprocess.run([dxc, "-nologo", *extra, *stage, "-T", profile, "-E", entry, "-O3", "-Fo", out,
                                    os.path.join(SHADERS, source)], capture_output=True, text=True)
                if r.returncode != 0:
                    print("dxc %s %s:\n%s" % (source, entry, r.stdout + r.stderr))
                    ok = False
                    continue
                data = open(out, "rb").read()
                if suffix == "Spirv" and not kept:
                    os.makedirs(SPIRV_KEPT, exist_ok=True)
                    shutil.copyfile(out, os.path.join(SPIRV_KEPT, "%sSpirv.bin" % name))
            elif suffix == "Spirv" and kept:
                data = open(os.path.join(SPIRV_KEPT, "%sSpirv.bin" % name), "rb").read()
            lines.append("inline const uint8_t %s%s[] = {%s};" % (
                name, suffix, ", ".join(str(b) for b in data) if data else "0"))
            lines.append("inline const size_t %s%sSize = %d;" % (name, suffix, len(data)))
    # The sources themselves, for the OpenGL driver to compile (a terminating 0).
    for source, name in (("fixed_function.hlsl", "kFixedFunctionSource"), ("present.hlsl", "kPresentSource"), ("occlusion.hlsl", "kOcclusionSource"),
                         ("resample.hlsl", "kResampleSource"),
                         ("bloom.hlsl", "kBloomSource")):
        text = open(os.path.join(SHADERS, source), "rb").read().replace(b"\r\n", b"\n") + b"\0"
        lines.append("inline const char %s[] = {%s};" % (name, ", ".join(str(c) for c in text)))
    if ok and compilers[1][1] and not kept:
        with open(stamp, "w", newline="\n") as fh:
            fh.write(current + "\n")
        print("shaders: the kept SPIR-V (gfx/sdlgpu/spirv) remade for the changed sources: commit it")
    if ok:
        open(header, "w").write("\n".join(lines) + "\n")
    return ok


def copy_libraries(folder):
    """The run-time libraries of the optional backends (OpenAL Soft, FFmpeg, SDL3) into `folder` (not another
    arch's: an x64 build without deps\\*-x64 gets none)."""
    if ARCH != "x86" and not all(d.rstrip("\\/").endswith("-" + ARCH) for d in (OPENAL_DIR, FFMPEG_DIR, SDL3_DIR)):
        print("no x64 OpenAL Soft, FFmpeg and SDL3 in deps\\*-x64: their DLLs are not copied")
        return
    copy_openal(folder)
    dlls = [os.path.join(FFMPEG_DIR, "bin", name) for name in FFMPEG_DLLS]
    dlls += [os.path.join(SDL3_DIR, "bin", "SDL3.dll"), os.path.join(SDL3_DIR, "lib", ARCH, "SDL3.dll")]
    if ARCH != "x86":
        # (The game's vorbisfile.dll and its ogg.dll and vorbis.dll are 32-bit: x64 brings its own.)
        dlls += [os.path.join(VORBIS_DIR, "bin", name) for name in ("ogg.dll", "vorbis.dll", "vorbisfile.dll")]
    for dll in dlls:
        if os.path.exists(dll):
            shutil.copyfile(dll, os.path.join(folder, os.path.basename(dll)))


def sources(only=None, platform="win32"):
    """The sources of a build: "win32" (the reference DLL) leaves out the POSIX platform; "posix" leaves
    out the Win32 platform and the reference build's own backends."""
    skip = POSIX_ONLY if platform == "win32" else WINDOWS_ONLY + REFERENCE_ONLY
    if ARCH != "x86":
        skip += REFERENCE_ONLY
    elif platform == "win32":
        skip += PORTABLE_ONLY
    out = []
    for d, _, files in os.walk(SRC):
        for f in files:
            if f.endswith(".cpp"):
                p = os.path.join(d, f)
                rel = os.path.relpath(p, SRC).replace("\\", "/")
                if rel.startswith(skip):
                    continue
                if not only or only in p.replace("\\", "/"):
                    out.append(p)
    return sorted(out)


def find_vcvars():
    if os.path.exists(VSWHERE):
        r = subprocess.run([VSWHERE, "-latest", "-products", "*", "-requires",
                            "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property",
                            "installationPath"], capture_output=True, text=True)
        for path in r.stdout.splitlines():
            bat = os.path.join(path.strip(), r"VC\Auxiliary\Build\vcvars%s.bat" % ("32" if ARCH == "x86" else "64"))
            if path.strip() and os.path.exists(bat):
                return bat
    return None


_env = None


def msvc_env():
    """The environment vcvars32.bat sets up (computed once)."""
    global _env
    if _env is None:
        bat = find_vcvars()
        if not bat:
            sys.exit("msvc: Visual Studio with the C++ x86 tools not found")
        r = subprocess.run(f'"{bat}" >nul 2>nul && set', shell=True, capture_output=True, text=True)
        env = dict(line.split("=", 1) for line in r.stdout.splitlines() if "=" in line)
        path = env.get("PATH") or env.get("Path", "")
        for tool in ("cl", "link"):
            env["_" + tool.upper()] = shutil.which(tool, path=path) or tool
        _env = env                      # complete before other threads can see it
    return _env


def msvc_tool(name):
    """A Visual Studio tool on vcvars' PATH (undname, dumpbin)."""
    env = msvc_env()
    return shutil.which(name, path=env.get("PATH") or env.get("Path", "")) or name


def tool(name):
    return msvc_env()["_" + name.upper()]


def cflags(debug):
    return ["/nologo", "/c", "/EHsc", "/std:c++17", "/W4", "/permissive-", "/MT" + ("d" if debug else ""),
            "/D_CRT_SECURE_NO_WARNINGS", "/DWIN32_LEAN_AND_MEAN", "/DNOMINMAX", "/DLS3D_API=", "/Zi",
            "/Od" if debug else "/O2", "/DNDEBUG" if not debug else "/D_DEBUG",
            "/wd4100",                      # unreferenced parameters (interface methods)
            "/I" + SRC, "/I" + os.path.join(ROOT, "include"), "/I" + openal_include(), "/I" + ffmpeg_include(),
            "/I" + sdl3_include(), "/I" + GENERATED]


# The device seams (docs/render_device.md, sound_device.md, input_device.md, video_device.md): only a
# backend and the API declarations may name the API's interfaces or include them; the rest of the
# engine draws through gfx::Device, plays sound through audio::Device, reads input through
# input::Device and plays videos through video::Device.
SEAMS = [
    ("the Direct3D 8 backend", ("dx/", "gfx/d3d8/"),
     re.compile(r'#include "dx/d3d8\.h"|#include "gfx/d3d8/|\bIDirect3D\w*8\b|\bg_pD3D\b|\bg_pDevice\b')),
    ("the DirectSound backend", ("dx/", "audio/dsound/"),
     re.compile(r'#include <dsound\.h>|#include "audio/dsound/|\bIDirectSound\w*|\bIKsPropertySet\b|'
                r'\bLPDIRECTSOUND\w*|\bDirectSound(Create8|Enumerate\w*)\b')),
    ("the OpenAL backend", ("audio/openal/",),
     re.compile(r'#include <AL/|#include "audio/openal/|\balc?[A-Z]\w*\s*\(|\bEAX(Set|Get)\b')),
    ("the FFmpeg backend", ("video/ffmpeg/",),
     re.compile(r'#include <lib(avcodec|avformat|avutil|swscale|swresample)/|#include "video/ffmpeg/|'
                r'\b(av|avcodec|avformat|sws|swr)_\w+\s*\(|\bAV[A-Z][A-Za-z]+\b')),
    ("the SDL3 backends", ("platform/sdl3/", "input/sdl3/", "gfx/sdlgpu/", "gfx/fixed/", "gfx/opengl/"),
     re.compile(r'#include <SDL3/|#include "platform/sdl3/|\bSDL_[A-Za-z]\w*\s*\(')),
    ("the OpenGL backend", ("gfx/opengl/",),
     re.compile(r'#include "gfx/opengl/gfx|\bgl[A-Z]\w*\s*\(')),
    ("the DirectInput backend", ("dx/", "input/dinput/"),
     re.compile(r'#include <dinput\.h>|#include "input/dinput/|\bIDirectInput\w*|\bLPDIRECTINPUT\w*|'
                r'\bDirectInput8Create\b')),
    # Bink and DirectShow (with the DirectShow base classes, src/dshow, part of the video backend).
    ("the Windows video backend", ("dx/", "external/", "dshow/", "video/win32/"),
     re.compile(r'#include <dshow\.h>|#include "external/bink\.h"|#include "dshow/|#include "video/win32/|'
                r'\bBink[A-Z]\w*\s*\(|\b(IGraphBuilder|IMediaControl|IMediaSeeking|IBasicAudio|IMediaEvent|'
                r'CTextureRenderer)\b')),
    # The window, its messages, the cursor, time, threads, locks and events (docs/platform.md). (The
    # DirectShow base classes keep theirs: they belong to the video backend.)
    ("the Win32 platform", ("platform/win32/", "dshow/"),
     re.compile(r'#include <mmsystem\.h>|\b(timeGetTime|GetTickCount|Sleep|CreateWindowExA|RegisterClassExA|'
                r'DefWindowProcA|PeekMessageA|DispatchMessageA|TranslateMessage|IsDialogMessageA|WaitMessage|'
                r'SetWindowTextA|SetFocus|UpdateWindow|GetWindowRect|GetSystemMetrics|ClipCursor|SetCursorPos|'
                r'SystemParametersInfoA|PostQuitMessage|GetForegroundWindow|IsChild|LoadMenuA|LoadCursorA|'
                r'GetStockObject|GetDesktopWindow|VkKeyScanA|MapVirtualKeyA|CreateThread|SuspendThread|'
                r'ResumeThread|TerminateThread|SetThreadPriority|WaitForSingleObject|InitializeCriticalSection|'
                r'DeleteCriticalSection|EnterCriticalSection|LeaveCriticalSection|CreateEventA|CloseHandle|'
                r'MsgWaitForMultipleObjects)\s*\(')),
    # Its POSIX counterpart.
    ("the POSIX platform", ("platform/posix/", "platform/module.h"),
     re.compile(r'#include <(pthread|dlfcn)\.h>|\b(pthread_\w+|dlopen|dlsym|dlclose)\s*\(')),
]


def check_seams():
    """Lines outside the backends that use what only a backend may (printed); True when none."""
    bad = []
    for d, _, files in os.walk(SRC):
        for f in files:
            path = os.path.join(d, f)
            rel = os.path.relpath(path, SRC).replace("\\", "/")
            if not f.endswith((".cpp", ".h")):
                continue
            lines = list(enumerate(open(path, encoding="utf-8", errors="replace"), 1))
            for name, allowed, pattern in SEAMS:
                if rel.startswith(allowed):
                    continue
                for n, line in lines:
                    if pattern.search(line.split("//", 1)[0]):   # (comments may name them)
                        bad.append("%s(%d): uses %s: %s" % (rel, n, name, line.strip()))
    for line in bad:
        print(line)
    return not bad


def compile_one(src, debug):
    rel = os.path.relpath(src, SRC)
    obj = os.path.join(WORK, "obj", re.sub(r"[\\/]", "_", rel)[:-4] + ".obj")
    pdb = os.path.join(WORK, "obj", "ls3df.pdb")
    cmd = [tool("cl"), *cflags(debug), "/FS", "/Fd" + pdb, "/Fo" + obj, src]
    r = subprocess.run(cmd, capture_output=True, text=True, env=msvc_env())
    text = "\n".join(l for l in (r.stdout + r.stderr).splitlines()
                     if l.strip() and l.strip() != os.path.basename(src))
    return src, obj, r.returncode == 0, text


def compile_all(debug, only=None):
    os.makedirs(os.path.join(WORK, "obj"), exist_ok=True)
    if not build_shaders():
        print("shaders: ERRORS")
        return False, []
    srcs = sources(only)
    ok = True
    objs = []
    with ThreadPoolExecutor(max(2, os.cpu_count() or 4)) as ex:
        for src, obj, good, text in ex.map(lambda s: compile_one(s, debug), srcs):
            if text:
                print(text)
            ok &= good
            objs.append(obj)
    print("compiled %d files: %s" % (len(srcs), "ok" if ok else "ERRORS"))
    return ok, objs


def import_libs():
    """WORK/<name>.lib for each lib/<name>.def (remade when the .def is newer)."""
    if ARCH != "x86":
        return import_libs_x64()
    dlltool = (os.environ.get("DLLTOOL") or shutil.which("dlltool")
               or next((p for p in DLLTOOL_PATHS if os.path.exists(p)), None))
    out = []
    for name in IMPORT_DEFS:
        src = os.path.join(ROOT, "lib", name + ".def")
        lib = os.path.join(WORK, name + ".lib")
        if not os.path.exists(lib) or os.path.getmtime(lib) < os.path.getmtime(src):
            if not dlltool:
                sys.exit("import libraries: MinGW dlltool not found (set DLLTOOL to its path)")
            os.makedirs(WORK, exist_ok=True)
            subprocess.run([dlltool, "-m", "i386", "-d", src, "-l", lib], check=True)
        out.append(lib)
    return out


def import_libs_x64():
    """x64's import libraries of rw_data and vorbisfile (lib.exe: x64 has no decorated __stdcall names, so
    _dtaOpen@8 is dtaOpen). Binkw32 and d3d8 belong to the reference backends."""
    out = []
    for name in ("rw_data", "vorbisfile"):
        src = os.path.join(ROOT, "lib", name + ".def")
        lib = os.path.join(WORK, name + ".lib")
        if not os.path.exists(lib) or os.path.getmtime(lib) < os.path.getmtime(src):
            os.makedirs(WORK, exist_ok=True)
            plain = os.path.join(WORK, name + ".def")
            # (dlltool's "dtaOpen@8 == _dtaOpen@8" is plain dtaOpen.)
            open(plain, "w").write(re.sub(r"\b(\w+)@\d+ == _\w+@\d+", r"\1", open(src).read()))
            subprocess.run([tool("link"), "/lib", "/nologo", "/machine:X64", "/def:" + plain, "/out:" + lib],
                           check=True, capture_output=True, env=msvc_env())
        out.append(lib)
    return out


def undecorated(name):
    """A decorated C++ name's undecorated form, without what differs between x86 and x64 (the calling
    convention, __ptr64, the access, spaces)."""
    for word in ("__stdcall", "__cdecl", "__thiscall", "__ptr64", "public:", "private:", "protected:"):
        name = name.replace(word, "")
    return re.sub(r"\s+", "", name)


def def_file_x64(objs):
    """ls3df.def with x64's names: each C++ export is the objects' defined symbol with the same undecorated
    form (undname for the .def's x86 names, dumpbin's for the objects'); an alias (export=internal) keeps
    the export's access letter. The C names and the ordinals stay."""
    lines = open(os.path.join(ROOT, "ls3df.def")).read().splitlines()
    names = sorted({n for l in lines for n in re.findall(r"(\?\S+?)(?==|\s|$)", l.split(";")[0])
                    if n.startswith("?")})
    r = subprocess.run([msvc_tool("undname"), *names],
                       capture_output=True, text=True, env=msvc_env())
    x86 = dict(re.findall(r'Undecoration of :- "(\S+)"\s+is :- "([^"]*)"', r.stdout))
    rsp = os.path.join(WORK, "symbols.rsp")
    open(rsp, "w").write("\n".join('"%s"' % o for o in objs))
    r = subprocess.run([msvc_tool("dumpbin"), "/symbols", "@" + rsp], capture_output=True, text=True, env=msvc_env())
    x64 = {}
    # (Defined: "SECTn  notype ()    External     | ?name (undecorated)".)
    for sym, text in re.findall(r"SECT\w+\s+notype[ ()]*External\s+\|\s+(\?\S+)\s+\((.*)\)\s*$", r.stdout, re.M):
        x64[undecorated(text)] = sym

    def find(name):
        if name not in x86 or undecorated(x86[name]) not in x64:
            sys.exit("x64 exports: no symbol for %s (%s)" % (name, x86.get(name, "not undecorated")))
        return x64[undecorated(x86[name])]

    out = []
    for line in lines:
        m = re.match(r"(\s+)(\?\S+?)(?:=(\?\S+))?(\s+@\d+.*)$", line)
        if not m:
            out.append(line)
            continue
        export, internal = m.group(2), m.group(3)
        if internal:
            new_internal = find(internal)
            # (The same name with the export's access letter: x86's after the @@, x64's too.)
            i = next(k for k in range(len(export)) if export[k] != internal[k])
            j = new_internal.index("@@", 1) + 2
            new_export = new_internal[:j] + export[i] + new_internal[j + 1:]
            out.append("%s%s=%s%s" % (m.group(1), new_export, new_internal, m.group(4)))
        else:
            out.append("%s%s%s" % (m.group(1), find(export), m.group(4)))
    path = os.path.join(WORK, "ls3df_x64.def")
    open(path, "w").write("\n".join(out) + "\n")
    return path


def link(objs, debug):
    dll = os.path.join(WORK, "LS3DF.dll")
    def_file = os.path.join(ROOT, "ls3df.def") if ARCH == "x86" else def_file_x64(objs)
    cmd = [tool("link"), "/nologo", "/DLL", "/DEBUG", "/INCREMENTAL:NO", "/MACHINE:" + ARCH.upper(),
           "/DEF:" + def_file, "/OUT:" + dll, *objs, *LIBS, *import_libs()]
    r = subprocess.run(cmd, capture_output=True, text=True, env=msvc_env())
    text = "\n".join(l for l in (r.stdout + r.stderr).splitlines() if l.strip() and "Creating library" not in l)
    if text:
        print(text)
    if r.returncode != 0:
        print("link: FAILED")
        return False
    out = os.path.join(ROOT, "build", "msvc" + ("" if ARCH == "x86" else "_" + ARCH))
    os.makedirs(out, exist_ok=True)
    for name in ("LS3DF.dll", "LS3DF.lib", "LS3DF.pdb"):
        if os.path.exists(os.path.join(WORK, name)):
            shutil.copyfile(os.path.join(WORK, name), os.path.join(out, name))
    copy_libraries(out)
    print("link: ok ->", os.path.join(out, "LS3DF.dll"))
    return True


def test_directives(path):
    """`// test-sources: src/igraph/*.cpp ...` lines of a test: port sources it links."""
    import glob
    srcs, libs = [], []
    for line in open(path, encoding="utf-8", errors="replace"):
        m = re.match(r"\s*//\s*test-(sources|libs):\s*(.*)", line)
        if m:
            for pat in m.group(2).split():
                found = sorted(glob.glob(os.path.join(ROOT, pat)))
                (srcs if m.group(1) == "sources" else libs).extend(found or [pat])
    return srcs, libs


def build_tests(debug, only=None):
    ok = build_shaders()
    tdir = os.path.join(ROOT, "tests")
    out = os.path.join(ROOT, "build")
    os.makedirs(out, exist_ok=True)
    for f in sorted(os.listdir(tdir)) if os.path.isdir(tdir) else []:
        if not f.endswith(".cpp") or (only and only not in f):
            continue
        exe = os.path.join(WORK, f[:-4] + ".exe")
        flags = [x for x in cflags(debug) if x != "/c"]
        extra, extra_libs = test_directives(os.path.join(tdir, f))
        objs = []
        if extra:
            # Port sources compiled for the test (same flags as the DLL).
            os.makedirs(os.path.join(WORK, "obj"), exist_ok=True)
            with ThreadPoolExecutor(max(2, os.cpu_count() or 4)) as ex:
                for src, obj, good, text in ex.map(lambda s: compile_one(s, debug), extra):
                    if text:
                        print(text)
                    ok &= good
                    objs.append(obj)
        cmd = [tool("cl"), *flags, "/Fo" + WORK + "\\", "/Fd" + os.path.join(WORK, f[:-4] + ".pdb"), "/Fe" + exe,
               os.path.join(tdir, f), *objs, "/link", "/INCREMENTAL:NO", *LIBS, *import_libs(), *extra_libs]
        r = subprocess.run(cmd, capture_output=True, text=True, env=msvc_env())
        text = "\n".join(l for l in (r.stdout + r.stderr).splitlines() if l.strip() and l.strip() != f)
        if text:
            print(text)
        if r.returncode == 0:
            shutil.copyfile(exe, os.path.join(out, f[:-4] + ".exe"))
        ok &= r.returncode == 0
        print("test %s: %s" % (f, "ok" if r.returncode == 0 else "FAILED"))
    copy_libraries(out)
    return ok


# ---------------------------------------------------------------- the 64-bit compile check

CLANG_PATHS = [r"C:\Program Files\LLVM\bin\clang++.exe"]

# The backends of the 32-bit reference build only: Direct3D 8, DirectSound with EAX, DirectInput, and
# Bink with DirectShow (the 64-bit builds have the portable ones; Bink 1 has no 64-bit library).
REFERENCE_ONLY = ("gfx/d3d8/", "audio/dsound/", "input/dinput/", "video/win32/", "dshow/", "dx/d3d8.h")
# The Win32 platform: the POSIX pass leaves it out too.
WINDOWS_ONLY = ("platform/win32/",)
# The POSIX platform: needs a POSIX system's headers (the Windows passes leave it out).
POSIX_ONLY = ("platform/posix/",)
# The portable builds' threads, locks and events (the standard library's): the reference build has
# Windows' (platform/win32), which its DirectSound backend needs.
PORTABLE_ONLY = ("platform/std/",)


def optional_includes():
    """The optional backends' include folders that exist here, and the source folders that need a
    missing one (check64 leaves those out rather than stopping)."""
    found, missing = [], []
    for name, folder, probe, needers in (
            ("OpenAL Soft", OPENAL_DIR, os.path.join("AL", "alext.h"), ("audio/openal/",)),
            ("FFmpeg", FFMPEG_DIR, os.path.join("libavformat", "avformat.h"), ("video/ffmpeg/",)),
            ("SDL3", SDL3_DIR, os.path.join("SDL3", "SDL.h"),
             ("platform/sdl3/", "input/sdl3/", "gfx/sdlgpu/", "gfx/fixed/", "gfx/opengl/"))):
        inc = os.path.join(folder, "include")
        if os.path.exists(os.path.join(inc, probe)):
            found.append(inc)
        else:
            print("check64: %s not found (%s): leaving out %s" % (name, folder, ", ".join(needers)))
            missing += needers
    return found, tuple(missing)


def check64():
    """Compiles (syntax only, Clang) every source and every header on its own for x86-64: the build
    that has its own layouts (core/layout.h), without the 32-bit reference build's backends. On
    Windows two passes: the Win32 platform, and the POSIX types (LS3D_FORCE_POSIX) without it.
    Elsewhere one pass, the POSIX side. Errors only: whether the 64-bit build runs is not checked
    here."""
    clang = (os.environ.get("CLANG") or shutil.which("clang++")
             or next((p for p in CLANG_PATHS if os.path.exists(p)), None))
    if not clang:
        sys.exit("check64: clang++ not found (set CLANG)")
    if not build_shaders():
        print("shaders: ERRORS")
        return False
    includes, missing = optional_includes()
    base = ["-std=c++17", "-fsyntax-only", "-ferror-limit=0", "-Wno-everything", "-DLS3D_API=", "-I" + SRC,
            "-I" + os.path.join(ROOT, "include"), "-I" + GENERATED] + ["-I" + i for i in includes]
    if os.name == "nt":
        win = base + ["--target=x86_64-pc-windows-msvc", "-fms-extensions", "-DNOMINMAX", "-DWIN32_LEAN_AND_MEAN",
                      "-D_CRT_SECURE_NO_WARNINGS"]
        passes = [("win32", win, False), ("posix types", win + ["-DLS3D_FORCE_POSIX"], True)]
    else:
        passes = [("posix", base + ["-m64"], True)]

    def files(posix):
        out = []
        for d, _, names in os.walk(SRC):
            for f in names:
                rel = os.path.relpath(os.path.join(d, f), SRC).replace("\\", "/")
                if not f.endswith((".cpp", ".h")) or rel.startswith(missing + REFERENCE_ONLY):
                    continue
                if posix and rel.startswith(WINDOWS_ONLY):
                    continue
                if (not posix or os.name == "nt") and rel.startswith(POSIX_ONLY):
                    continue
                out.append(os.path.join(d, f))
        return sorted(out)

    ok = True
    for name, flags, posix in passes:
        def one(path):
            r = subprocess.run([clang, *flags, "-x", "c++", path], capture_output=True, text=True)
            return r.returncode == 0, (r.stdout + r.stderr).strip()

        paths = files(posix)
        errors = 0
        with ThreadPoolExecutor(max(2, os.cpu_count() or 4)) as ex:
            for good, text in ex.map(one, paths):
                if not good:
                    errors += 1
                    print(text)
        print("check64 (%s): %d files, %s" % (name, len(paths), "ok" if not errors else "%d with errors" % errors))
        ok &= not errors
    return ok


# ---------------------------------------------------------------- GCC / Clang (the POSIX build)

# MSVC's own C library names, which a POSIX system does not have. MinGW has them, so its check of
# the POSIX side refuses them (GCC's poison) after including the headers that declare them.
MSVC_ONLY_NAMES = ["_stricmp", "_strnicmp", "_mkdir", "_itoa", "_ltoa", "_ultoa", "_splitpath", "_splitpath_s",
                   "_strdate", "_strtime", "_strdate_s", "_strtime_s", "_aligned_malloc", "_aligned_free",
                   "_strupr", "_strlwr", "_access", "_fullpath", "_getcwd", "_chdir", "_filelength",
                   "_vsnprintf", "_snprintf", "_stat", "_findfirst", "_findnext", "_findclose"]


def gcc_targets_windows(cxx):
    """True when `cxx` builds for Windows (MinGW): the build is then only a check of the POSIX side."""
    try:
        r = subprocess.run([cxx, "-dM", "-E", "-x", "c++", os.devnull], capture_output=True, text=True)
    except OSError:
        sys.exit("gcc: cannot run %s (set CXX)" % cxx)
    if r.returncode:
        sys.exit("gcc: %s failed: %s" % (cxx, r.stderr.strip()))
    return re.search(r"^#define _WIN32\b", r.stdout, re.M) is not None


def gcc_poison_header():
    """WORK/posix_names.h: the C library's headers, then MSVC's own names poisoned (MinGW only)."""
    path = os.path.join(WORK, "posix_names.h")
    text = ("// Generated by build.py gcc: a MinGW check of the POSIX side refuses MSVC's own C library names.\n"
            "#pragma once\n#include <cstdio>\n#include <cstdlib>\n#include <cstring>\n#include <ctime>\n"
            "#include <malloc.h>\n#include <direct.h>\n#include <io.h>\n#include <sys/stat.h>\n"
            "#include <atomic>\n#include <condition_variable>\n#include <filesystem>\n#include <mutex>\n"
            "#include <string>\n#include <thread>\n#include <vector>\n"
            "#pragma GCC poison %s\n" % " ".join(MSVC_ONLY_NAMES))
    os.makedirs(WORK, exist_ok=True)
    if not os.path.exists(path) or open(path).read() != text:
        with open(path, "w") as f:
            f.write(text)
    return path


def gcc_flags(debug, m32, windows, includes):
    # -fno-strict-aliasing: the port reads floats' bits through other types, as the original's code
    # did; MSVC never optimises on aliasing, GCC and Clang do. -fsigned-char -fwrapv
    # -ffp-contract=off: MSVC x86's char, overflow and float behaviour. -Wno-invalid-offsetof: the
    # layout checks take offsetof of classes with virtual tables. -Wno-delete-non-virtual-dtor: the
    # engine's classes keep the original's virtual tables, without a virtual destructor, and are
    # deleted as what they are.
    flags = ["-c", "-std=c++17", "-g", "-O0" if debug else "-O2", "-fno-strict-aliasing", "-fsigned-char",
             "-fwrapv", "-ffp-contract=off", "-Wall", "-Wextra", "-Wno-unused-parameter", "-Wno-invalid-offsetof",
             "-Wno-delete-non-virtual-dtor", "-DLS3D_API=", "-I" + SRC, "-I" + os.path.join(ROOT, "include"),
             "-I" + GENERATED] + ["-I" + i for i in includes]
    if not debug:
        flags.append("-DNDEBUG")
    if m32:
        flags.append("-m32")
    if windows:
        flags += ["-DLS3D_FORCE_POSIX", "-D_CRT_SECURE_NO_WARNINGS", "-include", gcc_poison_header()]
    else:
        flags.append("-fPIC")
    return flags + shlex.split(os.environ.get("CXXFLAGS", ""))


def soname_flags(target):
    """The library's own name, recorded in it (ELF's SONAME, Mach-O's install name under @rpath): an executable
    linked against it then needs the bare name, found beside it by its rpath, not the path it was linked from."""
    name = os.path.basename(target)
    return ["-Wl,-install_name,@rpath/" + name] if sys.platform == "darwin" else ["-Wl,-soname," + name]


def gcc_build(debug, m32, only=None):
    """Compiles the engine with $CXX (default g++), the POSIX platform and the portable backends, and
    links the shared library: build/gcc/libls3df.so. A compiler that targets Windows (MinGW) builds the
    POSIX side as a check (LS3D_FORCE_POSIX), linked against the import libraries of rw_data and
    vorbisfile: build/gcc/LS3DF.dll, which has neither the original's exports nor its ordinals. SDL3,
    OpenAL Soft and FFmpeg are loaded at run time; their headers must be found (SDL3_DIR, OPENAL_DIR,
    FFMPEG_DIR, or the system's)."""
    cxx = os.environ.get("CXX", "g++")
    windows = gcc_targets_windows(cxx)
    if not build_shaders():
        print("shaders: ERRORS")
        return False
    includes, missing = optional_includes()
    if missing:
        print("gcc: the portable backends need their headers")
        return False
    work = os.path.join(WORK, "gcc" + ("32" if m32 else ""), "obj")
    os.makedirs(work, exist_ok=True)
    flags = gcc_flags(debug, m32, windows, includes)

    def one(src):
        rel = os.path.relpath(src, SRC)
        obj = os.path.join(work, re.sub(r"[\\/]", "_", rel)[:-4] + ".o")
        r = subprocess.run([cxx, *flags, "-o", obj, src], capture_output=True, text=True)
        return src, obj, r.returncode == 0, (r.stdout + r.stderr).strip()

    srcs = sources(only, platform="posix")
    ok, objs = True, []
    with ThreadPoolExecutor(max(2, os.cpu_count() or 4)) as ex:
        for src, obj, good, text in ex.map(one, srcs):
            if text:
                print(text)
            ok &= good
            objs.append(obj)
    print("gcc: compiled %d files with %s%s: %s" % (len(srcs), cxx, " -m32" if m32 else "", "ok" if ok else "ERRORS"))
    if not ok or only:
        return ok
    # The engine's start-up object (core/engine.cpp) must initialise after every other global: ELF's
    # .init_array (and Mach-O's) runs in link order, so it goes last; MinGW's .ctors runs backwards,
    # so there it goes first.
    objs.sort(key=lambda o: (os.path.basename(o) == "core_engine.o") != windows)
    out = os.path.join(ROOT, "build", "gcc" + ("32" if m32 else ""))
    os.makedirs(out, exist_ok=True)
    target = os.path.join(out, "LS3DF.dll" if windows else "libls3df.so")
    cmd = [cxx, "-shared", *(["-m32"] if m32 else []), "-o", target, *objs]
    if windows:
        # (Every symbol exported, as an ELF library's are.)
        libs = [l for l in import_libs() if os.path.basename(l)[:-4] in ("rw_data", "vorbisfile")]
        cmd += [*libs, "-lpthread", "-static-libgcc", "-static-libstdc++", "-Wl,--export-all-symbols"]
    else:
        cmd += [*soname_flags(target), "-lpthread", "-ldl"]
        if os.environ.get("RW_DATA_LIB"):
            # rw_data's port as a shared library, and the system's libvorbisfile: nothing stays undefined.
            cmd += [os.environ["RW_DATA_LIB"], "-lvorbisfile", "-Wl,--no-undefined"]
    cmd += shlex.split(os.environ.get("LDFLAGS", ""))
    r = subprocess.run(cmd, capture_output=True, text=True)
    text = (r.stdout + r.stderr).strip()
    if text:
        print(text)
    print("gcc: link %s" % ("ok -> " + target if r.returncode == 0 else "FAILED"))
    return r.returncode == 0


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    debug = "--debug" in sys.argv
    only = sys.argv[sys.argv.index("--only") + 1] if "--only" in sys.argv else None
    if only in args:
        args.remove(only)
    if "--arch" in sys.argv:
        args.remove(ARCH)
    targets = args or ["dll"]
    ok = True
    if "check" in targets or "dll" in targets:
        ok &= check_seams()
    if "check" in targets:
        ok &= compile_all(debug, only)[0]
    if "dll" in targets:
        good, objs = compile_all(debug)
        ok &= good and link(objs, debug)
    if "test" in targets:
        ok &= build_tests(debug, only)
    if "check64" in targets:
        ok &= check64()
    if "gcc" in targets:
        ok &= gcc_build(debug, "--m32" in sys.argv, only)
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
