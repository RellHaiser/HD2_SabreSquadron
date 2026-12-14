// The text boxes as loggers (the menus' tests of what uses them): the port's C_TextBox functions, the original's
// redirected. A box is named by its first use since ResetBoxes ("box0" ...). Over interface_kit.inc and profile_kit.inc.
// The original's constructor is inlined at times: both sides' boxes are told by the fonts they acquire.
#include "game/text_box.h"
#include "ls3d/igraph.h"

namespace H {

std::vector<const void *> g_boxes;
void ResetBoxes() { g_boxes.clear(); }
int BoxIndex(const void *b)
{
    if (!b)
        return -1;
    for (size_t k = 0; k < g_boxes.size(); ++k)
        if (g_boxes[k] == b)
            return int(k);
    g_boxes.push_back(b);
    return int(g_boxes.size()) - 1;
}
void BoxLog(const void *b, const std::string &what) { g_log.push_back("box" + std::to_string(BoxIndex(b)) + " " + what); }
// The fields set straight into a box: margin, dimmed, colour.
std::string BoxFields(const void *b)
{
    const auto *p = static_cast<const C_TextBox *>(b);
    char text[64];
    std::snprintf(text, sizeof text, "margin %d dimmed %d colour %x", g_side ? p->m_margin : Ref<uint8_t>(b, 0x90),
                  g_side ? p->m_dimmed : Ref<uint8_t>(b, 0x71), unsigned(g_side ? p->m_colour : Ref<uint32_t>(b, 0x94)));
    return text;
}
std::string RunText(const C_str &text, int style) { return Quote(text) + " " + std::to_string(style & 0xFF); }
bool g_boxAnswer = true;
void BoxRender(const void *b) { BoxLog(b, "Render " + BoxFields(b)); }
void BoxDelete(const void *b)
{
    BoxLog(b, "deleted");
    g_boxes[size_t(BoxIndex(b))] = nullptr;
}
void BoxAttach(const void *b, const void *scene, const void *visual) { BoxLog(b, "AttachTo " + Name(scene) + " " + Name(visual) + " " + BoxFields(b)); }
void BoxRect(const void *b, const float *rect) { BoxLog(b, "SetRect " + Hex(Raw(rect, 28))); }
void BoxScroll(const void *b, int line) { BoxLog(b, "ScrollTo " + std::to_string(line)); }

#define TCB __attribute__((thiscall))
void *O_BoxFonts()
{
    Log("a box made");
    return nullptr;
}
void TCB OB_Release(void *) {}
void TCB OB_Render(void *b) { BoxRender(b); }
bool TCB OB_Scroll(void *b, int line)
{
    BoxScroll(b, line);
    return true;
}
void *TCB OB_Delete(void *b, unsigned)
{
    BoxDelete(b);
    std::free(b);
    return b;
}
void TCB OB_Clear(void *b) { BoxLog(b, "Clear"); }
bool TCB OB_AddText(void *b, const C_str &text, int style)
{
    BoxLog(b, "AddText " + RunText(text, style));
    return g_boxAnswer;
}
bool TCB OB_AddTextId(void *b, int id, int style)
{
    BoxLog(b, "AddTextId " + std::to_string(id) + " " + std::to_string(style & 0xFF));
    return g_boxAnswer;
}
bool TCB OB_SetText(void *b, const C_str &text, int style, int index)
{
    BoxLog(b, "SetText " + RunText(text, style) + " " + std::to_string(index));
    return g_boxAnswer;
}
bool TCB OB_SetTextId(void *b, int id, int style, int index)
{
    BoxLog(b, "SetTextId " + std::to_string(id) + " " + std::to_string(style) + " " + std::to_string(index));
    return g_boxAnswer;
}
void TCB OB_Attach(void *b, const void *scene, const void *visual) { BoxAttach(b, scene, visual); }
void TCB OB_Rect(void *b, const float *rect) { BoxRect(b, rect); }
void SetUpBoxes()
{
    const struct {
        uint32_t at;
        const void *to;
    } redirects[] = {
        {0x0063df00, reinterpret_cast<const void *>(O_BoxFonts)},    {0x0063df60, reinterpret_cast<const void *>(OB_Release)},
        {0x00644c80, reinterpret_cast<const void *>(OB_Clear)},      {0x00644830, reinterpret_cast<const void *>(OB_AddText)},
        {0x00644770, reinterpret_cast<const void *>(OB_AddTextId)},  {0x006446e0, reinterpret_cast<const void *>(OB_SetText)},
        {0x00644520, reinterpret_cast<const void *>(OB_SetTextId)},  {0x00644da0, reinterpret_cast<const void *>(OB_Attach)},
        {0x00644ea0, reinterpret_cast<const void *>(OB_Rect)},
    };
    for (const auto &r : redirects)
        RedirectOriginal(r.at, r.to);
    // (The plain box's and the video's tables.)
    for (uint32_t vt : {0x00810458u, 0x008158f8u}) {
        OriginalAt<const void **>(vt)[1] = reinterpret_cast<const void *>(OB_Render);
        OriginalAt<const void **>(vt)[2] = reinterpret_cast<const void *>(OB_Scroll);
        OriginalAt<const void **>(vt)[3] = reinterpret_cast<const void *>(OB_Delete);
    }
}

}  // namespace H

C_TextBox::C_TextBox()
{
    m_screenWidth = static_cast<int16_t>(GetIGraph()->ScrnX());
    m_screenHeight = static_cast<int16_t>(GetIGraph()->ScrnY());
    H::O_BoxFonts();
}
C_TextBox::~C_TextBox() { H::BoxDelete(this); }
S_TextLine::~S_TextLine() {}
void C_TextBox::UpdateScrollRange() {}
void C_TextBox::Render() { H::BoxRender(this); }
bool C_TextBox::ScrollTo(int line)
{
    H::BoxScroll(this, line);
    return true;
}
void C_TextBox::Clear() { H::OB_Clear(this); }
bool C_TextBox::AddText(const C_str &text, uint8_t style) { return H::OB_AddText(this, text, style); }
bool C_TextBox::AddTextId(int id, uint8_t style) { return H::OB_AddTextId(this, id, style); }
bool C_TextBox::SetText(const C_str &text, uint8_t style, int index) { return H::OB_SetText(this, text, style, index); }
bool C_TextBox::SetTextId(int id, int style, int index) { return H::OB_SetTextId(this, id, style, index); }
void C_TextBox::AttachTo(I3D_scene *scene, I3D_frame *visual) { H::BoxAttach(this, scene, visual); }
void C_TextBox::SetRect(const float *rect) { H::BoxRect(this, rect); }
