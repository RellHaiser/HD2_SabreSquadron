#!/bin/sh
# Builds the shared libraries a Linux package brings along, for systems whose packages have no such versions
# (Ubuntu 24.04 and Linux Mint 22 have no SDL3 and FFmpeg 6, not 7): SDL3 and an FFmpeg 7 that decodes Bink
# (the game's videos), with the versions engine_headers.sh fetches the headers of. Their files go to DIR (the
# libraries and their links), for tools/build/package.py --bundle DIR. Needs cmake, nasm, and SDL3's X11,
# Wayland and audio development packages.
#
#   sh tools/build/linux_bundle.sh DIR
set -eu

out=$(mkdir -p "${1:?usage: linux_bundle.sh DIR}" && cd "$1" && pwd)
here=$(cd "$(dirname "$0")" && pwd)
SDL3_TAG=$(sed -n 's/^SDL3_TAG=//p' "$here/engine_headers.sh")
FFMPEG_TAG=$(sed -n 's/^FFMPEG_TAG=//p' "$here/engine_headers.sh")
work=$(mktemp -d)
jobs=$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)

curl -fsSL "https://github.com/libsdl-org/SDL/archive/refs/tags/$SDL3_TAG.tar.gz" | tar -xz -C "$work"
cmake -S "$work"/SDL-* -B "$work/sdl-build" -DCMAKE_BUILD_TYPE=Release -DSDL_SHARED=ON -DSDL_STATIC=OFF \
      -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF -DCMAKE_INSTALL_PREFIX="$work/sdl-install" > "$work/sdl.log"
cmake --build "$work/sdl-build" -j "$jobs" > /dev/null
cmake --install "$work/sdl-build" > /dev/null
cp -P "$work"/sdl-install/lib*/libSDL3.so* "$out"

# FFmpeg (LGPL, the default): Bink video and audio, the Bink container, files; swscale and swresample.
curl -fsSL "https://github.com/FFmpeg/FFmpeg/archive/refs/tags/$FFMPEG_TAG.tar.gz" | tar -xz -C "$work"
(cd "$work"/FFmpeg-* && ./configure --prefix="$work/ff-install" --enable-shared --disable-static \
     --disable-programs --disable-doc --disable-everything --disable-autodetect \
     --enable-decoder=bink,binkaudio_dct,binkaudio_rdft --enable-demuxer=bink --enable-protocol=file \
     --enable-swscale --enable-swresample > "$work/ff.log" && make -j "$jobs" > /dev/null && make install > /dev/null)
cp -P "$work"/ff-install/lib/lib*.so* "$out"
rm -rf "$work"
ls -l "$out"
