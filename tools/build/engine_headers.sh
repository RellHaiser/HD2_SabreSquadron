#!/bin/sh
# Fetches the headers LS3DF's portable backends compile against (SDL3, OpenAL Soft, FFmpeg) into one
# folder, at the versions the Windows build ships, and prints the variables ls3df/build.py reads.
# Headers only: the engine loads the libraries themselves at run time.
#
#   sh tools/build/engine_headers.sh DIR     (then: export SDL3_DIR=DIR/sdl3 OPENAL_DIR=... FFMPEG_DIR=...)
#
# POSIX sh, curl and tar: the CI's Ubuntu, macOS and FreeBSD jobs, and its Windows x64 one (Git's sh: the
# folders are printed as Windows paths, for Python).
set -eu

SDL3_TAG=release-3.4.20
OPENAL_TAG=1.24.3
FFMPEG_TAG=n7.1.1

dir=${1:?usage: engine_headers.sh DIR}
mkdir -p "$dir"
cd "$dir"

fetch() {   # fetch URL FOLDER: the tarball's top folder renamed to FOLDER
    if [ ! -d "$2" ]; then
        curl -fsSL "$1" -o "$2.tar.gz"
        mkdir "$2.tmp"
        tar -xzf "$2.tar.gz" -C "$2.tmp"
        mv "$2.tmp"/* "$2"
        rm -rf "$2.tmp" "$2.tar.gz"
    fi
}

fetch "https://github.com/libsdl-org/SDL/archive/refs/tags/$SDL3_TAG.tar.gz" sdl3              # sdl3/include/SDL3
fetch "https://github.com/kcat/openal-soft/archive/refs/tags/$OPENAL_TAG.tar.gz" openal        # openal/include/AL
fetch "https://github.com/FFmpeg/FFmpeg/archive/refs/tags/$FFMPEG_TAG.tar.gz" ffmpeg-source

# FFmpeg's headers sit at the top of its source, and one is written by its configure script.
cat > ffmpeg-source/libavutil/avconfig.h <<'H'
/* Written by engine_headers.sh in place of FFmpeg's configure (every target the CI builds is little endian). */
#ifndef AVUTIL_AVCONFIG_H
#define AVUTIL_AVCONFIG_H
#define AV_HAVE_BIGENDIAN 0
#define AV_HAVE_FAST_UNALIGNED 1
#endif
H
mkdir -p ffmpeg
[ -e ffmpeg/include ] || ln -s ../ffmpeg-source ffmpeg/include

here=$(pwd -W 2>/dev/null || pwd)
echo "SDL3_DIR=$here/sdl3"
echo "OPENAL_DIR=$here/openal"
echo "FFMPEG_DIR=$here/ffmpeg"
