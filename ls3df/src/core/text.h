// Text helpers the C libraries spell differently: MSVC's own names on Windows (the reference
// build's calls stay what they were), the same behaviour elsewhere.
#pragma once

#include <cstdio>

#include "platform/win_types.h"

#if !LS3D_POSIX
#include <cstring>
#include <cstdlib>
#endif

namespace ls3d {

// _stricmp: compares as lower case ASCII (the C locale's), < 0, 0 or > 0.
inline int StrICmp(const char *a, const char *b)
{
#if !LS3D_POSIX
    return _stricmp(a, b);
#else
    for (;; ++a, ++b) {
        int x = static_cast<unsigned char>(*a), y = static_cast<unsigned char>(*b);
        if (x >= 'A' && x <= 'Z')
            x += 'a' - 'A';
        if (y >= 'A' && y <= 'Z')
            y += 'a' - 'A';
        if (x != y || !x)
            return x - y;
    }
#endif
}

// _itoa(value, text, 10): the decimal digits of `value` (text has room for 12 characters).
inline char *IntToText(int value, char *text)
{
#if !LS3D_POSIX
    return _itoa(value, text, 10);
#else
    std::snprintf(text, 12, "%d", value);
    return text;
#endif
}

}  // namespace ls3d
