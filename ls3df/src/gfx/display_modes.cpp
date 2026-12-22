// (Port enhancement) The display's sizes for the game's Options menu: see display_modes.h.
#include "gfx/display_modes.h"

#include <algorithm>
#include <cstddef>
#include <utility>
#include <vector>

#include "gfx/gfx.h"

extern "C" LS3D_EXPORT int LS3DF_DisplayModes(int *sizes, int count)
{
    return LS3DF_DisplayModesOf(0, sizes, count);
}

extern "C" LS3D_EXPORT int LS3DF_Displays(char *names, int nameSize, int count)
{
    using namespace ls3d::gfx;
    ChooseDevice();
    if (!g_pGfx || !g_pGfx->Open())
        return 0;
    const int displays = g_pGfx->DisplayCount();
    for (int i = 0; names && nameSize > 0 && i < count && i < displays; ++i)
        g_pGfx->DisplayName(static_cast<UINT>(i), names + static_cast<ptrdiff_t>(i) * nameSize, static_cast<size_t>(nameSize));
    return displays;
}

extern "C" LS3D_EXPORT int LS3DF_DisplayModesOf(int adapter, int *sizes, int count)
{
    using namespace ls3d::gfx;
    if (!sizes || count <= 0 || adapter < 0)
        return 0;
    ChooseDevice();
    if (!g_pGfx || !g_pGfx->Open())
        return 0;
    const UINT which = static_cast<UINT>(adapter);
    std::vector<std::pair<int, int>> found;
    D3DDISPLAYMODE mode = {};
    if (g_pGfx->GetAdapterDisplayMode(which, &mode) >= 0 && mode.Width && mode.Height)
        found.emplace_back(static_cast<int>(mode.Width), static_cast<int>(mode.Height));
    const size_t desktop = found.size();
    for (UINT i = 0, modes = g_pGfx->GetAdapterModeCount(which); i < modes; ++i) {
        if (g_pGfx->EnumAdapterModes(which, i, &mode) < 0 || !mode.Width || !mode.Height)
            continue;
        const std::pair<int, int> size(static_cast<int>(mode.Width), static_cast<int>(mode.Height));
        if (std::find(found.begin(), found.end(), size) == found.end())
            found.push_back(size);
    }
    // (The largest first: by width, then height.)
    std::sort(found.begin() + static_cast<std::ptrdiff_t>(desktop), found.end(),
              [](const std::pair<int, int> &a, const std::pair<int, int> &b) { return a > b; });
    const int written = std::min(count, static_cast<int>(found.size()));
    for (int i = 0; i < written; ++i) {
        sizes[2 * i] = found[static_cast<size_t>(i)].first;
        sizes[2 * i + 1] = found[static_cast<size_t>(i)].second;
    }
    return written;
}
