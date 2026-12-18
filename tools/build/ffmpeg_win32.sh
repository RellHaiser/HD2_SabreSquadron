#!/bin/sh
# Builds the 32-bit Windows FFmpeg DLLs LS3DF's video backend loads (avutil-59, avcodec-61, avformat-61, swscale-8,
# swresample-5), cross-compiled with MinGW-w64 i686 from FFmpeg's source at engine_headers.sh's tag. Only what the
# game's videos need (Bink, AVI, WAV), no assembly, libgcc and winpthread linked in: the DLLs import only Windows'
# own (kernel32, msvcrt, bcrypt).
#
#   sh tools/build/ffmpeg_win32.sh DIR     (DIR/bin/*.dll, DIR/COPYING.LGPLv2.1, DIR/FFMPEG-BUILD.txt)
#
# Needs curl, tar, make and i686-w64-mingw32-gcc (Ubuntu: gcc-mingw-w64-i686). The CI's Windows x86 package brings
# these DLLs along; FFMPEG-BUILD.txt says which source and options made them (the LGPL's source offer).
set -eu

here=$(cd "$(dirname "$0")" && pwd)
FFMPEG_TAG=$(sed -n 's/^FFMPEG_TAG=//p' "$here/engine_headers.sh")
CONFIGURE="--arch=x86 --target-os=mingw32 --cross-prefix=i686-w64-mingw32- --enable-cross-compile
 --enable-shared --disable-static --disable-programs --disable-doc --disable-network --disable-autodetect
 --disable-x86asm --disable-avdevice --disable-avfilter --disable-postproc --disable-everything --enable-w32threads
 --enable-protocol=file --enable-demuxer=bink,avi,wav
 --enable-decoder=bink,binkaudio_rdft,binkaudio_dct,rawvideo,pcm_s16le,pcm_u8,adpcm_ms,adpcm_ima_wav,msvideo1,cinepak
 --enable-swscale --enable-swresample --extra-ldflags=-static-libgcc"

dir=${1:?usage: ffmpeg_win32.sh DIR}
mkdir -p "$dir"
dir=$(cd "$dir" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

curl -fsSL "https://github.com/FFmpeg/FFmpeg/archive/refs/tags/$FFMPEG_TAG.tar.gz" -o "$work/ffmpeg.tar.gz"
tar -xzf "$work/ffmpeg.tar.gz" -C "$work"
src=$(echo "$work"/FFmpeg-*)
cd "$src"
# (winpthread linked statically, the rest of the C runtime from msvcrt.dll.)
# shellcheck disable=SC2086
./configure --prefix="$work/install" $CONFIGURE --extra-libs="-Wl,-Bstatic -lwinpthread -Wl,-Bdynamic"
make -j"$(nproc 2>/dev/null || echo 4)"
make install

mkdir -p "$dir/bin"
for dll in avutil-59 avcodec-61 avformat-61 swscale-8 swresample-5; do
    cp "$work/install/bin/$dll.dll" "$dir/bin/"
done
i686-w64-mingw32-strip --strip-unneeded "$dir"/bin/*.dll
cp COPYING.LGPLv2.1 "$dir/"
cat > "$dir/FFMPEG-BUILD.txt" <<EOF
FFmpeg $FFMPEG_TAG (LGPL 2.1 or later), built by tools/build/ffmpeg_win32.sh with i686-w64-mingw32-gcc.

Source: https://github.com/FFmpeg/FFmpeg/archive/refs/tags/$FFMPEG_TAG.tar.gz
Configure options:
$(echo $CONFIGURE) --extra-libs="-Wl,-Bstatic -lwinpthread -Wl,-Bdynamic"
EOF
ls -l "$dir/bin"
