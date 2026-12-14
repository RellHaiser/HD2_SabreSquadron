// game/globals.cpp's functions and mp_text_ids.cpp.
void *DebugFontForTest(uint32_t **matrix);   // (part_globals.cpp)
void MeleeTrackerBarkTurn(C_MeleeTracker *meleeTracker);

namespace H {
int g_messageAnswer;
std::string g_typed;
size_t g_typedAt;
void *g_font;   // what LoadTexture gives; a fake image of its own
void *g_fontVt[4];
HRESULT g_fontResult;
alignas(16) uint8_t g_tracker[2][sizeof(C_MeleeTracker) + 16], g_settings[0x300];

void *__stdcall G_GetHWND(void *) { Log("graph GetHWND"); return reinterpret_cast<void *>(0x66); }
uint32_t __stdcall G_ReadChar(void *) { return g_typedAt < g_typed.size() ? 0xABCD00u | uint8_t(g_typed[g_typedAt++]) : 0xABCD00u; }
HRESULT __stdcall G_LoadTexture(void *, const char *name, const char *alpha, uint32_t mode, void **out)
{
    Log("graph LoadTexture %s %s %x", name, alpha ? alpha : "null", mode);
    *out = g_fontResult >= 0 ? &g_font : reinterpret_cast<void *>(0x9999);
    return g_fontResult;
}
void __stdcall G_SetTexture(void *, void *texture, int stage) { Log("graph SetTexture %d %d", texture ? (texture == &g_font ? 1 : 2) : 0, stage); }
uint32_t __stdcall FontRelease(void *) { Log("font Release"); return 0; }
void RotateY(float *v, float angle)
{
    Log("RotateAboutY %s %s", VecText(*reinterpret_cast<S_vector *>(v)).c_str(), FloatText(angle).c_str());
    v[0] += 1;
    v[2] -= 2;
}
void FC RotateYOrig(float *v, int, float angle) { RotateY(v, angle); }
void Facing(const void *movement, const float *dir)
{
    const void *const want = g_tracker[g_side] + (g_side ? OFS(C_MeleeTracker, m_movement) : 0x90u);
    Log("SetFacing %d %s %s", movement == want, VecText(*reinterpret_cast<const S_vector *>(dir)).c_str(), FloatText(dir[3]).c_str());
}
void TC FacingOrig(void *movement, const float *dir) { Facing(movement, dir); }
void TC MenuMessage(void *menu, int text, int unused) { Log("menu %d ShowMessage %d %d", menu == g_state[g_side], text, unused); }
void FC SettingsClear(void *) { Log("settings Clear"); }

void MiscSetUp()
{
    g_graphVt[0x48 / 4] = reinterpret_cast<void *>(G_GetHWND);
    g_graphVt[0xA8 / 4] = reinterpret_cast<void *>(G_ReadChar);
    g_graphVt[0x3C / 4] = reinterpret_cast<void *>(G_LoadTexture);
    g_graphVt[0x44 / 4] = reinterpret_cast<void *>(G_SetTexture);
    g_fontVt[0] = reinterpret_cast<void *>(FontRelease);
    g_font = g_fontVt;
    RedirectOriginal(0x007888f0, Fn(RotateYOrig));
    RedirectOriginal(0x005c1e60, Fn(FacingOrig));
    RedirectOriginal(0x00682aa0, Fn(MenuMessage));
    RedirectOriginal(0x006ad560, Fn(SettingsClear));
}

void TextIds()
{
    g_case = "Text ids";
    for (int i = -20; i < 300; ++i) {
        const int game = OriginalAt<int(__stdcall *)(int)>(0x006acb80)(i), codec = OriginalAt<int(__stdcall *)(int)>(0x006acb60)(i);
        CHECK(GetGameTypeTextId(i) == game, "game type %d: %x / %x", i, game, GetGameTypeTextId(i));
        CHECK(GetVoiceCodecTextId(i) == codec, "codec %d: %x / %x", i, codec, GetVoiceCodecTextId(i));
    }
}

void Misc()
{
    const float max = P(0.2) ? Pick({0.0f, -0.0f, 1.0f, 1e30f}) : F(-100, 100);
    const char *const text = P(0.2) ? nullptr : "the text", *const title = P(0.2) ? nullptr : "the title";
    const unsigned flags = P(0.9) ? unsigned(I(0, 5)) : U32();
    g_messageAnswer = I(0, 9);
    IGraph *const graph = P(0.8) ? reinterpret_cast<IGraph *>(&g_graph) : nullptr;
    g_typed.clear();
    for (int n = P(0.3) ? 0 : P(0.03) ? I(900, 1020) : I(1, 40); n > 0; --n)
        g_typed += char(I(1, 255));
    const int length = P(0.1) ? I(1, 5) : 1100, textId = P(0.8) ? I(-1, 3000) : -I(0, 5);
    g_stateType = P(0.7) ? 0xB : I(0, 20);
    const bool state = P(0.8);
    float dir[4];
    for (float &d : dir)
        d = F(-2, 2);
    g_fontResult = P(0.7) ? Pick({HRESULT(0), HRESULT(1)}) : HRESULT(0x80000001);
    g_files.erase("tables\\fnt_matrix.bin");
    if (P(0.7))
        g_files["tables\\fnt_matrix.bin"] = RandomBytes(P(0.5) ? 0x1400 : I(0, 0x1500));
    int order[4];
    for (int &o : order)
        o = I(0, 2);

    RunSides("Misc", [] { ResetFiles(); }, [&] {
        for (int k = 0; k < 3; ++k) {
            const float r = g_side ? RandomFloat(max) : OriginalAt<float(__stdcall *)(float)>(0x00475190)(max);
            Log("random %s", FloatText(r).c_str());
        }
        g_graphNow = graph;
        Log("-> %d", g_side ? ShowMessage(text, title, flags) : OriginalAt<int(FC *)(const char *, const char *, unsigned)>(0x006ed2a0)(text, title, flags));
        g_graphNow = reinterpret_cast<IGraph *>(&g_graph);

        g_typedAt = 0;
        static wchar_t typed[1200];
        std::memset(typed, 0x55, sizeof typed);
        if (OriginalHas(0x0066b680))                        // (the server reads no keyboard)
            Log("-> %d", g_side ? ReadUnicodeInput(typed, length) : OriginalAt<bool(FC *)(wchar_t *, int)>(0x0066b680)(typed, length));
        uint32_t sum = 0;
        for (const wchar_t c : typed)
            sum = sum * 31 + c;
        Log("typed %x, %u read", sum, unsigned(g_typedAt));

        Put(g_app[g_side], g_side ? OFS(C_GameApp, m_state) : 0x14u, state ? static_cast<void *>(g_state[g_side]) : nullptr);
        g_side ? ShowGameMenuMessage(textId) : OriginalAt<void(__stdcall *)(int)>(0x0069e9b0)(textId);

        std::memcpy(g_tracker[g_side] + (g_side ? OFS(C_MeleeTracker, m_direction) : 0x40u), dir, sizeof dir);
        if (g_side)
            MeleeTrackerBarkTurn(reinterpret_cast<C_MeleeTracker *>(g_tracker[1]));
        else
            OriginalAt<void(FC *)(void *)>(0x005c6c70)(g_tracker[0]);

        if (g_side) {
            S_MultiplayerSettings *const s = new S_MultiplayerSettings;
            CHECK(!s->setup && g_log.back() == "settings Reset", "the settings' constructor");
            g_log.pop_back();
            delete s;
        } else {
            std::memset(g_settings, 0, sizeof g_settings);
            This<void>(0x006b50c0, g_settings);
        }

        for (const int o : order) {
            if (o < 2 && !OriginalHas(o == 0 ? 0x006e8960 : 0x006e8970))
                continue;                                   // (the server has neither)
            if (o == 0)
                g_side ? InitUnknown8CA4C8() : OriginalAt<void(__cdecl *)()>(0x006e8960)();
            else if (o == 1)
                g_side ? FreeUnknown8CA4C8() : OriginalAt<void(__cdecl *)()>(0x006e8970)();
            else if (OriginalHas(0x006e8860))               // (the server draws none)
                g_side ? RenderDebugStats() : OriginalAt<void(__cdecl *)()>(0x006e8860)();
            uint32_t *matrix = OriginalAt<uint32_t *>(0x008c90b8);
            const void *font = *OriginalAt<void **>(0x008ca4c8);
            if (g_side)
                font = DebugFontForTest(&matrix);
            uint32_t hash = 0;
            for (int k = 0; k < 0x500; ++k)
                hash = hash * 31 + matrix[k];
            Log("font %d, matrix %x", font == nullptr ? 0 : font == &g_font ? 1 : 2, hash);
        }
    });
}
}  // namespace H

int WINAPI X_MessageBoxA(HWND w, const char *text, const char *title, UINT type)
{
    H::Log("MessageBox %p '%s' '%s' %x", static_cast<void *>(w), text, title, type);
    return H::g_messageAnswer;
}
#undef MultiByteToWideChar
int WINAPI X_MultiByteToWideChar(UINT page, DWORD flags, const char *text, int size, wchar_t *out, int max)
{
    H::Log("MultiByteToWideChar %u %lx %d %d (%u)", page, flags, size, max, unsigned(std::strlen(text)));
    return MultiByteToWideChar(page, flags, text, size, out, max);
}
void RotateAboutY(S_vector &v, float angle) { H::RotateY(&v.x, angle); }
void C_MeleeTrackerMovement::SetFacing(const float *dir) { H::Facing(this, dir); }
void C_GameMenu::ShowMessage(int textId, int unused) { H::MenuMessage(this, textId, unused); }
void S_MultiplayerSettings::Reset() { H::Log("settings Reset"); }
void S_MultiplayerSettings::Clear() { H::Log("settings Clear"); }
