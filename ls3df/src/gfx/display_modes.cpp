// (Port enhancement) The display's sizes for the game's Options menu: see display_modes.h.
#include "gfx/display_modes.h"

#include <algorithm>
#include <utility>
#include <vector>

#include "gfx/gfx.h"

extern "C" LS3D_EXPORT int LS3DF_DisplayModes(int *sizes, int count)
{
    using namespace ls3d::gfx;
    if (!sizes || count <= 0)
        return 0;
    ChooseDevice();
    if (!g_pGfx || !g_pGfx->Open())
        return 0;
    std::vector<std::pair<int, int>> found;
    D3DDISPLAYMODE mode = {};
    if (g_pGfx->GetAdapterDisplayMode(0, &mode) >= 0 && mode.Width && mode.Height)
        found.emplace_back(static_cast<int>(mode.Width), static_cast<int>(mode.Height));
    const size_t desktop = found.size();
    for (UINT i = 0, modes = g_pGfx->GetAdapterModeCount(0); i < modes; ++i) {
        if (g_pGfx->EnumAdapterModes(0, i, &mode) < 0 || !mode.Width || !mode.Height)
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
