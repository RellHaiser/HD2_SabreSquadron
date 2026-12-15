// The part of the Xiph.org vorbisfile API (vorbisfile.dll, libvorbis 1.0, __cdecl) that IShow
// uses.
#pragma once

#include <cstddef>
#include <cstdint>

#include "platform/win_types.h"

// (Off Windows: the system's libvorbisfile, no import declaration.)
#ifndef VORBISFILE_API
#if LS3D_POSIX
#define VORBISFILE_API
#else
#define VORBISFILE_API __declspec(dllimport)
#endif
#endif

typedef int64_t ogg_int64_t;

// Decoder state (0x2D0 bytes in this libvorbis build), only allocated and passed around here.
// (Elsewhere the system's libvorbis decides: its pointers and longs make it larger, about 0x3B0
// bytes in a 64-bit build; this leaves room to spare.)
#if !LS3D_PORTABLE
struct OggVorbis_File {
    unsigned char opaque[0x2d0];
};
#else
struct OggVorbis_File {
    alignas(8) unsigned char opaque[0x800];
};
#endif

struct vorbis_info {
    int version;
    int channels;                       // +0x04
    long rate;                          // +0x08
    long bitrate_upper;
    long bitrate_nominal;
    long bitrate_lower;
    long bitrate_window;
    void *codec_setup;
};

struct ov_callbacks {
    size_t(__cdecl *read_func)(void *ptr, size_t size, size_t nmemb, void *datasource);
    int(__cdecl *seek_func)(void *datasource, ogg_int64_t offset, int whence);
    int(__cdecl *close_func)(void *datasource);
    long(__cdecl *tell_func)(void *datasource);
};

extern "C" {
VORBISFILE_API int __cdecl ov_open_callbacks(void *datasource, OggVorbis_File *vf, char *initial,
                                            long ibytes, ov_callbacks callbacks);
VORBISFILE_API int __cdecl ov_clear(OggVorbis_File *vf);
VORBISFILE_API vorbis_info *__cdecl ov_info(OggVorbis_File *vf, int link);
VORBISFILE_API long __cdecl ov_read(OggVorbis_File *vf, char *buffer, int length, int bigendianp,
                                    int word, int sgned, int *bitstream);
VORBISFILE_API int __cdecl ov_time_seek(OggVorbis_File *vf, double s);
VORBISFILE_API double __cdecl ov_time_tell(OggVorbis_File *vf);
}
