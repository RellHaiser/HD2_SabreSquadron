"""Gathers the 32-bit DLLs LS3DF's optional backends load at run time, with their licences, for the Windows package
(package.py --bundle DIR): SDL3.dll and soft_oal.dll from SDL's and OpenAL Soft's own Windows releases, at
engine_headers.sh's versions, and the FFmpeg DLLs ffmpeg_win32.sh built.

Usage: python tools/build/windows_bundle.py --ffmpeg DIR OUT

    OUT gets SDL3.dll, soft_oal.dll and FFmpeg's five DLLs, and licenses/ with each one's licence (and
    FFMPEG-BUILD.txt: the source and options FFmpeg's DLLs were built from).
"""
import argparse
import glob
import io
import os
import re
import shutil
import sys
import urllib.request
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
FFMPEG_DLLS = ["avutil-59.dll", "avcodec-61.dll", "avformat-61.dll", "swscale-8.dll", "swresample-5.dll"]


def tag(name):
    """A version engine_headers.sh pins (SDL3_TAG, OPENAL_TAG, FFMPEG_TAG): one place for all of them."""
    m = re.search(r"^%s=(\S+)" % name, open(os.path.join(HERE, "engine_headers.sh")).read(), re.M)
    if not m:
        sys.exit("windows_bundle: no %s in engine_headers.sh" % name)
    return m.group(1)


def fetch(url):
    print("fetch", url)
    with urllib.request.urlopen(url, timeout=120) as r:
        return r.read()


def member(zf, path_re):
    """The one file of `zf` whose path matches `path_re` (case ignored)."""
    names = [n for n in zf.namelist() if re.search(path_re, n, re.I)]
    if len(names) != 1:
        sys.exit("windows_bundle: %r matches %s in the archive" % (path_re, names or "nothing"))
    return zf.read(names[0])


def write(path, data):
    with open(path, "wb") as fh:
        fh.write(data)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--ffmpeg", required=True, help="ffmpeg_win32.sh's output folder")
    ap.add_argument("out")
    args = ap.parse_args()
    licenses = os.path.join(args.out, "licenses")
    os.makedirs(licenses, exist_ok=True)

    sdl_tag = tag("SDL3_TAG")
    sdl = sdl_tag[len("release-"):] if sdl_tag.startswith("release-") else sdl_tag
    zf = zipfile.ZipFile(io.BytesIO(fetch(
        "https://github.com/libsdl-org/SDL/releases/download/%s/SDL3-%s-win32-x86.zip" % (sdl_tag, sdl))))
    write(os.path.join(args.out, "SDL3.dll"), member(zf, r"(^|/)SDL3\.dll$"))
    write(os.path.join(licenses, "SDL3-LICENSE.txt"),
          fetch("https://raw.githubusercontent.com/libsdl-org/SDL/%s/LICENSE.txt" % sdl_tag))

    oal = tag("OPENAL_TAG")
    zf = zipfile.ZipFile(io.BytesIO(fetch(
        "https://github.com/kcat/openal-soft/releases/download/%s/openal-soft-%s-bin.zip" % (oal, oal))))
    write(os.path.join(args.out, "soft_oal.dll"), member(zf, r"(^|/)bin/Win32/soft_oal\.dll$"))
    write(os.path.join(licenses, "OpenAL-Soft-COPYING.txt"),
          fetch("https://raw.githubusercontent.com/kcat/openal-soft/%s/COPYING" % oal))

    for name in FFMPEG_DLLS:
        shutil.copy2(os.path.join(args.ffmpeg, "bin", name), args.out)
    shutil.copy2(os.path.join(args.ffmpeg, "COPYING.LGPLv2.1"), os.path.join(licenses, "FFmpeg-COPYING.LGPLv2.1.txt"))
    shutil.copy2(os.path.join(args.ffmpeg, "FFMPEG-BUILD.txt"), os.path.join(licenses, "FFMPEG-BUILD.txt"))

    for f in sorted(glob.glob(os.path.join(args.out, "*.dll")) + glob.glob(os.path.join(licenses, "*"))):
        print("  %s (%d bytes)" % (os.path.relpath(f, args.out), os.path.getsize(f)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
