// game/console.cpp, and GetConsole (globals.cpp): a console made, typed into, drawn and ended; the window's messages to the
// one console (made on the first call, kept for the whole run: its history fills).
namespace H {
alignas(16) uint8_t g_origConsole[0x80];
void *g_widgetVt[2][4], *g_widget[4];
int g_answer;   // (a system call's answers: one more each time)
template <class T> T Answer(const char *name)
{
    Log("%s -> %d", name, ++g_answer);
    return reinterpret_cast<T>(uintptr_t(g_answer));
}
void TC WidgetDraw(void *w, HDC dc) { Log("widget %d Draw %p", int(static_cast<void **>(w) - g_widget), static_cast<void *>(dc)); }
void *TC WidgetDelete(void *w, int) { Log("widget %d deleted", int(static_cast<void **>(w) - g_widget)); return w; }
void TC WidgetDeletePort(void *w) { WidgetDelete(w, 1); }

// The application and its state.
alignas(16) uint8_t g_app[2][sizeof(C_GameApp) + 16], g_state[2][sizeof(C_GameMenu) + 16];
void *g_stateVt[2][0x20];
int g_stateType;
void *AppNow() { return g_app[g_side]; }
void TC StateSet(void *s, int state) { Log("state %d SetState %d", s == g_state[g_side], state); }
int TC StateType(void *) { return g_stateType; }
void *__cdecl O_GetGameApp() { return AppNow(); }

std::string RectText(const RECT &r)
{
    char text[60];
    std::snprintf(text, sizeof text, "(%ld %ld %ld %ld)", r.left, r.top, r.right, r.bottom);
    return text;
}

void ConsoleSetUp()
{
    for (int s = 0; s < 2; ++s) {
        g_widgetVt[s][0] = reinterpret_cast<void *>(WidgetDelete);
        g_widgetVt[s][1 + s] = reinterpret_cast<void *>(WidgetDraw);
    }
    g_widgetVt[1][1] = reinterpret_cast<void *>(WidgetDeletePort);
    g_stateVt[0][0x24 / 4] = reinterpret_cast<void *>(StateSet);
    g_stateVt[0][0x1C / 4] = reinterpret_cast<void *>(StateType);
    g_stateVt[1][Slot(&C_GameState::SetState)] = reinterpret_cast<void *>(StateSet);
    g_stateVt[1][Slot(&C_GameState::GetTypeId)] = reinterpret_cast<void *>(StateType);
    for (int s = 0; s < 2; ++s)
        Put(g_state[s], 0, g_stateVt[s]);
    RedirectOriginal(0x006dcd10, Fn(O_GetGameApp));
    const struct {
        uint32_t slot;
        const void *to;
    } imports[] = {
        {0x0080f1b8, Fn(X_InitializeCriticalSection)}, {0x0080f1b0, Fn(X_DeleteCriticalSection)}, {0x0080f1a8, Fn(X_EnterCriticalSection)},
        {0x0080f1ac, Fn(X_LeaveCriticalSection)}, {0x0080f344, Fn(X_GetDC)}, {0x0080f34c, Fn(X_ReleaseDC)}, {0x0080f034, Fn(X_SelectObject)},
        {0x0080f03c, Fn(X_SetBkColor)}, {0x0080f04c, Fn(X_SetBkMode)}, {0x0080f348, Fn(X_DrawTextA)}, {0x0080f368, Fn(X_InvalidateRect)},
        {0x0080f350, Fn(X_BeginPaint)}, {0x0080f354, Fn(X_GetClientRect)}, {0x0080f358, Fn(X_EndPaint)}, {0x0080f35c, Fn(X_SetScrollRange)},
        {0x0080f360, Fn(X_SetScrollPos)}, {0x0080f364, Fn(X_DefWindowProcA)}, {0x0080f3c0, Fn(X_LoadIconA)}, {0x0080f338, Fn(X_LoadCursorA)},
        {0x0080f048, Fn(X_GetStockObject)}, {0x0080f33c, Fn(X_RegisterClassExA)}, {0x0080f340, Fn(X_CreateWindowExA)}, {0x0080f3dc, Fn(X_ShowWindow)},
        {0x0080f050, Fn(X_GetDeviceCaps)}, {0x0080f0dc, Fn(X_MulDiv)}, {0x0080f054, Fn(X_CreateFontA)}, {0x0080f390, Fn(X_MessageBoxA)},
        {0x0080f1a4, Fn(X_MultiByteToWideChar)}, {0x0080f178, Fn(X_FindFirstFileA)}, {0x0080f0a0, Fn(X_FindNextFileA)}, {0x0080f17c, Fn(X_FindClose)},
    };
    for (const auto &i : imports) {
        DWORD old;
        VirtualProtect(OriginalAt<void *>(i.slot), 4, PAGE_READWRITE, &old);
        *OriginalAt<const void **>(i.slot) = i.to;
    }
}

void LogConsole(void *console)
{
    const auto line = [](const char *list, const char *text) { Log(" %s '%s'", list, text); };
    if (g_side) {
        C_Console *const c = static_cast<C_Console *>(console);
        Log("console window %p font %p client %s scroll %d input '%s' history %u commands %u", static_cast<void *>(c->m_window),
            static_cast<void *>(c->m_font), RectText(c->m_client).c_str(), c->m_scrollPos, c->m_input, unsigned(c->m_history.size()), unsigned(c->m_commands.size()));
        for (const char *text : c->m_history)
            line("history", text);
        for (const char *text : c->m_commands)
            line("command", text);
        return;
    }
    // (The original's lists: the head node at +4, the size at +8; a node: next, previous, value.)
    Log("console window %p font %p client %s scroll %d input '%s' history %u commands %u", At<void *>(console, 4), At<void *>(console, 8),
        RectText(At<RECT>(console, 0xC)).c_str(), At<int>(console, 0x28), At<char *>(console, 0x44), At<uint32_t>(console, 0x34), At<uint32_t>(console, 0x40));
    for (const uint32_t at : {0x30u, 0x3Cu}) {
        void **const head = At<void **>(console, at);
        for (void **n = static_cast<void **>(head[0]); n != head; n = static_cast<void **>(n[0]))
            line(at == 0x30 ? "history" : "command", static_cast<char *>(n[2]));
    }
}
std::string ConsoleInput(void *console) { return g_side ? static_cast<C_Console *>(console)->m_input : At<char *>(console, 0x44); }
void ConsoleChar(void *console, int ch)
{
    if (ch == 8 && ConsoleInput(console).empty())
        return;   // (not given)
    g_side ? static_cast<C_Console *>(console)->OnChar(char(ch)) : This<void, int>(0x00744c60, console, ch);
}
void ConsolePop(void *console)
{
    char *const command = g_side ? static_cast<C_Console *>(console)->PopCommand() : This<char *>(0x00744c10, console);
    Log("command %s", command ? command : "null");
    std::free(command);
}

void Console()
{
    struct S_Op {
        int kind, ch, value;
        std::string text;
        RECT rect;
    };
    std::vector<S_Op> ops;
    for (int n = I(5, 60); n > 0; --n) {
        S_Op o = {I(0, 12), P(0.15) ? 13 : P(0.15) ? 8 : P(0.05) ? I(-128, 127) : I(32, 126), int(U32()), {}, {I(-9, 9), I(0, 400), I(0, 900), I(0, 900)}};
        for (int k = I(0, 30); k > 0; --k)
            o.text += char(I(33, 126));
        ops.push_back(o);
    }
    const bool full = P(0.05), longLine = P(0.1);
    const int widgets = I(0, 3);
    RunSides("Console", [] { g_answer = 0x100; }, [&] {
        std::memset(g_origConsole, 0, sizeof g_origConsole);
        void *console = g_origConsole;
        if (g_side)
            console = new C_Console;
        else
            This<void *>(0x007447a0, console);
        LogConsole(console);
        for (int w = 0; w < widgets; ++w)
            g_widget[w] = g_widgetVt[g_side];
        if (g_side) {
            for (int w = 0; w < widgets; ++w)
                static_cast<C_Console *>(console)->AddWidget(reinterpret_cast<C_ConsoleWidget *>(&g_widget[w]));
        } else if (widgets) {
            void **list = static_cast<void **>(std::malloc(sizeof(void *) * 4));
            for (int w = 0; w < widgets; ++w)
                list[w] = &g_widget[w];
            Put(console, 0x64, list);
            Put(console, 0x68, list + widgets);
            Put(console, 0x6C, list + 4);
        }
        if (longLine)
            for (int k = 0; k < 60; ++k)
                ConsoleChar(console, 'a' + k % 26);
        if (full)
            for (int k = 0; k < 99; ++k)
                g_side ? static_cast<C_Console *>(console)->AddLine(ops[0].text.c_str()) : This<void, const char *>(0x00744cd0, console, ops[0].text.c_str());
        for (const S_Op &o : ops) {
            Log("op %d", o.kind);
            C_Console *const port = static_cast<C_Console *>(console);
            if (o.kind < 7) {
                ConsoleChar(console, o.ch);
            } else if (o.kind == 7) {
                ConsolePop(console);
            } else if (o.kind == 8) {
                g_side ? port->AddLine(o.text.c_str()) : This<void, const char *>(0x00744cd0, console, o.text.c_str());
            } else if (o.kind == 9) {
                const HDC dc = reinterpret_cast<HDC>(0x55);
                g_side ? port->Paint(dc, o.rect) : This<void, HDC, const RECT *>(0x00744fe0, console, dc, &o.rect);
            } else if (o.kind == 10) {
                g_side ? port->MoveInputLineToHistory() : This<void>(0x00744da0, console);
            } else if (o.kind == 11) {
                g_side ? port->SetScrollPosition(o.value % 900) : Put(console, 0x28, o.value % 900);
            } else if (o.value % 4 == 0) {
                g_side ? port->Create() : This<void>(0x007450c0, console);
            }
        }
        LogConsole(console);
        if (g_side)
            delete static_cast<C_Console *>(console);
        else
            This<void>(0x007448f0, console);
    });

    // The window's messages.
    struct S_Message {
        UINT message;
        uint32_t wParam, lParam;
        bool pop;
    };
    std::vector<S_Message> messages;
    for (int n = I(2, 12); n > 0; --n) {
        const UINT m = P(0.1) ? UINT(I(0, 0x400)) : Pick({1u, 5u, 0xFu, 0x10u, 0x102u, 0x102u, 0x102u, 0x115u, 0x115u});
        uint32_t w = U32();
        if (m == 0x102)
            w = uint32_t(P(0.3) ? 13 : P(0.2) ? 8 : I(32, 255));
        if (m == 0x115)
            w = (w & 0xFFFF0000u) | uint32_t(I(0, 8));
        messages.push_back({m, w, U32(), P(0.3)});
    }
    RunSides("Window", [] { g_answer = 0x100; }, [&] {
        Put(g_app[g_side], g_side ? OFS(C_GameApp, m_state) : 0x14u, static_cast<void *>(g_state[g_side]));
        void *const console = g_side ? static_cast<void *>(GetConsole()) : OriginalAt<void *(__cdecl *)()>(0x0069f4b0)();
        if (!g_side && g_round == 0)
            Put(console, 0xC, RECT{0, 0, 0, 0});   // (the original leaves it unset until it paints)
        for (const S_Message &m : messages) {
            if (m.message == 0x102 && uint8_t(m.wParam) == 8 && ConsoleInput(console).empty())
                continue;
            Log("message %x", m.message);
            const HWND window = reinterpret_cast<HWND>(0x77);
            Log("-> %ld", g_side ? ConsoleWindowProc(window, m.message, m.wParam, LPARAM(m.lParam))
                                 : OriginalAt<LRESULT(__stdcall *)(HWND, UINT, WPARAM, LPARAM)>(0x00744aa0)(window, m.message, m.wParam, LPARAM(m.lParam)));
            if (m.pop)
                ConsolePop(console);
        }
        LogConsole(console);
    });
}
}  // namespace H

C_GameApp *GetGameApp() { return reinterpret_cast<C_GameApp *>(H::AppNow()); }
void WINAPI X_InitializeCriticalSection(CRITICAL_SECTION *) { H::Log("InitializeCriticalSection"); }
void WINAPI X_DeleteCriticalSection(CRITICAL_SECTION *) { H::Log("DeleteCriticalSection"); }
void WINAPI X_EnterCriticalSection(CRITICAL_SECTION *) { H::Log("EnterCriticalSection"); }
void WINAPI X_LeaveCriticalSection(CRITICAL_SECTION *) { H::Log("LeaveCriticalSection"); }
HDC WINAPI X_GetDC(HWND w) { H::Log("GetDC %p", static_cast<void *>(w)); return H::Answer<HDC>("dc"); }
int WINAPI X_ReleaseDC(HWND w, HDC dc) { H::Log("ReleaseDC %p %p", static_cast<void *>(w), static_cast<void *>(dc)); return 1; }
HGDIOBJ WINAPI X_SelectObject(HDC dc, HGDIOBJ o) { H::Log("SelectObject %p %p", static_cast<void *>(dc), o); return nullptr; }
COLORREF WINAPI X_SetBkColor(HDC dc, COLORREF c) { H::Log("SetBkColor %p %lx", static_cast<void *>(dc), c); return 0; }
int WINAPI X_SetBkMode(HDC dc, int mode) { H::Log("SetBkMode %p %d", static_cast<void *>(dc), mode); return 0; }
int WINAPI X_DrawTextA(HDC dc, const char *text, int count, RECT *rect, UINT format)
{
    std::string t = text;
    while (!t.empty() && t.back() == ' ')
        t.pop_back();
    H::Log("DrawText %p '%s' (%u) %d %s %x", static_cast<void *>(dc), t.c_str(), unsigned(std::strlen(text)), count, H::RectText(*rect).c_str(), format);
    return 0;
}
BOOL WINAPI X_InvalidateRect(HWND w, const RECT *rect, BOOL erase)
{
    H::Log("InvalidateRect %p %d %d", static_cast<void *>(w), rect != nullptr, erase);
    return TRUE;
}
HDC WINAPI X_BeginPaint(HWND w, PAINTSTRUCT *) { H::Log("BeginPaint %p", static_cast<void *>(w)); return H::Answer<HDC>("dc"); }
BOOL WINAPI X_GetClientRect(HWND w, RECT *rect)
{
    H::Log("GetClientRect %p", static_cast<void *>(w));
    *rect = {1, 2, 470, 340 + H::g_answer % 7};
    return TRUE;
}
BOOL WINAPI X_EndPaint(HWND w, const PAINTSTRUCT *p) { H::Log("EndPaint %p %s", static_cast<void *>(w), H::RectText(p->rcPaint).c_str()); return TRUE; }
BOOL WINAPI X_SetScrollRange(HWND w, int bar, int from, int to, BOOL redraw)
{
    H::Log("SetScrollRange %p %d %d %d %d", static_cast<void *>(w), bar, from, to, redraw);
    return TRUE;
}
int WINAPI X_SetScrollPos(HWND w, int bar, int pos, BOOL redraw) { H::Log("SetScrollPos %p %d %d %d", static_cast<void *>(w), bar, pos, redraw); return 0; }
LRESULT WINAPI X_DefWindowProcA(HWND w, UINT m, WPARAM wParam, LPARAM lParam)
{
    H::Log("DefWindowProc %p %x %x %lx", static_cast<void *>(w), m, wParam, lParam);
    return LRESULT(m * 3 + 1);
}
HICON WINAPI X_LoadIconA(HINSTANCE i, const char *name) { H::Log("LoadIcon %p %p", static_cast<void *>(i), static_cast<const void *>(name)); return H::Answer<HICON>("icon"); }
HCURSOR WINAPI X_LoadCursorA(HINSTANCE i, const char *name) { H::Log("LoadCursor %p %p", static_cast<void *>(i), static_cast<const void *>(name)); return H::Answer<HCURSOR>("cursor"); }
HGDIOBJ WINAPI X_GetStockObject(int o) { H::Log("GetStockObject %d", o); return H::Answer<HGDIOBJ>("brush"); }
ATOM WINAPI X_RegisterClassExA(const WNDCLASSEXA *c)
{
    const uint32_t proc = uint32_t(reinterpret_cast<uintptr_t>(c->lpfnWndProc));
    const bool own = reinterpret_cast<const void *>(uintptr_t(H::g_side ? proc : OriginalFunction(proc))) == (H::g_side ? reinterpret_cast<const void *>(ConsoleWindowProc) : OriginalAt<const void *>(0x00744aa0));
    H::Log("RegisterClassEx %u %x own proc %d %d %d %p icon %p cursor %p brush %p menu %p '%s' small icon %p", c->cbSize, c->style, own, c->cbClsExtra,
           c->cbWndExtra, static_cast<void *>(c->hInstance), static_cast<void *>(c->hIcon), static_cast<void *>(c->hCursor), static_cast<void *>(c->hbrBackground),
           static_cast<const void *>(c->lpszMenuName), c->lpszClassName, static_cast<void *>(c->hIconSm));
    return 1;
}
HWND WINAPI X_CreateWindowExA(DWORD ex, const char *cls, const char *title, DWORD style, int x, int y, int w, int h, HWND parent, HMENU menu, HINSTANCE i, void *param)
{
    H::Log("CreateWindowEx %lx '%s' '%s' %lx %d %d %d %d %p %p %p %p", ex, cls, title, style, x, y, w, h, static_cast<void *>(parent), static_cast<void *>(menu),
           static_cast<void *>(i), param);
    return H::Answer<HWND>("window");
}
BOOL WINAPI X_ShowWindow(HWND w, int show) { H::Log("ShowWindow %p %d", static_cast<void *>(w), show); return TRUE; }
int WINAPI X_GetDeviceCaps(HDC dc, int index) { H::Log("GetDeviceCaps %p %d", static_cast<void *>(dc), index); return 96 + H::g_answer % 5 * 24; }
int WINAPI X_MulDiv(int a, int b, int c) { H::Log("MulDiv %d %d %d", a, b, c); return c ? a * b / c : -1; }
HFONT WINAPI X_CreateFontA(int h, int w, int e, int o, int weight, DWORD i, DWORD u, DWORD s, DWORD cs, DWORD op, DWORD cp, DWORD q, DWORD pf, const char *face)
{
    H::Log("CreateFont %d %d %d %d %d %lu %lu %lu %lu %lu %lu %lu %lu '%s'", h, w, e, o, weight, i, u, s, cs, op, cp, q, pf, face);
    return H::Answer<HFONT>("font");
}
