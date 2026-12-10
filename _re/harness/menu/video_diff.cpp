// The video player (game/video_state.cpp) and the game's texts (game/game_texts.cpp) against the original executable's
// (0x00688330 .. 0x0068a320, 0x0066ede0 .. 0x0066f0a0; 0x006e4f80 .. 0x006e57d0). Both are compiled into this file; the text
// boxes (text_box_fake.inc), the streams, the sound driver, the sound module and the graph are loggers, the files in memory.
//
// Video rounds: a movie (its name's kind, a briefing or not), its script (subtitles, voices, credits' lines, broken ones),
// the stream's answers; a C_VideoState started or a C_MovieState played, then updates, keys and drawings, stopped, its fields
// logged after every step. Text rounds: files loaded, texts added, found, read.
//
// Not given: a '%' in a movie's name or a credits' line (the original's format; a "Fix:"), a driver without sounds (it goes on
// with null), a state started twice (its subtitle's index stays), numbers over 32 bits, files of one or two bytes (it reads
// past them), a movie without a size, a credits' intro below 0 (it reads before its list). The files' closing is not compared (it closes handle 0 only; a "Fix:"), nor the release
// of a broken voice line's sound (it leaks it).
// build_video_diff.bat; HD2_PROFILE_ROUNDS (1,500; HD2_PROFILE_QUICK: 300), HD2_PROFILE_SEED.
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

#define g_texts g_testTexts
#define protected public
#define private public
#include "game/game_texts.cpp"
#include "game/video_state.cpp"
#undef private
#undef protected
#undef g_texts

#include "original_exe.h"

#include "../interface/interface_kit.inc"
#include "../profile/profile_kit.inc"
#include "text_box_fake.inc"

namespace H {

#define TC __attribute__((thiscall))
template <class T> const void *Fn(T f) { return reinterpret_cast<const void *>(f); }
void *Slot(const void *f) { return const_cast<void *>(f); }

// ---- a round's world ----
int g_screenX, g_screenY, g_renderState, g_key, g_music, g_musicPosition, g_underType, g_streamState, g_streamTime, g_videoX, g_videoY;
bool g_streamPlays, g_boxFinished;
std::vector<bool> g_soundOpens;                         // (each Open's answer, in turn)
size_t g_nextOpen;
int g_nextStyle;
std::string g_language, g_directory;

// ---- the graph ----
int __stdcall G_ScrnX(void *)
{
    Log("ScrnX");
    return g_screenX;
}
int __stdcall G_ScrnY(void *)
{
    Log("ScrnY");
    return g_screenY;
}
int __stdcall G_Key(void *)
{
    Log("GetAsciiKey");
    return g_key;
}
int __stdcall G_GetRenderState(void *, int state)
{
    Log("GetRenderState %d", state);
    return g_renderState;
}
void __stdcall G_SetRenderState(void *, int state, int value) { Log("SetRenderState %d %d", state, value); }
bool __stdcall G_BeginScene(void *)
{
    Log("BeginScene");
    return true;
}
void __stdcall G_EndScene(void *) { Log("EndScene"); }
bool __stdcall G_Flip(void *)
{
    Log("Flip");
    return true;
}
void __stdcall G_Clear(void *, uint32_t color, float z, uint32_t flags) { Log("Clear %x %s %x", color, FloatText(z).c_str(), flags); }

// ---- the stream, the voices ----
void *g_streamVt[32], *g_sndVt[32], *g_sourceVt[32], *g_bufferVt[4];
S_Fake g_stream{g_streamVt}, g_snd{g_sndVt}, g_source{g_sourceVt};
struct S_Sound {
    void **vt;
    bool opened;
};
std::vector<S_Sound *> g_sounds;
int SoundIndex(const void *s) { return int(std::find(g_sounds.begin(), g_sounds.end(), s) - g_sounds.begin()); }
void *__stdcall G_CreateStream(void *)
{
    Log("CreateStream");
    return &g_stream;
}
uint32_t __stdcall ST_Release(void *)
{
    Log("stream Release");
    return 0;
}
bool __stdcall ST_IsPlaying(void *)
{
    Log("stream IsPlaying");
    return g_streamPlays;
}
HRESULT __stdcall ST_Open(void *, const char *file, uint32_t flags)
{
    Log("stream Open %s %x", file, flags);
    return S_OK;
}
void __stdcall ST_Close(void *) { Log("stream Close"); }
void __stdcall ST_Play(void *) { Log("stream Play"); }
void __stdcall ST_Stop(void *) { Log("stream Stop"); }
HRESULT __stdcall ST_SetRect(void *, const S_showRect *r)
{
    Log("stream SetRect %d %d %d %d", r->x, r->y, r->width, r->height);
    return S_OK;
}
HRESULT __stdcall ST_Size(void *, S_showRect *r)
{
    *r = S_showRect{0, 0, g_videoX, g_videoY};
    return S_OK;
}
int __stdcall ST_State(void *)
{
    Log("stream GetState");
    return g_streamState;
}
void __stdcall ST_Position(void *, int *position)
{
    Log("stream GetPosition");
    *position = g_streamTime;
}
void __stdcall ST_Volume(void *, float v) { Log("stream SetVolume %s", FloatText(v).c_str()); }
HRESULT __stdcall ST_Draw(void *, bool keep)
{
    Log("stream Draw %d", keep);
    return S_OK;
}
void __stdcall SD_Volume(void *, float v) { Log("driver SetVolume %s", FloatText(v).c_str()); }
void *__stdcall SD_CreateSound(void *)
{
    g_sounds.push_back(new S_Sound{g_bufferVt, false});
    Log("CreateSound");
    return g_sounds.back();
}
void *__stdcall SD_CreateSource(void *)
{
    Log("CreateSource");
    return &g_source;
}
uint32_t __stdcall SB_Release(void *s)
{
    if (static_cast<S_Sound *>(s)->opened)
        Log("sound %d Release", SoundIndex(s));
    return 0;
}
HRESULT __stdcall SB_Open(void *s, const char *file, uint32_t flags)
{
    static_cast<S_Sound *>(s)->opened = true;
    const bool opens = g_soundOpens[g_nextOpen++ % g_soundOpens.size()];
    Log("sound %d Open %s %x -> %d", SoundIndex(s), file, flags, opens);
    return opens ? S_OK : E_FAIL;
}
uint32_t __stdcall SO_Release(void *)
{
    Log("source Release");
    return 0;
}
HRESULT __stdcall SO_SetSound(void *, void *sound, uint32_t flags)
{
    Log("source SetSound %d %x", SoundIndex(sound), flags);
    return S_OK;
}
void __stdcall SO_Stop(void *) { Log("source Stop"); }
void __stdcall SO_Play(void *, int a, int b) { Log("source Play %d %d", a, b); }
void __stdcall SO_Volume(void *, float v) { Log("source SetVolume %s", FloatText(v).c_str()); }
void __stdcall X_Other(void *) { Log("another slot"); }
void *O_Snd() { return &g_snd; }

// ---- the sound module ----
void TC SM_Update(void *, int time) { Log("sound Update %d", time); }
void TC SM_Fade(void *, float volume, int time) { Log("sound Fade %s %d", FloatText(volume).c_str(), time); }
void TC SM_Crossfade(void *, int track, int time, int position) { Log("sound Crossfade %d %d %d", track, time, position); }
int TC SM_Music(void *) { return g_music; }
int TC SM_Position(void *) { return g_musicPosition; }
void TC SM_Other(void *) { Log("sound module's other slot"); }
void *g_moduleVt[48], *g_portModuleVt[48];
S_Fake g_module{g_moduleVt};
alignas(16) uint8_t g_portModule[sizeof(C_SoundModule)];
void *O_Module() { return &g_module; }

// ---- the game around it ----
alignas(16) uint8_t g_player[0x4000];                   // (both sides': the options are at the same places)
C_PlayerOptions *Options() { return reinterpret_cast<C_PlayerOptions *>(g_player + 0x38); }
void TC O_Seen(void *player, const char *file, bool seen) { Log("SetMovieSeen %d %s %d", player == g_player, file, seen); }
void *TC O_Detail(void *) { return Options(); }
C_str *TC O_Language(void *, C_str *out) { return new (out) C_str(g_language.c_str()); }
const char *O_Directory() { return g_directory.c_str(); }
bool __fastcall O_Exists(const char *path)
{
    Log("FileExists %s", path);
    return g_files.count(path) != 0;
}
int __fastcall O_Message(const char *text, const char *title, unsigned flags)
{
    Log("ShowMessage %s | %s | %x", text, title, flags);
    return 0;
}
int __fastcall O_NewStyle(const void *desc)
{
    g_log.push_back("CreateTextStyle " + Hex(Raw(desc, 0x34)));
    return g_nextStyle++;
}
void __fastcall O_FreeStyle(int style) { Log("ReleaseTextStyle %d", style); }
bool __fastcall O_Finished(const void *box)
{
    BoxLog(box, "Finished");
    return g_boxFinished;
}
int __cdecl O_Scan(const char *text, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    const int n = std::vsscanf(text, format, args);
    va_end(args);
    return n;
}
BOOL __stdcall O_Frequency(LARGE_INTEGER *f)
{
    f->QuadPart = 1000;
    return TRUE;
}
BOOL __stdcall O_Counter(LARGE_INTEGER *t)
{
    t->QuadPart = 5;
    return TRUE;
}
// The copy protection's call: where its last argument was pushed as a number, it pops one.
extern "C" void VideoProtection();
asm(".text\n"
    ".globl _VideoProtection\n"
    "_VideoProtection:\n"
    "    movl (%esp), %eax\n"
    "    cmpb $0x68, -11(%eax)\n"
    "    movl $0, %eax\n"
    "    jne 1f\n"
    "    ret $4\n"
    "1:  ret\n");

// ---- the state under the movie, the video's node ----
int TC U_Type(void *) { return g_underType; }
void *g_underVt[16];
S_Fake g_under{g_underVt};
class C_Under : public C_GameState {
public:
    int GetTypeId() const override { return g_underType; }
} g_portUnder;
struct S_ONode {
    uint32_t vtable;
    int type, id, text;
    C_str file, title;
    bool briefing;
};
static_assert(offsetof(S_ONode, file) == 0x10 && sizeof(S_ONode) == 0x1C, "the original's node");
void NodeDeleted(const C_str &file, const C_str &title, int type, bool briefing)
{
    g_log.push_back("node deleted " + Quote(file) + " " + Quote(title) + " " + std::to_string(type) + std::to_string(briefing));
}
void *TC O_NodeDelete(void *n, unsigned)
{
    auto *node = static_cast<S_ONode *>(n);
    NodeDeleted(node->file, node->title, node->type, node->briefing);
    std::free(n);
    return n;
}

// ---- the texts ----
struct S_OText {
    C_str text;
    int id;
    bool unknown8;
};
void SnapTexts(const void *t)
{
    const auto *o = static_cast<const S_OVec<S_OText> *>(t);
    const auto *p = static_cast<const C_GameTexts *>(t);
    const size_t n = g_side ? p->m_texts.size() : o->Size();
    g_log.push_back("texts " + std::to_string(n));
    for (size_t k = 0; k < n; ++k) {
        const C_str &text = g_side ? p->m_texts[k].text : o->first[k].text;
        g_log.push_back("text " + std::to_string(g_side ? p->m_texts[k].id : o->first[k].id) + Quote(text) +
                        std::to_string(g_side ? p->m_texts[k].unknown8 : o->first[k].unknown8));
    }
}

// ---- the state ----
alignas(16) uint8_t g_oState[0x84], g_pState[sizeof(C_MovieState)];
C_MovieState *PState() { return reinterpret_cast<C_MovieState *>(g_pState); }
struct S_OSubtitle {
    int start, end;
    C_str text;
};
struct S_OVoice {
    int time;
    void *sound;
};
#define FIELD(T, MEMBER, OFF) (g_side ? T(p->MEMBER) : Ref<T>(g_oState, OFF))
#define POINTER(MEMBER, OFF) (g_side ? static_cast<const void *>(p->MEMBER) : Ref<const void *>(g_oState, OFF))
void Snap(bool movie)
{
    const C_MovieState *p = PState();
    Log("state %d %d music %d %d scroll %s %s kind %d%d%d%d stream %d source %d box %d", FIELD(int, m_state, 4), FIELD(int, m_pendingState, 8),
        FIELD(int, m_musicTrack, 0xC), FIELD(int, m_musicPosition, 0x10), FloatText(FIELD(float, m_scroll, 0x14)).c_str(),
        FloatText(FIELD(float, m_scrollSpeed, 0x18)).c_str(), FIELD(bool, m_credits, 0x1C), FIELD(bool, m_outro2, 0x1D),
        FIELD(bool, m_dataDiskOutro, 0x1E), FIELD(bool, m_ending, 0x1F), POINTER(m_stream, 0x20) != nullptr,
        POINTER(m_voicePlayer, 0x24) != nullptr, BoxIndex(POINTER(m_box, 0x38)));
    Log("scrolling %d fade %u next %u shown %d time %d style %d", FIELD(bool, m_scrolling, 0x3C), FIELD(unsigned, m_fadeTime, 0x40),
        FIELD(unsigned, m_nextVoice, 0x64), FIELD(int, m_subtitle, 0x68), FIELD(int, m_time, 0x6C), FIELD(uint8_t, m_textStyle, 0x78));
    if (movie)
        Log("sequence %d node %d", FIELD(int, m_sequence, 0x7C), POINTER(m_video, 0x70) != nullptr);
    const auto &subtitles = Ref<S_OVec<S_OSubtitle *>>(g_oState, 0x44);
    const auto &voices = Ref<S_OVec<S_OVoice *>>(g_oState, 0x54);
    for (size_t k = 0; k < (g_side ? p->m_subtitles.size() : subtitles.Size()); ++k)
        g_log.push_back("subtitle " + std::to_string(g_side ? p->m_subtitles[k].start : subtitles.first[k]->start) + " " +
                        std::to_string(g_side ? p->m_subtitles[k].end : subtitles.first[k]->end) + " " +
                        Quote(g_side ? p->m_subtitles[k].text : subtitles.first[k]->text));
    for (size_t k = 0; k < (g_side ? p->m_voices.size() : voices.Size()); ++k)
        Log("voice %d %d", g_side ? p->m_voices[k].time : voices.first[k]->time,
            SoundIndex(g_side ? static_cast<const void *>(p->m_voices[k].sound) : voices.first[k]->sound));
    SnapTexts(g_side ? static_cast<const void *>(&p->m_script) : g_oState + 0x28);
}

// ---- what the files hold ----
std::string Number(int low, int high) { return (P(0.1) ? " " : "") + std::to_string(I(low, high)); }
std::string Words()
{
    static const char *const words[] = {"", "one", "two words", "<", ">", ",", "\\x", "\xC4\x8D\xC5\xA1", "S", "\"quoted\"", "12"};
    return Pick(words);
}
std::string SubtitleLine()
{
    static const char *const broken[] = {"", "S", "S<>", "S<5", "S>5<x.wav", "<1,2", "1,2>x", "<1 2>x", "<1>2,3", ",<1>x", ">1,2<x", "<,>", "<3,>y", "plain", "S<a>b", "<x,y>z"};
    static const char *const sounds[] = {"voice1.wav", "a\\b.wav", ""};
    if (P(0.12))
        return Pick(broken);
    if (P(0.35))
        return "S<" + Number(-3, 90) + ">" + Pick(sounds) + (P(0.1) ? Words() : "");
    const int start = I(0, 60), end = start + I(-2, 40);
    return "<" + Number(start, start) + "," + Number(end, end) + ">" + Words();
}
std::string CreditsLine()
{
    static const char *const tags[] = {"TI", "NA", "SM", "TICZ", "NACZ", "SMCZ", "EL", "ES", "SPEED", "SM", "SMCZ", "SPEED", "T", "TIX", "ti", "", " TI", "SPEE"};
    static const char *const columns[] = {"<C_1>a<C_2>b<C_3>c", "<C_1>a<C_2>b", "x<C_1><C_2> <C_3>", "<C_3>a<C_2>b<C_1>c", "<C_1>a<C_3>b", "<C_2>a<C_3>b", "<C_2>p<C_1>q<C_3>r", "whole"};
    static const char *const broken[] = {"", "<", "<>", "no tag", ">TI<", "<TI", "TI>x"};
    static const char *const speeds[] = {"100", "-20", "x", "", " 7 8", "0"};
    if (P(0.08))
        return Pick(broken);
    const std::string tag = Pick(tags);
    const std::string text = tag.compare(0, 2, "SM") == 0 ? Pick(columns) : tag == "SPEED" ? std::string(Pick(speeds)) : Words();
    return (P(0.1) ? "x<" : "<") + tag + ">" + text;
}
// A text file: `id "text"` lines, some broken.
std::string TextFile(int kind)
{
    static const char *const breaks[] = {"\r\n", "\n", "\r\n\r\n", "\r", "\n\n\n"};
    static const char *const broken[] = {"// a remark", "12", "12 \"open", "x \"text\"", "\"\"", " ", "7\"\"", "\"5\"", "-1 \"minus\""};
    static const char *const between[] = {" ", "\t", "", " , "};
    std::string out = P(0.2) ? "\xEF\xBB\xBF" : P(0.03) ? "\xFF\xFE" : P(0.03) ? "\xEF\xBB" : P(0.03) ? "\xEFxx" : P(0.03) ? "\xFFx" : "";
    if (P(0.2))
        out += Pick(breaks);
    int id = I(-3, 20);
    for (int n = P(0.05) ? 0 : I(1, 14); n > 0; --n) {
        const std::string text = kind == 0 ? Words() : kind == 1 ? SubtitleLine() : CreditsLine();
        if (P(0.05))
            out += Pick(broken);
        else
            out += (P(0.1) ? "  " : "") + std::to_string(id) + Pick(between) + "\"" + text + "\"" + (P(0.1) ? " tail" : "");
        if (P(0.02))
            out += '\0';
        out += Pick(breaks);
        id = P(0.7) ? id + I(1, 3) : I(-3, 30);
    }
    if (P(0.3))
        out += "40 \"last\"";
    return out.size() < 3 && !out.empty() ? out + "   " : out;
}
void DropCloses()
{
    g_log.erase(std::remove_if(g_log.begin(), g_log.end(), [](const std::string &l) { return l.compare(0, 9, "dta close") == 0; }), g_log.end());
}

struct S_Step {
    int kind, time, state, position, key;
    bool finished;
};
void TestVideo(std::vector<std::string> (&logs)[2])
{
    static const char *const names[] = {"credits.bik", "credits", "Outro2.bik", "D_Outro.bik", "BriefArctic1a.bik", "xcredits.bik", "Logo.bik", "a.b.bik", "", "D_Outro", "OUTRO2", "x\\D_Outro.bik", "xOutro2"};
    static const int screens[][2] = {{640, 480}, {800, 600}, {1024, 768}, {1280, 1024}, {1600, 1200}, {1920, 1080}, {321, 977}};
    static const char *const languages[] = {"English", "czech", ""};
    static const char *const directories[] = {"C:\\game", "."};
    const std::string name = Pick(names);
    const int screen = I(0, 6);
    g_screenX = screens[screen][0];
    g_screenY = screens[screen][1];
    const bool sameShape = P(0.1);
    g_videoX = sameShape ? g_screenX : I(1, 900);
    g_videoY = sameShape ? g_screenY : I(1, 700);
    g_renderState = I(0, 3);
    g_music = P(0.3) ? CREDITS_MUSIC : P(0.2) ? -1 : I(0, 40);
    g_musicPosition = P(0.2) ? -1 : I(0, 99999);
    g_underType = P(0.6) ? int(GAME_STATE_TYPE_MAIN_MENU) : I(0, 14);
    g_streamPlays = P(0.92);
    g_soundOpens.clear();
    for (int k = 0; k < 7; ++k)
        g_soundOpens.push_back(P(0.6));
    g_language = Pick(languages);
    g_directory = Pick(directories);
    const bool movie = P(0.6), under = P(0.8), briefing = P(0.4), unicode = P(0.5), subtitles = P(0.85), tellEnd = P(0.5);
    // Times that add up to the credits' ends exactly.
    const bool even = P(0.3);
    const bool credits = name.compare(0, 7, "credits") == 0 || name.compare(0, 7, "D_Outro") == 0;
    std::map<std::string, std::string> files;
    if (P(0.93))
        files[g_directory + "\\text\\" + g_language + "\\subtitles\\" + name.substr(0, name.rfind('.')) + ".txt"] = TextFile((P(0.95) ? credits : !credits) ? 2 : 1);
    Options()->soundVolume = P(0.4) ? float(I(0, 100)) : F(0, 100);
    Options()->subtitles = subtitles;
    int styles[CREDITS_STYLES];
    for (int &s : styles)
        s = P(0.9) ? -1 : I(0, 50);
    const int intro = I(0, 5), sequence = I(0, 6);
    std::vector<S_Step> steps;
    int position = 0;
    bool finished = false;
    for (int n = I(3, 40); n > 0; --n) {
        S_Step s = {};
        position = P(0.05) ? I(0, 9000) : position + (P(0.2) ? 100 * I(1, 20) - position % 100 : I(0, 900));
        finished = finished || P(0.05);
        s.kind = P(0.75) ? 0 : I(1, 3);
        s.time = even ? 200 * I(0, 3) : P(0.1) ? 100 * I(0, 20) : I(0, 400);
        s.state = P(0.05) ? -1 : P(0.06) ? 1 : Pick({0, 2, -2});
        s.position = position;
        s.key = Pick({0, 0, KEY_ESCAPE, KEY_SPACE, 2, 0x1C});
        s.finished = finished;
        steps.push_back(s);
    }
    for (int side = 0; side < 2; ++side) {
        StartSide(side, files);
        ResetBoxes();
        g_nextStyle = 30;
        g_nextOpen = 0;
        for (S_Sound *s : g_sounds)
            delete s;
        g_sounds.clear();
        int *const creditsStyles = side ? g_creditsStyles : OriginalAt<int *>(0x008ae644);
        int &nextIntro = side ? g_creditsIntro : *OriginalAt<int *>(0x008ae680);
        std::copy(styles, styles + CREDITS_STYLES, creditsStyles);
        nextIntro = intro;
        g_gameProfile.m_unicodeFont = *OriginalAt<bool *>(0x008aea3c) = unicode;
        void *const o = g_oState;
        C_MovieState *const p = PState();
        if (side && movie) {
            new (g_pState) C_MovieState();
            p->m_returnState = under ? &g_portUnder : nullptr;
        } else if (side) {
            new (g_pState) C_VideoState();
        } else {
            std::memset(g_oState, 0, sizeof g_oState);
            OThis<void *>(0x006c3330, o);
            if (movie) {
                Ref<uint32_t>(o, 0) = 0x00815bc8;
                Ref<void *>(o, 0x80) = under ? &g_under : nullptr;
            }
        }
        g_streamState = 0;
        C_CampaignVideo portNode;
        portNode.m_fileName = name.c_str();
        portNode.m_briefing = briefing;
        S_ONode node = {0x00815668, 5, 0, 0, C_str(name.c_str()), C_str(name.c_str()), briefing};
        bool result;
        if (movie) {
            result = side ? p->Play(name.c_str(), sequence) : OThis<bool>(0x0066ede0, o, name.c_str(), sequence);
            // (A briefing from here on.)
            (side ? p->m_video->m_briefing : Ref<S_ONode *>(o, 0x70)->briefing) = briefing;
        } else {
            result = side ? p->C_VideoState::Start(&portNode) : OThis<bool>(0x00688330, o, static_cast<void *>(&node));
        }
        Log("started %d", result);
        Snap(movie);
        // (Through a pointer the compiler does not see through: the state's own functions.)
        C_GameState *volatile hidden = p;
        C_GameState *const state = hidden;
        const uint32_t *const vt = Ref<const uint32_t *>(o, 0);
        for (const S_Step &s : steps) {
            Log("step %d", s.kind);
            g_streamState = s.state;
            g_streamTime = s.position;
            g_key = s.key;
            g_boxFinished = s.finished;
            switch (s.kind) {
            case 0: side ? state->Update(s.time) : OThis<void>(vt[5], o, s.time); break;
            case 1: Log("handled %d", side ? state->HandleInput(nullptr, nullptr) : OThis<bool>(vt[3], o, nullptr, nullptr)); break;
            case 2: side ? state->Render() : OThis<void>(vt[6], o); break;
            default: Log("type %d", side ? state->GetTypeId() : OThis<int>(vt[7], o));
            }
            Snap(movie);
            if (tellEnd && (side ? p->m_state : Ref<int>(o, 4)) != 1)
                break;
        }
        // The credits' intro movies (not reached from Start).
        if (side ? p->m_stream != nullptr : Ref<void *>(o, 0x20) != nullptr)
            for (int k = 0; k < 2; ++k) {
                (side ? p->m_credits : Ref<bool>(o, 0x1C)) = true;
                side ? p->OpenStream("x") : OThis<void>(0x006892e0, o, "x");
                Log("intro %d", nextIntro);
            }
        Log("stopped %d", side ? state->Stop() : OThis<bool>(vt[2], o));
        Snap(movie);
        std::string line = "styles";
        for (int k = 0; k < CREDITS_STYLES; ++k)
            line += " " + std::to_string(creditsStyles[k]);
        g_log.push_back(line);
        if (side)
            state->~C_GameState();
        else
            OFast<void>(0x006c11a0, o);
        DropCloses();
        logs[side].swap(g_log);
    }
}

struct S_TextStep {
    int kind, id;
    bool flag;
    std::string text;
};
void TestTexts(std::vector<std::string> (&logs)[2])
{
    std::map<std::string, std::string> files;
    for (int k = 0; k < 3; ++k)
        if (P(0.9))
            files["t" + std::to_string(k)] = TextFile(0);
    std::vector<S_TextStep> steps;
    for (int n = I(3, 20); n > 0; --n) {
        const int kind = P(0.1) ? 4 : I(0, 3);
        steps.push_back(S_TextStep{kind, P(0.1) ? -1 : I(-4, 25), P(0.5), kind == 0 ? "t" + std::to_string(I(0, 2)) : Words()});
    }
    for (int side = 0; side < 2; ++side) {
        StartSide(side, files);
        alignas(16) uint8_t block[0x10] = {};
        C_GameTexts port;
        if (!side)
            OFast<void *>(0x006e4f80, static_cast<void *>(block));
        for (const S_TextStep &s : steps) {
            Log("step %d %d", s.kind, s.id);
            const char *const text = s.text.c_str();
            switch (s.kind) {
            case 0: Log("loaded %d", side ? port.Load(text) : OThis<bool>(0x006e50c0, block, text)); break;
            case 1: Log("added %d", side ? port.Add(s.id, text, s.flag) : OThis<bool>(0x006e5430, block, s.id, text, int(s.flag))); break;
            case 2:
                Log("found %d %d", side ? port.Find(s.id) : OThis<int>(0x006e5330, block, s.id), side ? port.Has(s.id) : OThis<bool>(0x006e53e0, block, s.id));
                break;
            case 3: {
                C_str got;
                if (side)
                    got = port.Get(s.id);
                else
                    OThis<C_str *>(0x006e5380, block, &got, s.id);
                g_log.push_back("got " + Quote(got));
                break;
            }
            default: side ? port.Clear() : OFast<void>(0x006e5050, static_cast<void *>(block));
            }
            SnapTexts(side ? static_cast<const void *>(&port) : block);
        }
        if (!side)
            OFast<void>(0x006e4fc0, static_cast<void *>(block));
        DropCloses();
        logs[side].swap(g_log);
    }
}

void SetUp()
{
    static_assert(offsetof(C_PlayerOptions, soundVolume) == 8 && offsetof(C_PlayerOptions, subtitles) == 0x3A, "the original's options");
    SetUpProfileKit();
    SetUpBoxes();
    struct S_SlotOf {
        void **vt;
        int slot;
        const void *to;
    };
    for (auto *vt : {g_streamVt, g_sourceVt, g_sndVt})
        for (int k = 0; k < 32; ++k)
            vt[k] = Slot(Fn(X_Other));
    for (int k = 0; k < 48; ++k) {
        g_moduleVt[k] = Slot(Fn(SM_Other));
        g_portModuleVt[k] = Slot(Fn(SM_Update));
    }
    const S_SlotOf slots[] = {
        {g_graphVt, 0x18, Fn(G_ScrnX)},       {g_graphVt, 0x1C, Fn(G_ScrnY)},          {g_graphVt, 0x38, Fn(G_CreateStream)},
        {g_graphVt, 0x64, Fn(G_Clear)},       {g_graphVt, 0x68, Fn(G_BeginScene)},     {g_graphVt, 0x6C, Fn(G_EndScene)},
        {g_graphVt, 0x70, Fn(G_Flip)},        {g_graphVt, 0x74, Fn(G_SetRenderState)}, {g_graphVt, 0x78, Fn(G_GetRenderState)},
        {g_graphVt, 0xA0, Fn(G_Key)},         {g_streamVt, 0x04, Fn(ST_Release)},      {g_streamVt, 0x08, Fn(ST_IsPlaying)},
        {g_streamVt, 0x0C, Fn(ST_Open)},      {g_streamVt, 0x10, Fn(ST_Close)},        {g_streamVt, 0x14, Fn(ST_Play)},
        {g_streamVt, 0x18, Fn(ST_Stop)},      {g_streamVt, 0x20, Fn(ST_SetRect)},      {g_streamVt, 0x28, Fn(ST_Size)},
        {g_streamVt, 0x2C, Fn(ST_State)},     {g_streamVt, 0x38, Fn(ST_Position)},     {g_streamVt, 0x3C, Fn(ST_Volume)},
        {g_streamVt, 0x50, Fn(ST_Draw)},      {g_sndVt, 0x14, Fn(SD_Volume)},          {g_sndVt, 0x20, Fn(SD_CreateSound)},
        {g_sndVt, 0x28, Fn(SD_CreateSource)}, {g_bufferVt, 0x00, Fn(SB_Release)},      {g_bufferVt, 0x04, Fn(SB_Open)},
        {g_sourceVt, 0x00, Fn(SO_Release)},   {g_sourceVt, 0x04, Fn(SO_SetSound)},     {g_sourceVt, 0x08, Fn(SO_Stop)},
        {g_sourceVt, 0x0C, Fn(SO_Play)},      {g_sourceVt, 0x20, Fn(SO_Volume)},       {g_moduleVt, 0x10, Fn(SM_Update)},
        {g_moduleVt, 0x64, Fn(SM_Fade)},      {g_moduleVt, 0x6C, Fn(SM_Crossfade)},    {g_moduleVt, 0x70, Fn(SM_Music)},
        {g_moduleVt, 0x74, Fn(SM_Position)},  {g_underVt, 0x1C, Fn(U_Type)},
    };
    for (const S_SlotOf &s : slots)
        s.vt[s.slot / 4] = Slot(s.to);
    Ref<void *>(g_portModule, 0) = g_portModuleVt;
    *OriginalAt<void **>(0x008aea2c) = g_player;
    g_gameProfile.m_player = reinterpret_cast<C_PlayerProfile *>(g_player);
    *OriginalAt<const void **>(0x00815668) = Fn(O_NodeDelete);
#ifndef HD2_DEDICATED   // (the server has no copy protection: nothing calls the slot)
    *OriginalAt<const void **>(0x00a59000) = Fn(VideoProtection);
#endif
    DWORD protection;
    VirtualProtect(OriginalAt<void *>(0x0080f1c4), 8, PAGE_READWRITE, &protection);
    *OriginalAt<const void **>(0x0080f1c4) = Fn(O_Frequency);
    *OriginalAt<const void **>(0x0080f1c8) = Fn(O_Counter);
    const S_Redirect redirects[] = {
        {0x007e531a, Fn(O_Snd)},      {0x004336c0, Fn(O_Module)},    {0x006b15b0, Fn(O_Seen)},     {0x006b6a60, Fn(O_Detail)},
        {0x006b6ad0, Fn(O_Language)}, {0x006e92a0, Fn(O_Directory)}, {0x006edc30, Fn(O_Exists)},   {0x006ed2a0, Fn(O_Message)},
        {0x00643c00, Fn(O_NewStyle)}, {0x00643bf0, Fn(O_FreeStyle)}, {0x0064bfe0, Fn(O_Finished)}, {0x007e604c, Fn(O_Scan)},
    };
    for (const S_Redirect &r : redirects)
        RedirectOriginal(r.at, r.to);
}

}  // namespace H

extern "C" ISND_driver *ISndGetDriver() { return reinterpret_cast<ISND_driver *>(&H::g_snd); }
C_SoundModule *GetSoundModule()
{
    auto *module = reinterpret_cast<C_SoundModule *>(H::g_portModule);
    module->m_musicTrack = H::g_music;
    return module;
}
int C_SoundModule::GetBackgroundMusicPosition() const { return H::g_musicPosition; }
void C_SoundModule::FadeBackgroundMusic(float volume, int time) { H::SM_Fade(this, volume, time); }
void C_SoundModule::CrossfadeMusic(int track, int time, int position) { H::SM_Crossfade(this, track, time, position); }
void C_PlayerProfile::SetMovieSeen(const char *file, bool seen) { H::O_Seen(this, file, seen); }
C_PlayerOptions *C_GameProfile::GetDetailSettings() { return H::Options(); }
C_str C_GameProfile::GetLanguage() { return C_str(H::g_language.c_str()); }
const char *GetGameDirectory() { return H::O_Directory(); }
bool FileExists(const char *path) { return H::O_Exists(path); }
int ShowMessage(const char *text, const char *title, unsigned int flags) { return H::O_Message(text, title, flags); }
int CreateTextStyle(const S_TextStyleDesc &desc) { return H::O_NewStyle(&desc); }
void ReleaseTextStyle(int style) { H::O_FreeStyle(style); }
void C_VideoTextBox::Render() { H::BoxRender(this); }
bool C_VideoTextBox::ScrollTo(int pixels)
{
    H::BoxScroll(this, pixels);
    return true;
}
bool C_VideoTextBox::Finished() const { return H::O_Finished(this); }
C_CampaignNode::~C_CampaignNode() {}
C_CampaignVideo::~C_CampaignVideo()
{
    // (The movie's own; the test's nodes go without a word.)
    if (H::g_side && H::PState()->m_video == this && !H::g_log.empty())
        H::NodeDeleted(m_fileName, m_title, GetType(), m_briefing);
}
bool C_CampaignVideo::LoadDefinition(C_chunk &) { return false; }
bool C_CampaignVideo::Load(C_chunk &) { return false; }
bool C_CampaignVideo::Save(C_chunk &) { return false; }

int main()
{
    using namespace H;
    int exitCode = 0;
    if (!StartKit("video_diff", exitCode))
        return exitCode;
    SetUp();
    const int rounds = Rounds();
    for (g_round = 0; g_round < rounds * 2; ++g_round) {
        std::vector<std::string> logs[2];
        g_case = g_round & 1 ? "Texts" : "Video";
        g_round & 1 ? TestTexts(logs) : TestVideo(logs);
        CompareLogs(logs[0], logs[1]);
        ShowLogs(logs[0], logs[1]);
    }
    std::printf("video_diff: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
