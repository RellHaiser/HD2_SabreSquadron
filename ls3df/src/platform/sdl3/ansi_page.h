// The engine's text off Windows: its strings and typed characters are bytes of the ANSI code page, as on Windows
// (WM_CHAR, the window's title, the game's texts), where that page is the system's. Off Windows there is no system
// page: it is Windows-1252, the page of every language the game ships with a byte font (English, French, German,
// Italian, Spanish; its Russian and Japanese use a UTF-8 font). SDL's text is UTF-8.
//
// Windows-1252 is Latin-1 but for 0x80-0x9F; the five bytes it leaves undefined are the control characters of the same
// number, as Windows' own conversion makes them. Used by the SDL3 backends in POSIX mode (on Windows they call
// MultiByteToWideChar and WideCharToMultiByte with CP_ACP).
#pragma once

#include <cstdint>
#include <string>

namespace ls3d::ansi_page {

constexpr uint16_t kHigh[32] = {
    0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,   // 0x80
    0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008D, 0x017D, 0x008F,   // 0x88
    0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,   // 0x90
    0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178};  // 0x98

// A byte's character.
inline uint32_t Char(unsigned char byte)
{
    return byte >= 0x80 && byte < 0xA0 ? kHigh[byte - 0x80] : byte;
}

// A character's byte; 0: the page has none (or it is the terminator).
inline unsigned char Byte(uint32_t c)
{
    if (c < 0x80 || (c >= 0xA0 && c <= 0xFF))
        return static_cast<unsigned char>(c);
    for (int i = 0; i < 32; ++i)
        if (kHigh[i] == c)
            return static_cast<unsigned char>(0x80 + i);
    return 0;
}

// The next code point of UTF-8 text (advances `p`; a malformed sequence is U+FFFD).
inline uint32_t NextUtf8(const char *&p)
{
    const auto *u = reinterpret_cast<const unsigned char *>(p);
    uint32_t c = *u++;
    const int more = c >= 0xF0 && c < 0xF8 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : c >= 0x80 ? -1 : 0;
    if (more < 0) {
        c = 0xFFFD;
    } else if (more) {
        c &= 0x3F >> more;
        for (int k = 0; k < more; ++k) {
            if ((*u & 0xC0) != 0x80) {
                c = 0xFFFD;
                break;
            }
            c = c << 6 | (*u++ & 0x3F);
        }
    }
    p = reinterpret_cast<const char *>(u);
    return c;
}

// ANSI text as UTF-8.
inline std::string ToUtf8(const char *text)
{
    std::string out;
    for (const auto *u = reinterpret_cast<const unsigned char *>(text); *u; ++u) {
        const uint32_t c = Char(*u);
        if (c < 0x80) {
            out += static_cast<char>(c);
        } else if (c < 0x800) {
            out += static_cast<char>(0xC0 | c >> 6);
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else {
            out += static_cast<char>(0xE0 | c >> 12);
            out += static_cast<char>(0x80 | (c >> 6 & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        }
    }
    return out;
}

}  // namespace ls3d::ansi_page
