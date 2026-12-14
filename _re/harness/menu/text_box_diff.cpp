// The menus' text boxes (game/text_box.cpp, paged_text_box.cpp, video_text_box.cpp) against the original executable's
// (0x00643c20 .. 0x0064da90, 0x00688cb0). The three sources are compiled into this file, text_style.cpp is linked (the
// original's own list of styles on its side); the fonts are fakes with the same glyphs, the engine's quads, viewports and
// states loggers.
//
// Each round, one of:
// - a box (plain, paged or the video's) on a screen, with the game's styles and some made up (most of them flowed, some
//   placed, joined, wrapped, justified, as passwords, at their x), the unicode font on or off; then any sequence of its
//   functions: runs added, set, put in, taken out, edited, selected, hovered, scrolled to, the box attached to a visual,
//   drawn. After each step the whole box is compared: its fields, runs, lines, words, pieces, areas and pages;
// - the UTF-8 helpers on texts well formed or not.
//
// Not given:
// - a line that is not there to ScrollToLine (SelectRun's and SelectHovered's; the original reads past its lines);
// - a paged box's area added after its pages (the original's pages point into the areas' old place), a joined run on a
//   new page (flowed into a null line), a style freed under its pages;
// - a text the original wraps without end (a character, or the word after a first blank, wider than the line): the round
//   ends there (GetGlyph's count).
// build_text_box_diff.bat; HD2_PROFILE_ROUNDS (1,500; HD2_PROFILE_QUICK: 300), HD2_PROFILE_SEED.
#include <windows.h>

#include <algorithm>
#include <cctype>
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
#include "game/pending.h"
#include "game/profile.h"
#include "ls3d/i3d.h"
#include "ls3d/igraph.h"
#include "game/text_box.cpp"
#define DIMMED_ALPHA PAGED_DIMMED_ALPHA
#define CLIP_TOP_MARGIN PAGED_CLIP_TOP_MARGIN
#include "game/paged_text_box.cpp"
#undef DIMMED_ALPHA
#undef CLIP_TOP_MARGIN
#include "game/video_text_box.cpp"
#undef private
#undef protected

#include "original_exe.h"

#include "../interface/interface_kit.inc"
#include "../profile/profile_kit.inc"

namespace H {

#define TC __attribute__((thiscall))
template <class T> const void *Fn(T f) { return reinterpret_cast<const void *>(f); }

// ---- the world ----
int g_screenX, g_screenY;
bool g_unicode, g_batching;
int g_major, g_minor;
S_IGraphViewport g_viewport;
int g_depthLeft;                                        // (the glyphs a step may still ask for)
void *g_endless[5];
bool g_canEnd;
int __stdcall G_ScrnX(void *) { return g_screenX; }
int __stdcall G_ScrnY(void *) { return g_screenY; }
const S_IGraphViewport *__stdcall G_GetViewport(void *) { return &g_viewport; }
void __stdcall G_SetViewport(void *, const S_IGraphViewport &v)
{
    g_log.push_back("SetViewport " + Hex(Raw(&v, sizeof v)));
    g_viewport = v;
}
void __stdcall G_SetTexture(void *, void *texture, int stage) { Log("SetTexture %d %d", texture != nullptr, stage); }
void __stdcall G_DrawPrimitives(void *, int kind, int count, const S_FontVertex *v, int transformed)
{
    Log("DrawPrimitives %d %d %d", kind, count, transformed);
    for (int k = 0; k < (kind == 4 ? count + 2 : count * 3); ++k)
        g_log.push_back(" " + Hex(Raw(&v[k], 0x14)) + " " + Hex(Raw(&v[k].u, 8)));
}
void __stdcall UpdateWBound(void *visual)
{
    Log("%s UpdateWBoundProc", Name(visual).c_str());
    Ref<uint32_t>(visual, 0x1D0) |= VISFLAGS_WBOUND_VALID;
}

// ---- the fonts: the same glyphs on both sides ----
S_Glyph g_glyphs[256];
S_Glyph g_other;                                        // (over 255)
bool g_wideFonts;
const S_Glyph *Glyph(int ch)
{
    if (--g_depthLeft < 0) {
        if (g_side || !g_canEnd) {
            std::printf("FAIL [%s round %d] side %d asks for glyphs for ever\n", g_case, g_round, g_side);
            std::exit(3);
        }
        __builtin_longjmp(g_endless, 1);
    }
    return uint32_t(ch) < 256 ? &g_glyphs[ch] : &g_other;
}
void FontQuad(int id, int ch, uint32_t color, int width, int height, int x, int y, float z)
{
    // (A byte font's character: the original's upper bytes are its registers'.)
    ch = g_unicode ? ch : ch & 0xFF;
    Log("font%d quad %x %x %d %d %d %d %s", id, ch, color, width, height, x, y, FloatText(z).c_str());
}
class C_FakeFont : public C_Font {
public:
    void GrowVertices() override { Log("font%d grow", m_id); }
    void Flush() override { Log("font%d flush", m_id); }
    void ClearVertices() override { Log("font%d clear", m_id); }
    void Select() override { Log("font%d select", m_id); }
    const S_Glyph *GetGlyph(int ch) override { return Glyph(ch); }
    void AddQuad(int ch, uint32_t color, int width, int height, int x, int y, float z) override
    {
        FontQuad(m_id, ch, color, width, height, x, y, z);
    }
};
struct S_OFont {
    void **vt;
    uint8_t unknown[0x14];
    int id;
};
void TC OF_Other(S_OFont *f) { Log("font%d another slot", f->id); }
void TC OF_Select(S_OFont *f) { Log("font%d select", f->id); }
const S_Glyph *TC OF_Glyph(S_OFont *, int ch) { return Glyph(ch); }
void TC OF_Quad(S_OFont *f, int ch, uint32_t color, int width, int height, int x, int y, float z)
{
    FontQuad(f->id, ch, color, width, height, x, y, z);
}
void *g_oFontVt[] = {const_cast<void *>(Fn(OF_Other)),  const_cast<void *>(Fn(OF_Other)), const_cast<void *>(Fn(OF_Other)),
                     const_cast<void *>(Fn(OF_Other)),  const_cast<void *>(Fn(OF_Select)), const_cast<void *>(Fn(OF_Glyph)),
                     const_cast<void *>(Fn(OF_Quad))};
constexpr int FONTS = 5;                                // (the ids 2 .. 6: FONT_SUBTITLES is missing)
C_FakeFont g_pFonts[FONTS];
S_OFont g_oFonts[FONTS], *g_oFontList[FONTS];
struct S_OManager {
    uint32_t unknown00;
    int refs, set;
    S_OVec<S_OFont *> fonts;
    uint8_t batching;
} g_oManager;
C_FontManager g_pManager;
int FontIndex(const void *f)
{
    for (int k = 0; k < FONTS; ++k)
        if (f == (g_side ? static_cast<const void *>(&g_pFonts[k]) : &g_oFonts[k]))
            return k + 2;
    return f ? -1 : 0;
}
void *O_Acquire()
{
    Log("fonts acquired");
    return &g_oManager;
}
void TC O_Release(void *) { Log("fonts released"); }

// ---- the texts ----
const char *const TEXTS[] = {"", "a text", "Hold the bridge until the armour arrives", "ver. %d.%02d.%d", "\xC3\xA9t\xC3\xA9 \xE6\x97\xA5\xE6\x9C\xAC", "one"};
C_str *TC O_GetText(void *, C_str *out, int id) { return new (out) C_str(TEXTS[unsigned(id) % 6]); }
std::string g_string;
std::string AText()
{
    std::string s;
    static const char *const words[] = {"a", "bridge", "the", "commandos", "x-ray", "\xC3\xA9", "\xE6\x97\xA5\xE6\x9C\xAC", "\xF0\x9F\x98\x80", "\x80\xFE", "II",
                                        "  ", "\t", "\n", "wwwwwwwwwwwwwwwwwwwwwwww"};
    for (int n = P(0.1) ? 0 : P(0.8) ? I(1, 8) : I(8, 60); n > 0; --n) {
        s += P(0.97) ? Pick(words) : std::string(1, char(I(1, 255)));
        if (P(0.8))
            s += " ";
    }
    if (!s.empty() && P(0.6))
        s.pop_back();
    return s;
}

// ---- the original's box (the port's fields at the same places but for the lists) ----
constexpr uint32_t O_RUNS = 0x30, O_LINES = 0x44, O_PIECES = 0x58, O_PAGE = 0x9C, O_AREAS = 0xA0, O_PAGES = 0xB4;
#pragma pack(push, 1)
struct S_ORun {
    C_str text;
    uint8_t style;
};
#pragma pack(pop)
struct S_OLine {
    S_OVec<S_TextWord *> words;
    uint32_t unknown10;
    int16_t y, above, below, gap, remaining;
};
struct S_OPage {
    int room;
    bool overflows;
    const S_TextArea *area;
    S_OVec<S_OLine *> lines;
};
static_assert(sizeof(S_ORun) == 5 && sizeof(S_OLine) == 0x20 && offsetof(S_OLine, y) == 0x14 && sizeof(S_OPage) >= 0x1C, "the original's layouts");
int g_kind;                                             // 0 plain, 1 paged, 2 the video's
void *g_box;
bool g_freed;                                           // (a style freed)
C_TextBox *Box() { return static_cast<C_TextBox *>(g_box); }
C_PagedTextBox *Paged() { return static_cast<C_PagedTextBox *>(Box()); }
template <class T> size_t Size(const std::vector<T> &v) { return v.size(); }
template <class T> size_t Size(const S_OVec<T> &v) { return v.Size(); }
template <class T> const T &At(const std::vector<T> &v, size_t k) { return v[k]; }
template <class T> const T &At(const S_OVec<T> &v, size_t k) { return v.first[k]; }
template <class T> const S_OVec<T> &OList(uint32_t at) { return Ref<S_OVec<T>>(g_box, at); }
size_t NumLines() { return g_side ? Box()->m_lines.size() : OList<S_OLine *>(O_LINES).Size(); }
size_t NumPages() { return g_side ? Paged()->m_pages.size() : OList<S_OPage *>(O_PAGES).Size(); }
size_t NumRuns() { return g_side ? Box()->m_runs.size() : size_t(OList<S_ORun>(O_RUNS).Size()); }
// A field by the original's place.
#define FIELD(AT, NAME) (g_side ? Box()->NAME : Ref<decltype(C_TextBox::NAME)>(g_box, AT))

template <class L> void SnapLine(const L &l)
{
    Log(" line y %d above %d below %d gap %d remaining %d", l.y, l.above, l.below, l.gap, l.remaining);
    for (size_t k = 0; k < Size(l.words); ++k) {
        const S_TextWord &w = *At(l.words, k);
        g_log.push_back("  word " + Quote(w.text) + " " + std::to_string(w.style) + " " + std::to_string(w.width) + " " + std::to_string(w.x));
    }
}
template <class PAGE> void SnapPage(const PAGE &p, int area)
{
    Log(" page room %d overflows %d area %d", p.room, p.overflows, area);
    for (size_t k = 0; k < Size(p.lines); ++k)
        SnapLine(*At(p.lines, k));
}
template <class R> void SnapRuns(const R &runs)
{
    for (size_t k = 0; k < Size(runs); ++k)
        g_log.push_back(" run " + Quote(At(runs, k).text) + " " + std::to_string(At(runs, k).style));
}
void SnapPiece(const S_TextPiece &p)
{
    g_log.push_back(" piece " + Quote(p.text) + " " + std::to_string(p.style) + " " + std::to_string(p.width) + " " + std::to_string(p.height) +
                    " " + std::to_string(p.x) + " " + std::to_string(p.y));
}
void Snap()
{
    g_log.push_back("box " + Hex(Raw(&FIELD(0x04, m_screenWidth), 0x20)));
    Log(" font %d fonts %d style %d pen %d %d placed %d dimmed %d dirty %d overflows %d batching %d %d", FontIndex(FIELD(0x24, m_font)),
        g_side ? Box()->m_fonts == &g_pManager : Ref<void *>(g_box, 0x28) == &g_oManager, FIELD(0x2C, m_style) != nullptr, FIELD(0x6C, m_penX),
        FIELD(0x6E, m_penY), FIELD(0x70, m_placed), FIELD(0x71, m_dimmed), FIELD(0x72, m_dirty), FIELD(0x73, m_overflows), FIELD(0x74, m_batching),
        FIELD(0x76, m_unknown76));
    if (FIELD(0x2C, m_style) && !g_freed)
        g_log.push_back(" style " + Hex(Raw(FIELD(0x2C, m_style), 0x2E)));
    Log(" scroll %d of %d caret %d editing %d time %d selection %d hover %d margin %d colour %x background %x", FIELD(0x78, m_scroll),
        FIELD(0x7C, m_scrollRange), FIELD(0x80, m_caretOn), FIELD(0x81, m_editing), FIELD(0x84, m_caretTime), FIELD(0x88, m_selection),
        FIELD(0x8C, m_hover), FIELD(0x90, m_margin), FIELD(0x94, m_colour), FIELD(0x98, m_background));
    if (g_side) {
        SnapRuns(Box()->m_runs);
        for (const S_TextLine *l : Box()->m_lines)
            SnapLine(*l);
        for (const S_TextPiece *p : Box()->m_pieces)
            SnapPiece(*p);
    } else {
        SnapRuns(OList<S_ORun>(O_RUNS));
        for (size_t k = 0; k < NumLines(); ++k)
            SnapLine(*OList<S_OLine *>(O_LINES).first[k]);
        for (size_t k = 0; k < OList<S_TextPiece *>(O_PIECES).Size(); ++k)
            SnapPiece(*OList<S_TextPiece *>(O_PIECES).first[k]);
    }
    if (g_kind == 2) {
        Log(" first line %u", g_side ? static_cast<C_VideoTextBox *>(Box())->m_firstLine : Ref<unsigned>(g_box, 0x9C));
    } else if (g_kind == 1) {
        const S_OVec<S_TextArea> &oa = OList<S_TextArea>(O_AREAS);
        Log(" page %d", g_side ? Paged()->m_page : Ref<int>(g_box, O_PAGE));
        for (size_t k = 0; k < (g_side ? Paged()->m_areas.size() : oa.Size()); ++k)
            g_log.push_back(" area " + Hex(Raw(g_side ? &Paged()->m_areas[k] : &oa.first[k], sizeof(S_TextArea))));
        for (size_t k = 0; k < NumPages(); ++k) {
            if (g_side) {
                SnapPage(*Paged()->m_pages[k], Paged()->m_pages[k]->area);
            } else {
                const S_OPage &p = *OList<S_OPage *>(O_PAGES).first[k];
                SnapPage(p, int(p.area - oa.first));
            }
        }
    }
}

// ---- the steps ----
enum {
    ADD_TEXT, ADD_ID, SET_TEXT, SET_ID, INSERT, INSERT_ID, REMOVE, CLEAR, RUN_TEXT, EDIT, TICK, GET_SELECTION, SELECT_RUN, SELECTED_TEXT, SET_SELECTED,
    SET_HOVER, HOVER_AT, CLEAR_HOVER, SELECT_HOVERED, SCROLL_LINE, SCROLL_TO, RANGE, CENTRE, ATTACH, SET_RECT, RENDER, FIELDS, FREE_STYLE, SET_PAGE,
    RELAYOUT, PAGE_BREAK, FINISHED, STEPS
};
int g_counts[STEPS], g_ended;
struct S_Step {
    int kind, a, b, c, style;
    bool redo;
    std::string text;
    float rect[7];
};
int NumStyles() { return g_side ? NumTextStyles() : int(OriginalAt<S_OVec<void *> *>(0x008ae3fc)->Size()); }
// A step the original crashes on.
bool Refused(const S_Step &s)
{
    if (g_kind != 1 || !g_freed)
        return false;
    return s.kind != RENDER || FIELD(0x72, m_dirty);
}
// The line there: laid out first (then told to lay out again, at times).
bool HasLine(int line, bool redo)
{
    const bool dirty = FIELD(0x72, m_dirty);
    if (dirty)
        g_side ? void(Box()->GetScrollRange()) : void(OThis<int16_t>(0x00644230, g_box));
    if (line < 0 || line >= int(NumLines()))
        return false;
    if (dirty && redo)
        FIELD(0x72, m_dirty) = true;
    return true;
}
void LogText(const char *what, const C_str &text) { g_log.push_back(std::string(what) + " " + Quote(text)); }
void Run(const S_Step &s)
{
    if (Refused(s))
        return;
    g_counts[s.kind] += g_side;
    void *const o = g_box;
    C_TextBox *const p = Box();
    const C_str text(s.text.c_str());
    const bool port = g_side != 0;
    // (An index: the runs' or the lines', at times past them or with its upper half set.)
    const int index = s.a;
    C_str out;
    switch (s.kind) {
    case ADD_TEXT: Log("AddText %d", port ? p->AddText(text, uint8_t(s.style)) : OThis<bool>(0x00644830, o, &text, s.style)); break;
    case ADD_ID: Log("AddTextId %d", port ? p->AddTextId(s.b, uint8_t(s.style)) : OThis<bool>(0x00644770, o, s.b, s.style)); break;
    case SET_TEXT: Log("SetText %d", port ? p->SetText(text, uint8_t(s.style), index) : OThis<bool>(0x006446e0, o, &text, s.style, index)); break;
    case SET_ID: {
        const int style = s.redo ? 0x28 : s.style, id = s.redo ? (s.b % 2 ? 3 : 1) : s.b;
        Log("SetTextId %d", port ? p->SetTextId(id, style, index) : OThis<bool>(0x00644520, o, id, style, index));
        break;
    }
    case INSERT: Log("InsertText %d", port ? p->InsertText(text, uint8_t(s.style), index) : OThis<bool>(0x00644b20, o, &text, s.style, index)); break;
    case INSERT_ID: Log("InsertTextId %d", port ? p->InsertTextId(s.b, uint8_t(s.style), index) : OThis<bool>(0x00644a50, o, s.b, s.style, index)); break;
    case REMOVE: Log("RemoveRun %d", port ? p->RemoveRun(index) : OThis<bool>(0x00644bb0, o, index)); break;
    case CLEAR: port ? p->Clear() : OThis<void>(0x00644c80, o); break;
    case RUN_TEXT:
        if (port)
            out = p->GetRunText(index);
        else
            OThis<void *>(0x00643dd0, o, &out, index);
        LogText("GetRunText", out);
        break;
    case EDIT: Log("EditRun %d", port ? p->EditRun(index) : OThis<bool>(0x00643c20, o, index)); break;
    case TICK: port ? p->TickCaret(s.b * 60) : OThis<void>(0x00644280, o, s.b * 60); break;
    case GET_SELECTION: Log("GetSelection %d", port ? p->GetSelection() : OThis<int16_t>(0x00643fb0, o)); break;
    case SELECT_RUN:
        if (int16_t(index) >= 0 && size_t(int16_t(index)) < NumRuns() && !FIELD(0x81, m_editing) && !HasLine(int16_t(index), s.redo))
            break;
        Log("SelectRun %d", port ? p->SelectRun(index) : OThis<int16_t>(0x00643f50, o, index));
        break;
    case SELECTED_TEXT:
        if (port)
            out = p->GetSelectedText();
        else
            OThis<void *>(0x006443a0, o, &out);
        LogText("GetSelectedText", out);
        break;
    case SET_SELECTED: Log("SetSelectedText %d", port ? p->SetSelectedText(text) : OThis<bool>(0x00644320, o, &text)); break;
    case SET_HOVER: Log("SetHover %d", port ? p->SetHover(index) : OThis<bool>(0x00644090, o, index)); break;
    case HOVER_AT: {
        const int y = int(s.rect[0]);
        Log("HoverAt %d", port ? p->HoverAt(s.b, y) : OThis<bool>(0x006440e0, o, s.b, y));
        break;
    }
    case CLEAR_HOVER: Log("ClearHover %d", port ? p->ClearHover() : OThis<bool>(0x00644120, o)); break;
    case SELECT_HOVERED:
        if (FIELD(0x8C, m_hover) != -1 && !HasLine(FIELD(0x8C, m_hover), s.redo))
            break;
        Log("SelectHovered %d", port ? p->SelectHovered() : OThis<int16_t>(0x00643f10, o));
        break;
    case SCROLL_LINE:
        if (HasLine(int16_t(index), s.redo))
            Log("ScrollToLine %d", port ? p->ScrollToLine(index) : OThis<bool>(0x00643e40, o, index));
        break;
    case SCROLL_TO:
        Log("ScrollTo %d scroll %d", port ? p->ScrollTo(s.b * 7 - 60) : reinterpret_cast<bool(TC *)(void *, int)>((*static_cast<void ***>(o))[2])(o, s.b * 7 - 60),
            port ? p->GetScroll() : OThis<int>(0x00644270, o));
        break;
    case RANGE: Log("GetScrollRange %d", port ? p->GetScrollRange() : OThis<int16_t>(0x00644230, o)); break;
    case CENTRE: {
        S_vector4 v;
        if (port)
            v = p->GetLineCentre(index);
        else
            OThis<void *>(0x00643ca0, o, &v, index);
        g_log.push_back("GetLineCentre " + Hex(Raw(&v, 12)));   // (the original's w is its stack's)
        break;
    }
    case ATTACH: {
        // (A paged box's: an area, before its pages.)
        I3D_scene *scene = s.b < 90 ? reinterpret_cast<I3D_scene *>(FrameAt(8)) : nullptr;
        I3D_frame *visual = s.c < 95 ? FrameAt(s.c % 8) : nullptr;
        Ref<void *>(FrameAt(8), 0x15C) = s.b % 10 ? FrameAt(9) : nullptr;
        if (g_kind == 1 && s.redo) {
            if (NumPages() == 0)
                port ? Paged()->AddArea(scene, visual) : OThis<void>(0x0064b200, o, scene, visual);
        } else {
            port ? p->AttachTo(scene, visual) : OThis<void>(0x00644da0, o, scene, visual);
        }
        break;
    }
    case SET_RECT: port ? p->SetRect(s.rect) : OThis<void>(0x00644ea0, o, s.rect); break;
    case RENDER:
        if (port)
            p->Render();
        else
            reinterpret_cast<void(TC *)(void *)>((*static_cast<void ***>(o))[1])(o);
        break;
    case FIELDS:
        switch (s.a & 7) {
        case 0: FIELD(0x71, m_dimmed) = s.redo; break;
        case 1: FIELD(0x94, m_colour) = s.redo ? 0 : 0x80123456; break;
        case 2: FIELD(0x98, m_background) = s.redo ? 0 : 0x80ABCDEF; break;
        case 3: FIELD(0x90, m_margin) = uint8_t(s.b); break;
        case 4: g_oManager.batching = g_pManager.m_batching = s.redo; break;
        case 5: g_textBoxOutline = *OriginalAt<bool *>(0x008ae600) = s.redo; break;
        case 6: g_textBoxStep76 = *OriginalAt<int *>(0x008ae604) = s.b - 50; break;
        default: FIELD(0x76, m_unknown76) = int16_t(s.b - 50);
        }
        break;
    case FREE_STYLE: {
        // (One in use, so the next lay-out or drawing meets it.)
        if (!s.redo || NumRuns() == 0 || s.b > 30)
            break;
        const size_t run = size_t(s.c) % NumRuns();
        const int style = port ? p->m_runs[run].style : OList<S_ORun>(O_RUNS).first[run].style;
        if (style < 90)
            break;
        port ? ReleaseTextStyle(style) : OFast<void>(0x00643bf0, style);
        g_freed = true;
        break;
    }
    case SET_PAGE:
        if (g_kind == 1) {
            port ? Paged()->SetPage(index) : OThis<void>(0x0064bb30, o, index);
            Log("pages %d", port ? Paged()->NumPages() : OFast<int>(0x0064bb60, o));
        }
        break;
    case RELAYOUT:
        if (g_kind == 1)
            port ? Paged()->Relayout() : OFast<void>(0x0064bb80, o);
        break;
    case PAGE_BREAK:
        if (g_kind == 1)
            Log("LastPageBreak %d", port ? Paged()->LastPageBreak() : OFast<int>(0x0064bb90, o));
        break;
    case FINISHED:
        if (g_kind == 2)
            Log("Finished %d", port ? static_cast<C_VideoTextBox *>(p)->Finished() : OFast<bool>(0x0064bfe0, o));
        break;
    }
}

S_TextStyleDesc AStyle(bool plain)
{
    S_TextStyleDesc d = {};
    d.font = P(0.97) ? I(2, 6) : I(0, 1);
    d.color = U32();
    d.size = P(0.97) ? F(0.015f, 0.05f) : 0.0f;
    d.width = P(0.7) ? 0.0f : F(0.05f, 0.5f);
    const bool placed = !plain && P(0.2);
    d.x = placed || P(0.2) ? F(-0.05f, 1.0f) : -1.0f;
    d.y = placed ? F(-0.05f, 1.0f) : -1.0f;
    d.below = P(0.5) ? 0.0f : F(0, 0.03f);
    d.above = P(0.5) ? 0.0f : F(0, 0.03f);
    d.unknown20 = I(0, 3);
    d.align = P(0.97) ? I(1, 4) : I(0, 6);
    d.valign = P(0.97) ? I(1, 3) : I(0, 4);
    d.joins = P(0.4);
    d.wraps = P(0.75);
    for (uint32_t flag : {STYLE_PASSWORD, STYLE_NEW_LINE, STYLE_AT_X, STYLE_CENTRED, STYLE_NEW_PAGE})
        if (P(0.12))
            d.flags30 |= flag;
    return d;
}
bool PagedStyle(int style)                              // (not joined on a new page)
{
    const S_TextStyleDesc *d = GetTextStyle(style);
    return !d || !(d->flags30 & STYLE_NEW_PAGE) || !d->joins || (d->flags30 & STYLE_NEW_LINE);
}
bool TestBox(std::vector<std::string> (&logs)[2])
{
    static const int screens[][2] = {{640, 480}, {800, 600}, {1024, 768}, {1600, 1200}, {1920, 1080}};
    const int screen = I(0, 4);
    g_screenX = screens[screen][0];
    g_screenY = screens[screen][1];
    g_unicode = P(0.4);
    g_major = I(1, 2);
    g_minor = I(0, 12);
    *OriginalAt<int *>(0x00845070) = g_major;
    *OriginalAt<int *>(0x00845074) = g_minor;
    *OriginalAt<uint8_t *>(0x008aea3c) = g_unicode;
    g_gameProfile.m_unicodeFont = g_unicode;
    for (S_Glyph &g : g_glyphs)
        g = S_Glyph{F(0, 1), F(0, 1), F(0, 1), F(0, 1), F(0.2f, 1.1f)};
    for (int blank : {9, 10, 13, 32, 127})
        g_glyphs[blank].aspect = 0.0f;
    if (P(0.1))
        g_glyphs['*'].aspect = 0.0f;
    if (P(0.1))
        g_glyphs['_'].aspect = 0.0f;
    g_other = S_Glyph{0.1f, 0.2f, 0.3f, 0.4f, P(0.9) ? F(0.5f, 1.2f) : 0.0f};
    g_kind = P(0.55) ? 0 : P(0.75) || !OriginalHas(0x00688cc0) ? 1 : 2;   // (no video text box in the server)
    const int kind = g_kind;
    const bool onlyText = P(0.2);                       // (the flowed ones alone: long paragraphs)

    // The styles: the game's 90, then the made up ones (the same places on both sides).
    std::vector<int> styles;
    for (int k = I(3, 10); k > 0; --k) {
        const S_TextStyleDesc d = AStyle(onlyText);
        const int style = CreateTextStyle(d), other = OFast<int>(0x00643c00, &d);
        CHECK(style == other, "the styles' places %d %d", style, other);
        styles.push_back(style);
    }
    const std::vector<int> made = styles;
    for (int k = I(0, 4); k > 0; --k)
        styles.push_back(I(0, 89));
    if (kind == 1)
        styles.erase(std::remove_if(styles.begin(), styles.end(), [](int s) { return !PagedStyle(s); }), styles.end());
    if (styles.empty())
        styles.push_back(0);

    for (int k = 0; k < 10; ++k) {
        RandomFrame(k);
        uint8_t *f = g_arena.frames[k];
        const bool off = P(0.15);                       // (partly or wholly off the screen)
        const float x = off ? F(-1.0f, 1.3f) : F(-0.1f, 0.8f), y = off ? F(-0.8f, 1.2f) : F(-0.1f, 0.6f), w = P(0.9) ? F(0.1f, 0.8f) : F(0.0f, 0.1f), h = F(0.02f, 0.6f);
        Ref<S_vector>(f, 0x170) = S_vector(x, -y - h, 0);
        Ref<S_vector>(f, 0x180) = S_vector(x + w, -y, 0);
        Ref<uint32_t>(f, 0x1D0) = P(0.5) ? VISFLAGS_WBOUND_VALID : 0;
    }
    FrameAt(8)->m_frameFlags = 0;
    Ref<float>(FrameAt(9), 0x124) = F(0.01f, 0.5f);
    Ref<float>(FrameAt(9), 0x128) = F(1.0f, 6.0f);
    g_arenaStart = g_arena;

    std::vector<S_Step> steps;
    for (int n = I(6, 50), k = 0; k < n; ++k) {
        S_Step s = {};
        s.kind = k == 1 ? (P(0.7) ? ATTACH : SET_RECT) : k < 5 ? ADD_TEXT : P(0.25) ? RENDER : P(0.2) ? I(ADD_TEXT, INSERT_ID) : I(0, STEPS - 1);
        if (s.kind == CLEAR && P(0.7))
            s.kind = ADD_TEXT;
        s.a = P(0.8) ? I(0, 6) : P(0.7) ? I(-2, 40) : I(-1, 6) + (I(-2, 2) << 16);
        s.b = I(0, 99);
        s.c = I(0, 99);
        s.redo = P(0.5);
        s.style = styles[size_t(I(0, int(styles.size()) - 1))];
        s.text = AText();
        const float reach = P(0.85) ? 0.7f : 1.3f, before = reach > 1 ? -600.0f : -50.0f;
        const float x = F(before, float(g_screenX) * reach), y = F(before, float(g_screenY) * reach), w = F(30, 700), h = F(10, 500);
        // (Its width and height given apart: any.)
        const float rect[] = {x, y + h, x + w, y, w, h, F(0.1f, 1)};
        std::copy(rect, rect + 7, s.rect);
        steps.push_back(s);
        // (Edited: the caret's time and the drawing, a few times.)
        if (s.kind == EDIT && P(0.7)) {
            steps.back().a = I(0, 3);
            for (int times = I(1, 5); times-- > 0;) {
                s.kind = TICK;
                s.b = P(0.8) ? I(0, 9) : I(0, 20);
                steps.push_back(s);
                s.kind = RENDER;
                steps.push_back(s);
            }
        }
        if (kind == 1 && (k == 0 || (k < 3 && P(0.4)))) {
            s.kind = ATTACH;
            s.redo = true;
            s.b = 1;
            s.c = I(0, 94);
            steps.push_back(s);
        }
    }

    for (int side = 0; side < 2; ++side) {
        g_freed = false;
        g_arena = g_arenaStart;
        g_viewport = S_IGraphViewport{I(0, 0), 0, g_screenX, g_screenY, 0.0f, 1.0f};
        g_oManager.batching = g_pManager.m_batching = false;
        g_textBoxOutline = *OriginalAt<bool *>(0x008ae600) = false;
        g_textBoxStep76 = *OriginalAt<int *>(0x008ae604) = 0;
        StartSide(side, {});
        g_depthLeft = 1000000;
        if (side) {
            g_box = kind == 0 ? new C_TextBox() : kind == 1 ? static_cast<C_TextBox *>(new C_PagedTextBox()) : new C_VideoTextBox();
        } else {
            g_box = std::calloc(1, 0xC8);
            OThis<void *>(0x00496cc0, g_box);
            if (kind)
                Ref<void *>(g_box, 0) = OriginalAt<void *>(kind == 1 ? 0x008154a4 : 0x008158f8);
        }
        Snap();
        void *exceptions;
        __asm__ volatile("movl %%fs:0, %0" : "=r"(exceptions));
        static volatile size_t done;
        static void *volatile chain;
        chain = exceptions;
        g_canEnd = true;
        if (__builtin_setjmp(g_endless) == 0) {
            for (done = 0; done < steps.size(); done = done + 1) {
                g_depthLeft = 150000;
                Log("step %d", steps[done].kind);
                Run(steps[done]);
                Snap();
            }
            g_depthLeft = 1000000;
            g_canEnd = false;
            if (g_side)
                delete Box();
            else
                reinterpret_cast<void *(TC *)(void *, unsigned)>((*static_cast<void ***>(g_box))[3])(g_box, 1);
        } else {
            // (Wrapped without end: the steps before it compared, the box left.)
            __asm__ volatile("movl %0, %%fs:0" : : "r"(chain));
            while (g_log.back() != "step " + std::to_string(steps[done].kind))
                g_log.pop_back();
            g_log.pop_back();
            steps.resize(done);
            ++g_ended;
            Log("fonts released");
        }
        g_canEnd = false;
        g_log.push_back("quad " + Hex(Raw(side ? g_textBoxQuad : OriginalAt<S_FontVertex *>(0x008ae410), 0x14)));
        logs[g_side].swap(g_log);
    }
    for (int s : made) {
        ReleaseTextStyle(s);
        OFast<void>(0x00643bf0, s);
    }
    return true;
}

// ---- the UTF-8 helpers ----
void TestUtf8(std::vector<std::string> (&logs)[2])
{
    std::vector<std::string> texts;
    std::vector<uint32_t> codes;
    std::vector<std::vector<uint16_t>> wides;
    for (int n = 0; n < 30; ++n) {
        std::string s = P(0.6) ? AText() : "";
        for (int k = P(0.7) ? 0 : I(1, 6); k > 0; --k)
            s += char(P(0.5) ? I(0x80, 0xFF) : I(1, 255));
        if (P(0.3)) {
            static const uint8_t leads[] = {0xC1, 0xC2, 0xDF, 0xE0, 0xE1, 0xED, 0xEF, 0xF0, 0xF3, 0xF4, 0xF5, 0xF8, 0xFC};
            static const uint8_t bytes[] = {0x7F, 0x80, 0x8F, 0x90, 0x9F, 0xA0, 0xBF, 0xC0};
            s = std::string(1, char(Pick(leads))) + char(Pick(bytes)) + char(Pick(bytes)) + char(Pick(bytes)) + "abc";
        }
        texts.push_back(s);
        static const uint32_t edges[] = {0x7F, 0x80, 0x7FF, 0x800, 0xD7FF, 0xD800, 0xDFFF, 0xE000, 0xFFFF, 0x10000, 0x10FFFF, 0x1FFFFF, 0x200000, 0xFFFFFFFF};
        codes.push_back(P(0.6) ? Pick(edges) : U32() >> I(0, 31));
        std::vector<uint16_t> w;
        for (int k = I(0, 4); k > 0; --k)
            w.push_back(uint16_t(P(0.7) ? I(1, 0x3002) : P(0.5) ? 0x3000 : 0x3001));
        w.push_back(0);
        wides.push_back(w);
    }
    for (int side = 0; side < 2; ++side) {
        StartSide(side, {});
        for (size_t n = 0; n < texts.size(); ++n) {
            const char *t = texts[n].c_str();
            const auto *b = reinterpret_cast<const uint8_t *>(t);
            for (int length : {0, 1, 2, 3, int(texts[n].size())}) {
                uint32_t code = 77;
                const int bytes = side ? DecodeUtf8(&code, t, length) : OFast<int>(0x0064d830, &code, t, length);
                Log("decode %d %x", bytes, code);
            }
            Log("legal %d", side ? IsLegalUtf8Range(b, b + texts[n].size()) : OFast<bool>(0x0064d3d0, b, b + texts[n].size()));
            Log("sequences %d", side ? HasUtf8Sequences(t) : OFast<bool>(0x0064d9e0, t));
            Log("cjk %d", side ? HasCjkCharacters(wides[n].data()) : OFast<bool>(0x0064da80, wides[n].data()));
            for (int room = 0; room < 7; ++room) {
                char out[8] = "#######";
                const int bytes = side ? EncodeUtf8(out, &codes[n], room) : OFast<int>(0x0064d910, static_cast<char *>(out), &codes[n], room);
                g_log.push_back("encode " + std::to_string(bytes) + " " + Hex(Raw(out, 8)));
            }
        }
        Log("screen");
        side ? ReadScreenSize(1, 2) : OriginalAt<void(__stdcall *)(int, int)>(0x00648190)(1, 2);
        logs[side].swap(g_log);
    }
}

void SetUp()
{
    SetUpProfileKit();
    const struct {
        int slot;
        const void *to;
    } graph[] = {{0x18, Fn(G_ScrnX)},       {0x1C, Fn(G_ScrnY)},       {0x44, Fn(G_SetTexture)},
                 {0x7C, Fn(G_SetViewport)}, {0x80, Fn(G_GetViewport)}, {0x88, Fn(G_DrawPrimitives)}};
    for (const auto &s : graph)
        g_graphVt[s.slot / 4] = const_cast<void *>(s.to);
    RedirectOriginal(0x0063df00, Fn(O_Acquire));
    RedirectOriginal(0x0063df60, Fn(O_Release));
    RedirectOriginal(0x006e5380, Fn(O_GetText));
    RedirectOriginal(0x007e5356, Fn(UpdateWBound));
    for (int k = 0; k < FONTS; ++k) {
        g_pFonts[k].m_id = k + 2;
        g_pManager.m_fonts.push_back(&g_pFonts[k]);
        g_oFonts[k] = S_OFont{g_oFontVt, {}, k + 2};
        g_oFontList[k] = &g_oFonts[k];
    }
    g_oManager.fonts = S_OVec<S_OFont *>{0, g_oFontList, g_oFontList + FONTS, g_oFontList + FONTS};
    LoadTextStyles();
    OThis<void>(0x00642150, OriginalAt<void *>(0x008ae3f8));
}

}  // namespace H

C_FontManager *AcquireFontManager()
{
    H::Log("fonts acquired");
    return &H::g_pManager;
}
void C_FontManager::Release() { H::Log("fonts released"); }
C_Font *C_FontManager::FindFont(int id)
{
    for (C_Font *font : m_fonts)
        if (font->GetId() == id)
            return font;
    return nullptr;
}
C_str C_GameTexts::Get(int id) const { return C_str(H::TEXTS[unsigned(id) % 6]); }
void __stdcall GetGameVersion(int *major, int *minor)
{
    *major = H::g_major;
    *minor = H::g_minor;
}
void __stdcall I3D_visual::UpdateWBoundProc() { H::UpdateWBound(this); }

int main()
{
    using namespace H;
    int exitCode = 0;
    if (!StartKit("text_box_diff", exitCode))
        return exitCode;
    SetUp();
    const int rounds = Rounds();
    for (g_round = 0; g_round < rounds; ++g_round) {
        std::vector<std::string> logs[2];
        const bool utf8 = P(0.05);
        g_case = utf8 ? "Utf8" : "Box";
        if (utf8)
            TestUtf8(logs);
        else
            TestBox(logs);
        CompareLogs(logs[0], logs[1]);
        ShowLogs(logs[0], logs[1]);
    }
    std::printf("text_box_diff: steps");
    for (int c : g_counts)
        std::printf(" %d", c);
    std::printf("; %d rounds wrapped without end\ntext_box_diff: %d checks, %d failures\n", g_ended, checks, failures);
    return failures != 0;
}
