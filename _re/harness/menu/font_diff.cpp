// The menus' fonts (game/font.cpp) against the original executable's (0x0063c2f0 .. 0x00640e00): the shared font manager,
// its texture fonts (a table, or glyphs by code) and its GDI fonts. font.cpp is compiled into this file, the XML reader
// linked (the original's own on its side); the files are in memory, the graph's textures fakes with pixels, GDI the real
// one on both sides behind loggers (which can refuse: no context, no font, no bitmap).
//
// Each round a manager is acquired for a version, a language, a screen's width and a set of files (FontConfig.hxml's made
// up, some of its values missing); then fonts are added by hand, found, asked for glyphs, given quads, flushed, batched,
// the manager acquired again and released. After each step the fonts are compared whole: their tables, vertices, cells in
// their use order, at the end the textures' pixels.
//
// Not given: a texture with fewer than two cells and a LANGUAGE or SET without its name (the original reads through
// null), a .tbl file by code without its count or its first glyph (the original's are unset).
// build_font_diff.bat; HD2_PROFILE_ROUNDS (1,500; HD2_PROFILE_QUICK: 300), HD2_PROFILE_SEED.
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <random>
#include <string>
#include <vector>

#define protected public
#define private public
#include "game/profile.h"
#include "ls3d/i3d.h"
#include "ls3d/igraph.h"
#undef private
#undef protected

#define GDI_FAKES(X)                                                                                                     \
    X(CreateCompatibleDC, 0x0080f028) X(CreateFontA, 0x0080f054) X(CreateDIBSection, 0x0080f030) X(SetTextColor, 0x0080f038) \
    X(SetBkColor, 0x0080f03c) X(SetMapMode, 0x0080f040) X(GetTextExtentPoint32W, 0x0080f044) X(ExtTextOutW, 0x0080f024)      \
    X(Rectangle, 0x0080f02c) X(DeleteDC, 0x0080f020)
namespace H {
HDC WINAPI F_CreateCompatibleDC(HDC dc);
HFONT WINAPI F_CreateFontA(int height, int width, int e, int o, int weight, DWORD i, DWORD u, DWORD s, DWORD charset, DWORD precision,
                           DWORD clip, DWORD quality, DWORD pitch, const char *face);
HBITMAP WINAPI F_CreateDIBSection(HDC dc, const BITMAPINFO *info, UINT usage, void **bits, HANDLE section, DWORD offset);
COLORREF WINAPI F_SetTextColor(HDC dc, COLORREF color);
COLORREF WINAPI F_SetBkColor(HDC dc, COLORREF color);
int WINAPI F_SetMapMode(HDC dc, int mode);
BOOL WINAPI F_GetTextExtentPoint32W(HDC dc, const wchar_t *text, int n, SIZE *size);
BOOL WINAPI F_ExtTextOutW(HDC dc, int x, int y, UINT options, const RECT *rect, const wchar_t *text, UINT n, const INT *dx);
BOOL WINAPI F_Rectangle(HDC dc, int left, int top, int right, int bottom);
BOOL WINAPI F_DeleteDC(HDC dc);
}  // namespace H
#define CreateCompatibleDC H::F_CreateCompatibleDC
#undef CreateFontA
#define CreateFontA H::F_CreateFontA
#define CreateDIBSection H::F_CreateDIBSection
#define SetTextColor H::F_SetTextColor
#define SetBkColor H::F_SetBkColor
#define SetMapMode H::F_SetMapMode
#define GetTextExtentPoint32W H::F_GetTextExtentPoint32W
#define ExtTextOutW H::F_ExtTextOutW
#define Rectangle H::F_Rectangle
#define DeleteDC H::F_DeleteDC
#define protected public
#define private public
#include "game/font.cpp"
#undef private
#undef protected
#undef CreateCompatibleDC
#undef CreateFontA
#undef CreateDIBSection
#undef SetTextColor
#undef SetBkColor
#undef SetMapMode
#undef GetTextExtentPoint32W
#undef ExtTextOutW
#undef Rectangle
#undef DeleteDC

#include "original_exe.h"

#include "../interface/interface_kit.inc"
#include "../profile/profile_kit.inc"

namespace H {

#define TC __attribute__((thiscall))
template <class T> const void *Fn(T f) { return reinterpret_cast<const void *>(f); }

// ---- what a round's world answers ----
struct S_World {
    int major, minor, width;
    std::string language;
    std::vector<std::string> noTextures;                // (names LoadTexture refuses)
    bool allTextures;
    int gdiFails;                                       // 1: no context, 2: no font, 3: no bitmap, 4: no image; by the count
    int gdiFailFrom, gdiFailTo;
    int extent;                                         // 1: every character no size
} g_w;
int g_numGdi;
bool GdiFails(int kind) { return g_w.gdiFails == kind && g_numGdi >= g_w.gdiFailFrom && g_numGdi < g_w.gdiFailTo; }

// ---- GDI ----
HDC WINAPI F_CreateCompatibleDC(HDC dc)
{
    ++g_numGdi;
    Log("CreateCompatibleDC %p", static_cast<void *>(dc));
    return GdiFails(1) ? nullptr : ::CreateCompatibleDC(dc);
}
HFONT WINAPI F_CreateFontA(int height, int width, int e, int o, int weight, DWORD i, DWORD u, DWORD s, DWORD charset, DWORD precision,
                           DWORD clip, DWORD quality, DWORD pitch, const char *face)
{
    Log("CreateFont %d %d %d %d %d %lu %lu %lu %lu %lu %lu %lu %lu %s", height, width, e, o, weight, i & 0xFF, u & 0xFF, s & 0xFF, charset,
        precision, clip, quality, pitch, face);
    return GdiFails(2) ? nullptr : ::CreateFontA(height, width, e, o, weight, i, u, s, charset, precision, clip, quality, pitch, face);
}
HBITMAP WINAPI F_CreateDIBSection(HDC dc, const BITMAPINFO *info, UINT usage, void **bits, HANDLE section, DWORD offset)
{
    const BITMAPINFOHEADER &h = info->bmiHeader;
    // (The other fields: the original's are unset, a 24-bit picture does not use them.)
    Log("CreateDIBSection %lu %ld %ld %d %d %lu usage %u %p %lu", h.biSize, h.biWidth, h.biHeight, h.biPlanes, h.biBitCount, h.biCompression,
        usage, section, offset);
    if (GdiFails(3)) {
        *bits = nullptr;
        return nullptr;
    }
    BITMAPINFO clean = {};
    clean.bmiHeader.biSize = h.biSize;
    clean.bmiHeader.biWidth = h.biWidth;
    clean.bmiHeader.biHeight = h.biHeight;
    clean.bmiHeader.biPlanes = h.biPlanes;
    clean.bmiHeader.biBitCount = h.biBitCount;
    return ::CreateDIBSection(dc, &clean, usage, bits, section, offset);
}
COLORREF WINAPI F_SetTextColor(HDC dc, COLORREF color)
{
    Log("SetTextColor %lx", color);
    return ::SetTextColor(dc, color);
}
COLORREF WINAPI F_SetBkColor(HDC dc, COLORREF color)
{
    Log("SetBkColor %lx", color);
    return ::SetBkColor(dc, color);
}
int WINAPI F_SetMapMode(HDC dc, int mode)
{
    Log("SetMapMode %d", mode);
    return ::SetMapMode(dc, mode);
}
BOOL WINAPI F_GetTextExtentPoint32W(HDC dc, const wchar_t *text, int n, SIZE *size)
{
    const BOOL ok = ::GetTextExtentPoint32W(dc, text, n, size);
    if (g_w.extent == 1)
        size->cx = size->cy = 0;
    Log("GetTextExtentPoint32 %x %x %d -> %ld %ld", text[0], n > 1 ? text[1] : 0, n, size->cx, size->cy);
    return ok;
}
BOOL WINAPI F_ExtTextOutW(HDC dc, int x, int y, UINT options, const RECT *rect, const wchar_t *text, UINT n, const INT *dx)
{
    Log("ExtTextOut %d %d %u %d %x %u %d", x, y, options, rect != nullptr, text[0], n, dx != nullptr);
    const BOOL ok = ::ExtTextOutW(dc, x, y, options, rect, text, n, dx);
    GdiFlush();
    return ok;
}
BOOL WINAPI F_Rectangle(HDC dc, int left, int top, int right, int bottom)
{
    Log("Rectangle %d %d %d %d", left, top, right, bottom);
    return ::Rectangle(dc, left, top, right, bottom);
}
BOOL WINAPI F_DeleteDC(HDC dc)
{
    Log("DeleteDC %d", dc != nullptr);
    return ::DeleteDC(dc);
}

// ---- the images ----
constexpr int PIXEL_ROWS = 1100;
constexpr size_t PIXELS = 512 * PIXEL_ROWS + 1024;
struct S_Image {
    void **vt;
    int index;
    uint32_t *pixels;                                   // (an opened one's: PIXELS)
    size_t used;
    bool noLock;
};
void *g_imageVt[16];
std::vector<S_Image *> g_images;
S_Image *NewImage()
{
    auto *i = new S_Image{g_imageVt, int(g_images.size()), nullptr, 0, false};
    g_images.push_back(i);
    return i;
}
std::string ImageName(const void *p)
{
    if (!p)
        return "none";
    for (const S_Image *i : g_images)
        if (i == p)
            return "image" + std::to_string(i->index);
    return "?";
}
uint32_t __stdcall IM_Release(S_Image *i)
{
    Log("image%d Release", i->index);
    return 0;
}
HRESULT __stdcall IM_Open(S_Image *i, const char *file, const char *alpha, uint32_t flags, int width, int height, int unknown)
{
    // (The sizes: the original's upper halves are its registers'.)
    Log("image%d Open %d %d %x %d %d %d", i->index, file != nullptr, alpha != nullptr, flags, width & 0xFFFF, height & 0xFFFF, unknown);
    i->used = std::min(PIXELS, size_t(512) * size_t((height & 0xFFFF) + 70));
    i->pixels = static_cast<uint32_t *>(std::calloc(PIXELS, 4));
    return 0;
}
void *__stdcall IM_Lock(S_Image *i, int a, int *pitch, int b)
{
    Log("image%d Lock %d %d -> %d", i->index, a, b, !i->noLock);
    *pitch = 4;
    return i->noLock ? nullptr : i->pixels;
}
void __stdcall IM_Unlock(S_Image *i) { Log("image%d Unlock", i->index); }
void __stdcall IM_Fill(S_Image *i, const void *rect, uint32_t color, int b) { Log("image%d Fill %d %x %d", i->index, rect != nullptr, color, b); }
void __stdcall IM_Other(S_Image *i) { Log("image%d other slot", i->index); }
int g_noLock;
void FreeImages()
{
    for (S_Image *i : g_images) {
        if (i->pixels) {
            uint32_t hash = 2166136261u;
            for (size_t k = 0; k < i->used; ++k)
                hash = (hash ^ i->pixels[k]) * 16777619u;
            Log("image%d pixels %x", i->index, hash);
        }
        std::free(i->pixels);
        delete i;
    }
    g_images.clear();
}

// ---- the graph ----
int __stdcall G_ScrnX(void *) { return g_w.width; }
HRESULT __stdcall G_LoadTexture(void *, const char *name, const char *alpha, uint32_t mode, void **out)
{
    const bool ok = g_w.allTextures || std::find(g_w.noTextures.begin(), g_w.noTextures.end(), name) == g_w.noTextures.end();
    *out = NewImage();                                  // (a refused one's is not kept)
    Log("LoadTexture %s %d %x -> %d", name, alpha != nullptr, mode, ok);
    return ok ? 0 : E_FAIL;
}
void *__stdcall G_CreateImage(void *)
{
    if (GdiFails(4)) {
        Log("CreateImage -> none");
        return nullptr;
    }
    S_Image *i = NewImage();
    i->noLock = g_noLock == i->index;
    Log("CreateImage -> image%d", i->index);
    return i;
}
void __stdcall G_SetTexture(void *, void *texture, int stage) { Log("SetTexture %s %d", ImageName(texture).c_str(), stage); }
std::string VertexText(const S_FontVertex &v)           // (the specular is set by neither)
{
    return Hex(Raw(&v, 0x14)) + " " + Hex(Raw(&v.u, 8));
}
void __stdcall G_DrawPrimitives(void *, int kind, int count, const S_FontVertex *v, int transformed)
{
    Log("DrawPrimitives %d %d %d", kind, count, transformed);
    for (int k = 0; k < count * 3; ++k)
        g_log.push_back(" " + VertexText(v[k]));
}

// ---- the profile ----
bool IsLanguage(const char *l) { return _stricmp(l, g_w.language.c_str()) == 0; }
std::string TextDirectory() { return "Text\\" + g_w.language + "\\"; }
bool TC O_IsLanguage(void *, const char *l) { return IsLanguage(l); }
C_str *TC O_GetLanguage(void *, C_str *out) { return new (out) C_str(g_w.language.c_str()); }
C_str *TC O_GetTextDirectory(void *, C_str *out) { return new (out) C_str(TextDirectory().c_str()); }
void __stdcall O_GetGameVersion(int *major, int *minor)
{
    *major = g_w.major;
    *minor = g_w.minor;
}

// ---- the original's fonts ----
struct S_OManager {                                     // 0x008acbbc
    uint32_t unknown00;
    int refs, set;
    S_OVec<uint8_t *> fonts;
    bool batching;
};
static_assert(offsetof(S_OManager, batching) == 0x1C, "the original's manager");
S_OManager *&OShared() { return *OriginalAt<S_OManager **>(0x008acbdc); }
template <class R, class... A> R OSlot(void *f, int slot, A... args)
{
    return reinterpret_cast<R(TC *)(void *, A...)>((*static_cast<void ***>(f))[slot / 4])(f, args...);
}
// Either side's fonts, by their number.
bool Shared() { return g_side ? g_fontManager != nullptr : OShared() != nullptr; }
size_t NumFonts() { return g_side ? g_fontManager->m_fonts.size() : OShared()->fonts.Size(); }
void *FontAt(size_t k) { return g_side ? static_cast<void *>(g_fontManager->m_fonts[k]) : OShared()->fonts.first[k]; }
int FontIndex(const void *f)
{
    for (size_t k = 0; f && k < NumFonts(); ++k)
        if (FontAt(k) == f)
            return int(k);
    return -1;
}
bool IsGdi(void *f)
{
    return g_side ? dynamic_cast<C_GdiFont *>(static_cast<C_Font *>(f)) != nullptr : Ref<uint32_t>(f, 0) == 0x00813b10;
}
// (A texture font's and a GDI font's fields are the original's up to the containers.)
void SnapCell(const char *what, const S_GlyphCell *c)
{
    g_log.push_back(std::string(" ") + what + " " + (c ? Hex(Raw(c, 0x12)) + " " + Hex(Raw(&c->glyph, 0x14)) + " " + std::to_string(c->frame) : "none"));
}
void SnapGdi(void *f)
{
    auto *p = static_cast<C_GdiFont *>(f);
    const S_OVec<S_GlyphCell *> &of = Ref<S_OVec<S_GlyphCell *>>(f, 0x54);
    Log(" gdi %d %d size %d face %s bold %d %s %dx%d frame %d free %u cells %u", p->m_cellWidth, p->m_cellHeight, p->m_size, p->m_face.c_str(),
        p->m_bold, ImageName(p->m_image).c_str(), p->m_textureWidth, p->m_textureHeight, p->m_frame,
        unsigned(g_side ? p->m_free.size() : of.Size()), unsigned(g_side ? p->m_cells.size() : Ref<uint32_t>(f, 0x70)));
    S_GlyphCell *const newest = g_side ? p->m_newest : Ref<S_GlyphCell *>(f, 0x74);
    S_GlyphCell *const cursor = g_side ? p->m_cursor : Ref<S_GlyphCell *>(f, 0x78);
    S_GlyphCell *const oldest = g_side ? p->m_oldest : Ref<S_GlyphCell *>(f, 0x7C);
    const S_GlyphCell *last = nullptr;
    int n = 0;
    for (const S_GlyphCell *c = newest; c && n < 2000; last = c, c = c->older, ++n) {
        if (c->newer != last)
            Log(" a link is wrong");
        SnapCell("cell", c);
    }
    Log(" %d in use, oldest last %d", n, last == oldest);
    SnapCell("spare", p->m_spare);
    SnapCell("cursor", cursor);
}
void SnapTexture(void *f)
{
    auto *p = static_cast<C_TextureFont *>(f);
    uint32_t hash = 2166136261u;
    for (const uint8_t b : Raw(p->m_table, sizeof p->m_table))
        hash = (hash ^ b) * 16777619u;
    Log(" texture %s table %x vertices %d of %d %d", ImageName(p->m_texture).c_str(), hash, p->m_numVertices, p->m_maxVertices,
        p->m_vertices != nullptr);
}
void Snap(bool whole)
{
    if (!Shared()) {
        Log("no manager");
        return;
    }
    Log("refs %d set %d batching %d fonts %u", g_side ? g_fontManager->m_refs : OShared()->refs, g_side ? g_fontManager->m_set : OShared()->set,
        g_side ? g_fontManager->m_batching : OShared()->batching, unsigned(NumFonts()));
    for (size_t k = 0; whole && k < NumFonts(); ++k) {
        void *f = FontAt(k);
        g_log.push_back("font " + std::to_string(k) + " id " + std::to_string(Ref<int>(f, 0x18)) + " " + Hex(Raw(static_cast<uint8_t *>(f) + 4, 0x14)));
        IsGdi(f) ? SnapGdi(f) : SnapTexture(f);
    }
}

// ---- the steps ----
enum {
    ACQUIRE, RELEASE, RELEASE_MEMBER, ADD_TEXTURE, ADD_MAP, ADD_GDI, FIND, GLYPHS, QUADS, SELECT, FLUSH, CLEAR, BATCHING, FLUSH_ALL, CONFIG, STEPS
};
int g_counts[STEPS];
struct S_Quad {
    int ch;
    uint32_t color;
    int width, height, x, y;
    float z;
};
struct S_Step {
    int kind, font, a, b, c, id;
    bool flag;
    std::string name, name2;
    std::vector<S_Quad> quads;
};
void Run(const S_Step &s)
{
    if (!Shared() && s.kind != ACQUIRE && s.kind != RELEASE)
        return;
    g_counts[s.kind] += g_side;
    S_OManager *o = OShared();
    C_FontManager *p = g_fontManager;
    void *f = Shared() && NumFonts() ? FontAt(size_t(s.font) % NumFonts()) : nullptr;
    auto *pf = static_cast<C_Font *>(f);
    const char *name = s.name.c_str(), *name2 = s.name2.c_str();
    switch (s.kind) {
    case ACQUIRE:
        Log("Acquire shared %d", g_side ? AcquireFontManager() == g_fontManager : OriginalAt<void *(*)()>(0x0063df00)() == OShared());
        break;
    case RELEASE: g_side ? ReleaseFontManager() : OriginalAt<void (*)()>(0x0063df30)(); break;
    case RELEASE_MEMBER: g_side ? p->Release() : OThis<void>(0x0063df60, o); break;
    case ADD_TEXTURE:
        Log("AddTextureFont %d", g_side ? p->AddTextureFont(name, name2, s.id) : OThis<bool>(0x0063f590, o, name, name2, s.id));
        break;
    case ADD_MAP: Log("AddMapFont %d", g_side ? p->AddMapFont(name, name2, s.id) : OThis<bool>(0x0063f400, o, name, name2, s.id)); break;
    case ADD_GDI:
        Log("AddGdiFont %d", g_side ? p->AddGdiFont(name, s.a, s.b, s.c, s.id, s.flag) : OThis<bool>(0x0063ee20, o, name, s.a, s.b, s.c, s.id, int(s.flag)));
        break;
    case CONFIG: Log("LoadConfig %d", g_side ? p->LoadConfig(name, name2) : OThis<bool>(0x0063eae0, o, name, name2)); break;
    case FIND: Log("FindFont %d -> %d", s.id, FontIndex(g_side ? static_cast<void *>(p->FindFont(s.id)) : OThis<void *>(0x0063df80, o, s.id))); break;
    case BATCHING: g_side ? SetFontBatching(s.flag) : OFast<void>(0x0063f800, int(s.flag)); break;
    case FLUSH_ALL: g_side ? FlushFonts() : OriginalAt<void (*)()>(0x0063f7d0)(); break;
    default:
        if (!f)
            return;
        if (s.kind == GLYPHS) {
            for (const S_Quad &q : s.quads) {
                const S_Glyph *g = g_side ? pf->GetGlyph(q.ch) : OSlot<const S_Glyph *>(f, 0x14, q.ch);
                g_log.push_back("glyph " + std::to_string(q.ch) + " " + Hex(Raw(g, sizeof *g)) + (g == &pf->m_default ? " default" : ""));
            }
        } else if (s.kind == QUADS) {
            for (const S_Quad &q : s.quads)
                g_side ? pf->AddQuad(q.ch, q.color, q.width, q.height, q.x, q.y, q.z)
                       : OSlot<void>(f, 0x18, q.ch, q.color, q.width, q.height, q.x, q.y, q.z);
        } else if (s.kind == SELECT) {
            g_side ? pf->Select() : OSlot<void>(f, 0x10);
        } else if (s.kind == FLUSH) {
            g_side ? pf->Flush() : OSlot<void>(f, 4);
        } else {
            g_side ? pf->ClearVertices() : OSlot<void>(f, 8);
        }
    }
}

// ---- the files ----
std::string Table()
{
    std::string s;
    for (int k = P(0.9) ? 256 : I(0, 256); k > 0; --k)
        for (int f = 0; f < 5; ++f)
            s += Pod(P(0.1) ? 0.0f : F(0, 1));
    return s;
}
std::string MapTable()
{
    const int n = I(0, 40), range = P(0.5) ? 30 : 70000;
    std::string s = Pod(uint32_t(n));
    for (int k = 0; k < n; ++k) {
        s += Pod(I(0, range));
        for (int f = 0; f < 5; ++f)
            s += Pod(F(0, 1));
    }
    return n && P(0.2) ? s.substr(0, size_t(I(4 + 24, int(s.size())))) : s;
}
const char *const FACES[] = {"MS UI Gothic", "Arial", "Courier New", "No such face"};
const char *const LANGUAGES[] = {"Czech", "Polish", "Italian", "French", "Spanish", "German", "English", "EnglishUS", "Japan", "Japan", "Japan",
                                 "Japanese", "Russian", "Russian", "Korean", "japan"};
std::string Attribute(const char *name, const std::string &value) { return std::string(" ") + name + "=\"" + value + "\""; }
std::string Config(const std::string &language)
{
    static const char *const resolutions[] = {"640x480", "800x600", "1024x768", "1280x1024"};
    std::string s = P(0.95) ? "<FONTCONFIG>" : "<OTHER>";
    const std::string end = s == "<OTHER>" ? "</OTHER>" : "</FONTCONFIG>";
    for (int l = I(0, 3); l >= 0; --l) {
        if (P(0.1)) {
            s += "<NOTE>x</NOTE>";
            continue;
        }
        s += "<LANGUAGE" + Attribute("name", P(0.7) ? (language == "Japan" ? "Japanese" : language) : Pick(LANGUAGES)) + ">";
        for (int r = I(0, 5); r > 0; --r) {
            if (P(0.1)) {
                s += "<NOTE>x</NOTE>";
                continue;
            }
            s += "<SET" + Attribute("resolution", Pick(resolutions)) + ">";
            for (int f = I(0, 3); f > 0; --f) {
                static const char *const ids[] = {"FONT_BIG", "FONT_SMALL", "FONT_OTHER"};
                static const char *const bolds[] = {"true", "false", "TRUE"};
                static const char *const names[] = {"id", "name", "size", "bold", "texture_height"};
                const std::string values[] = {P(0.9) ? ids[I(0, 1)] : ids[2], Pick(FACES), std::to_string(I(0, 70)), Pick(bolds),
                                              P(0.5) ? "512" : std::to_string(I(70, 1024))};
                s += P(0.05) ? "<NOTE" : "<FONT";
                const std::string close = s.substr(s.size() - 4) == "NOTE" ? "</NOTE>" : "</FONT>";
                const int missing = P(0.05) ? I(0, 4) : -1;
                for (int k = 0; k < 5; ++k)
                    if (k != missing)
                        s += Attribute(names[k], values[k]);
                s += ">" + close;
            }
            s += "</SET>";
        }
        s += "</LANGUAGE>";
    }
    return s + end;
}
S_Quad Quad()
{
    static const float depths[] = {1.0f, 0.5f, 0.001f, 0.0f};
    return S_Quad{P(0.8) ? I(0, 255) : P(0.5) ? I(-300, 70000) : Pick({9, 32, 0, 256, 65536 + 'a'}), U32(), I(-5, 60), I(-5, 60), I(-100, 1300),
                  I(-100, 1100), P(0.5) ? Pick(depths) : F(-1, 2)};
}
void Test(std::vector<std::string> (&logs)[2])
{
    static const int widths[] = {640, 799, 800, 1023, 1024, 1600};
    S_World w = {};
    const bool old = P(0.2);
    w.major = old || P(0.8) ? 1 : I(0, 2);
    w.minor = old ? I(0, 1) : P(0.8) ? I(2, 12) : I(0, 2);
    w.width = Pick(widths);
    w.language = Pick(LANGUAGES);
    w.gdiFails = P(0.7) ? 0 : I(1, 4);
    w.gdiFailFrom = I(0, 3);
    w.gdiFailTo = w.gdiFailFrom + I(1, 3);
    w.extent = P(0.03);
    g_w = w;
    g_noLock = P(0.95) ? -1 : I(0, 8);

    // The files: each font's the manager may look for, there or not.
    std::map<std::string, std::string> files;
    const double there = P(0.5) ? 1.0 : P(0.5) ? 0.7 : 0.3;
    g_w.allTextures = P(0.5);
    std::vector<std::string> names = {"Text\\Fonts\\\\SYMBOLS"};
    const std::string set = std::to_string(w.width >= 1024 ? 3 : w.width >= 800 ? 2 : 1);
    for (const char *n : {"BIG", "SMALL", "SYMBOLS", "SUBTITLES3", "SUBTITLES"}) {
        for (const char *kind : {"Ce", "Japan", "Ansi"})
            names.push_back(std::string("Text\\Fonts\\") + kind + "\\Set" + set + "\\\\" + n);
        names.push_back(TextDirectory() + "Fonts\\Set" + set + "\\" + n);
        names.push_back("Text\\Czech\\Fonts\\Set" + set + "\\" + n);
    }
    for (const std::string &n : names) {
        // (A Japanese game's are by code, or the table's: any file has its count and first glyph.)
        if (P(there))
            files[n + ".tbl"] = n.find("Japan") != std::string::npos && !P(0.2) ? MapTable() : Table();
        if (P(1.0 - there))
            g_w.noTextures.push_back(n + ".tga");
        std::string &f = files[n + ".tbl"];
        uint32_t count = 0;
        std::memcpy(&count, f.data(), std::min<size_t>(4, f.size()));
        if (n.find("Japan\\Set") != std::string::npos && !f.empty() && (f.size() < 4 || count > 100))
            f = MapTable();
        if (f.empty())
            files.erase(n + ".tbl");
    }
    if (P(0.5))
        files[TextDirectory() + "FontConfig.hxml"] = Config(w.language);
    files["a.tbl"] = Table();
    files["m.tbl"] = MapTable();
    files["c.hxml"] = Config("Korean");
    g_w.noTextures.push_back("none.tga");

    std::vector<S_Step> steps(1);
    steps[0].kind = ACQUIRE;
    const bool busy = P(0.3);                           // (a small texture's glyphs)
    for (int n = I(3, 25); n > 0; --n) {
        S_Step s = {};
        s.kind = busy && P(0.8) ? (P(0.8) ? GLYPHS : SELECT) : I(0, STEPS - 1);
        if ((s.kind == RELEASE || s.kind == RELEASE_MEMBER) && P(0.5))
            s.kind = ACQUIRE;
        s.font = I(0, 1000);
        s.id = I(0, 7);
        s.flag = P(0.5);
        s.name = s.kind == ADD_GDI ? Pick(FACES) : s.kind == CONFIG ? (P(0.9) ? "c.hxml" : "none.hxml") : P(0.85) ? "a.tga" : "none.tga";
        s.name2 = s.kind == CONFIG ? "KOREAN" : P(0.15) ? "none.tbl" : s.kind == ADD_MAP ? "m.tbl" : "a.tbl";
        s.c = I(0, 70);
        s.a = P(0.4) ? 512 : I(160, 1024);
        s.b = P(0.4) ? 512 : I(70, 1024);
        if (s.kind == GLYPHS || s.kind == QUADS)
            for (int q = P(0.8) ? I(1, 8) : I(20, 90); q > 0; --q) {
                s.quads.push_back(Quad());
                if (busy && P(0.8))
                    s.quads.back().ch = 'a' + I(0, 12);
            }
        steps.push_back(s);
    }
    if (busy) {                                         // (the last font: a texture of few cells)
        S_Step s = {};
        s.kind = ADD_GDI;
        s.name = Pick(FACES);
        s.a = I(160, 300);
        s.b = I(70, 130);
        s.c = I(30, 60);
        s.id = 9;
        steps.insert(steps.begin() + 1, s);
    }
    for (int side = 0; side < 2; ++side) {
        StartSide(side, files);
        g_numGdi = 0;
        for (S_Step &s : steps) {
            if (busy && Shared() && NumFonts() && (s.kind == GLYPHS || s.kind == SELECT))
                s.font = int(NumFonts()) - 1;
            Log("step %d", s.kind);
            Run(s);
            Snap(true);
        }
        while (Shared()) {
            (g_side ? g_fontManager->m_batching : OShared()->batching) = false;
            g_side ? ReleaseFontManager() : OriginalAt<void (*)()>(0x0063df30)();
        }
        Snap(false);
        FreeImages();
        for (const auto &o : g_openFiles)
            Log("left open %s", o.second.name.c_str());
        logs[side].swap(g_log);
    }
}

void SetUp()
{
    SetUpProfileKit();
    for (void *&s : g_imageVt)
        s = reinterpret_cast<void *>(IM_Other);
    const struct {
        int slot;
        const void *to;
    } images[] = {{0x00, Fn(IM_Release)}, {0x08, Fn(IM_Open)}, {0x14, Fn(IM_Lock)}, {0x18, Fn(IM_Unlock)}, {0x20, Fn(IM_Fill)}},
      graph[] = {{0x18, Fn(G_ScrnX)}, {0x3C, Fn(G_LoadTexture)}, {0x40, Fn(G_CreateImage)}, {0x44, Fn(G_SetTexture)}, {0x88, Fn(G_DrawPrimitives)}};
    for (const auto &s : images)
        g_imageVt[s.slot / 4] = const_cast<void *>(s.to);
    for (const auto &s : graph)
        g_graphVt[s.slot / 4] = const_cast<void *>(s.to);
    RedirectOriginal(0x006b6a70, Fn(O_IsLanguage));
    RedirectOriginal(0x006b6ad0, Fn(O_GetLanguage));
    RedirectOriginal(0x0048fbc0, Fn(O_GetTextDirectory));
    RedirectOriginal(0x006b6d50, Fn(O_GetGameVersion));
    DWORD protection;
    VirtualProtect(OriginalAt<void *>(0x0080f020), 0x40, PAGE_READWRITE, &protection);
#define X(NAME, AT) *OriginalAt<const void **>(AT) = Fn(F_##NAME);
    GDI_FAKES(X)
#undef X
}

}  // namespace H

bool C_GameProfile::IsLanguage(const char *l) { return H::IsLanguage(l); }
C_str C_GameProfile::GetLanguage() { return C_str(H::g_w.language.c_str()); }
C_str C_GameProfile::GetTextDirectory() { return C_str(H::TextDirectory().c_str()); }
void __stdcall GetGameVersion(int *major, int *minor) { H::O_GetGameVersion(major, minor); }

int main()
{
    using namespace H;
    int exitCode = 0;
    if (!StartKit("font_diff", exitCode))
        return exitCode;
    SetUp();
    g_case = "Fonts";
    const int rounds = Rounds();
    for (g_round = 0; g_round < rounds; ++g_round) {
        std::vector<std::string> logs[2];
        Test(logs);
        CompareLogs(logs[0], logs[1]);
        ShowLogs(logs[0], logs[1]);
    }
    std::printf("font_diff: steps");
    for (int c : g_counts)
        std::printf(" %d", c);
    std::printf("\nfont_diff: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
