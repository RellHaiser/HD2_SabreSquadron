// The menus' XML reader (game/xml_node.cpp) and the text styles (game/text_style.cpp) against the original executable's
// (0x006e5df0 .. 0x006e6fe0; 0x00641fe0 .. 0x00643c20). Both sources are compiled into this file; the files are in memory.
//
// Each round, one of:
// - a file of elements, attributes, texts and comments, well formed or damaged (characters changed, pieces cut out or
//   doubled, cut off): Load's answer, the whole tree read, the walks over it (Next from any node), the names and
//   attributes looked for;
// - the styles: created and released in any order, the whole list compared after each.
//
// Not given: an element's text of 4 KB or more (the original's buffer overruns), a byte over 0x7F in a tag.
// build_xml_diff.bat; HD2_PROFILE_ROUNDS (1,500; HD2_PROFILE_QUICK: 300), HD2_PROFILE_SEED.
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
#include "game/text_style.cpp"
#include "game/xml_node.cpp"
#include "ls3d/i3d.h"
#include "ls3d/igraph.h"
#undef private
#undef protected

#include "original_exe.h"

#include "../interface/interface_kit.inc"
#include "../profile/profile_kit.inc"

namespace H {

// ---- the files ----
std::string Word()
{
    static const char *const words[] = {"font", "menu", "item", "a", "name", "xx-1", "Size"};
    return Pick(words);
}
std::string Space() { return P(0.7) ? "" : P(0.5) ? " " : "\r\n\t"; }
// (A byte over 0x7F in a tag: the original looks before its table of blanks.)
void Ascii(std::string &s)
{
    for (char &c : s)
        if (uint8_t(c) > 0x7F)
            c = 'h';
}
std::string Text()
{
    std::string s;
    for (int n = I(0, 12); n > 0; --n)
        s += char(P(0.9) ? I(32, 126) : I(1, 255));
    for (char &c : s)
        if (c == '<' && P(0.9))
            c = ' ';
    if (s.find_first_of("<\"") != std::string::npos)
        Ascii(s);
    return P(0.02) ? std::string(size_t(I(500, 3000)), 'x') : s;
}
std::string Comment() { return P(0.9) ? "<!--" + (P(0.7) ? Text() : "") + "-->" : "<!-->"; }
std::string Element(int depth)
{
    const std::string name = P(0.03) ? std::string(size_t(I(90, 110)), 'n') : Word();
    std::string s = "<" + name;
    for (int n = P(0.5) ? 0 : I(1, 4); n > 0; --n)
        s += " " + Space() + Word() + Space() + "=" + Space() + "\"" + (P(0.03) ? std::string(size_t(I(100, 260)), 'v') : P(0.8) ? Word() : Text()) + "\"" +
             Space();
    if (P(0.15))
        return s + (P(0.5) ? " " : "") + "/>";
    s += ">" + Space();
    if (depth < 4 && P(0.6)) {
        for (int n = I(1, 4); n > 0; --n)
            s += (P(0.15) ? Comment() : P(0.1) ? Text() : "") + Element(depth + 1) + Space();
    } else {
        s += (P(0.1) ? Comment() : "") + Text();
    }
    return s + "</" + (P(0.97) ? name : Word()) + ">";
}
std::string File()
{
    std::string s;
    for (int n = P(0.7) ? 0 : I(1, 3); n > 0; --n)
        s += Comment() + Space();
    s += Space() + Element(0) + Space();
    if (P(0.4))
        return s;
    static const char marks[] = {'<', '>', '/', '"', '=', ' ', '!', '-', 'x', '\0'};
    for (int n = I(1, 4); n > 0 && !s.empty(); --n) {
        const size_t at = size_t(I(0, int(s.size()) - 1)), length = size_t(I(1, 20));
        switch (I(0, 4)) {
        case 0: s[at] = Pick(marks); break;
        case 1: s.insert(at, 1, Pick(marks)); break;
        case 2: s.erase(at, P(0.5) ? 1 : length); break;
        case 3: s.insert(at, s.substr(size_t(I(0, int(s.size()) - 1)), length)); break;
        default: s.resize(at);
        }
    }
    Ascii(s);
    return s;
}

// ---- the trees ----
struct S_ONode {                                        // C_XmlNode
    C_str name, text;
    int walk, unknown0C;
    S_OVec<std::pair<C_str, C_str>> attributes;
    S_OVec<S_ONode *> children;
};
static_assert(sizeof(S_ONode) == 0x30, "the original's node");
template <class T> size_t Size(const std::vector<T> &v) { return v.size(); }
template <class T> size_t Size(const S_OVec<T> &v) { return v.Size(); }
template <class T> const T *Data(const std::vector<T> &v) { return v.data(); }
template <class T> const T *Data(const S_OVec<T> &v) { return v.first; }
std::vector<void *> g_nodes;
void Dump(const S_ONode *n, int depth)
{
    g_nodes.push_back(const_cast<S_ONode *>(n));
    g_log.push_back("node " + std::to_string(depth) + " " + Quote(n->name) + " " + Quote(n->text));
    for (size_t k = 0; k < Size(n->attributes); ++k)
        g_log.push_back(" " + Quote(Data(n->attributes)[k].first) + " = " + Quote(Data(n->attributes)[k].second));
    for (size_t k = 0; k < Size(n->children); ++k)
        Dump(Data(n->children)[k], depth + 1);
}
void Dump(const C_XmlNode *n, int depth)
{
    g_nodes.push_back(const_cast<C_XmlNode *>(n));
    g_log.push_back("node " + std::to_string(depth) + " " + Quote(n->m_name) + " " + Quote(n->m_text));
    for (size_t k = 0; k < Size(n->m_attributes); ++k)
        g_log.push_back(" " + Quote(Data(n->m_attributes)[k].first) + " = " + Quote(Data(n->m_attributes)[k].second));
    for (size_t k = 0; k < Size(n->m_children); ++k)
        Dump(Data(n->m_children)[k], depth + 1);
}
int NodeIndex(const void *n)
{
    for (size_t k = 0; k < g_nodes.size(); ++k)
        if (g_nodes[k] == n)
            return int(k);
    return -1;
}
struct S_Look {
    int from, what;
    std::string name;
};
int g_parsed;
void TestXml(std::vector<std::string> (&logs)[2])
{
    const std::string file = P(0.003) ? std::string(size_t(I(0x100000, 0x100001)), ' ').replace(5, 7, "<a>b</a") + ">" : File();
    const char *const name = P(0.97) ? "a.hxml" : P(0.5) ? "none.hxml" : nullptr;
    std::vector<S_Look> looks;
    for (int n = I(1, 60); n > 0; --n)
        looks.push_back(S_Look{P(0.8) ? 0 : I(0, 1000), P(0.8) ? 0 : I(1, 2), P(0.9) ? Word() : "other"});
    for (int side = 0; side < 2; ++side) {
        StartSide(side, {{"a.hxml", file}});
        g_nodes.clear();
        C_XmlNode *p = nullptr;
        S_ONode *o = nullptr;
        bool loaded;
        if (side) {
            p = new C_XmlNode();
            loaded = p->Load(name);
            g_parsed += loaded;
            Dump(p, 0);
        } else {
            o = static_cast<S_ONode *>(std::calloc(1, sizeof *o));
            o->walk = o->unknown0C = -1;
            loaded = OThis<bool>(0x006e68c0, o, name);
            Dump(o, 0);
        }
        Log("Load -> %d", loaded);
        void *last = nullptr;
        for (const S_Look &l : looks) {
            void *n = g_nodes[size_t(l.from) % g_nodes.size()];
            auto *pn = static_cast<C_XmlNode *>(n);
            if (l.what == 0) {
                // (From the node itself or the one given last: the original leaves a child's place unset until then.)
                n = l.from && last ? last : g_nodes[0];
                void *next = side ? static_cast<C_XmlNode *>(n)->Next() : OFast<void *>(0x006e6800, n);
                last = next ? next : last;
                Log("Next from %d -> %d", NodeIndex(n), NodeIndex(next));
            } else if (l.what == 1) {
                Log("IsNamed %s -> %d", l.name.c_str(), side ? pn->IsNamed(l.name.c_str()) : OThis<bool>(0x006e6740, n, l.name.c_str()));
            } else {
                const char *value = side ? pn->GetAttribute(l.name.c_str()) : OThis<const char *>(0x006e67a0, n, l.name.c_str());
                Log("GetAttribute %s -> %s", l.name.c_str(), value ? value : "(null)");
            }
        }
        if (side)
            delete p;
        else
            OFast<void>(0x006e5e50, o);
        logs[side].swap(g_log);
    }
}

// ---- the styles ----
struct S_OStyles {                                      // 0x008ae3f8
    bool loaded;
    S_OVec<S_TextStyleDesc *> styles;
};
void SnapStyles()
{
    const S_OStyles &o = *OriginalAt<S_OStyles *>(0x008ae3f8);
    const size_t n = g_side ? size_t(NumTextStyles()) : o.styles.Size();
    Log("loaded %d size %u", g_side ? g_textStyles.loaded : o.loaded, unsigned(n));
    for (size_t k = 0; k < n; ++k) {
        const S_TextStyleDesc *d = g_side ? GetTextStyle(int(k)) : o.styles.first[k];
        g_log.push_back(d ? Hex(Raw(d, 0x2E)) + " " + std::to_string(d->flags30) : "free");
    }
}
void TestStyles(std::vector<std::string> (&logs)[2])
{
    struct S_Step {
        int release;                                    // -1000: a style created
        S_TextStyleDesc desc;
    };
    std::vector<S_Step> steps;
    const double creates = P(0.5) ? 0.5 : 0.1;
    for (int n = P(0.2) ? I(100, 300) : I(1, 30); n > 0; --n) {
        S_Step s{P(creates) ? -1000 : P(0.95) ? I(0, 95) : I(-3, 200), {}};
        for (uint32_t k = 0; k < sizeof s.desc; ++k)
            Ref<uint8_t>(&s.desc, k) = uint8_t(I(0, 255));
        steps.push_back(s);
    }
    for (int side = 0; side < 2; ++side) {
        StartSide(side, {});
        for (const S_Step &s : steps) {
            if (s.release != -1000)
                side ? ReleaseTextStyle(s.release) : OFast<void>(0x00643bf0, s.release);
            else
                Log("created %d", side ? CreateTextStyle(s.desc) : OFast<int>(0x00643c00, &s.desc));
            SnapStyles();
        }
        logs[side].swap(g_log);
    }
}

}  // namespace H

int main()
{
    using namespace H;
    int exitCode = 0;
    if (!StartKit("xml_diff", exitCode))
        return exitCode;
    SetUpProfileKit();
    const int rounds = Rounds();
    for (g_round = 0; g_round < rounds; ++g_round) {
        std::vector<std::string> logs[2];
        const bool styles = g_round == 0 || P(0.05);
        g_case = styles ? "Styles" : "Xml";
        styles ? TestStyles(logs) : TestXml(logs);
        CompareLogs(logs[0], logs[1]);
        ShowLogs(logs[0], logs[1]);
        if (styles && P(0.5)) {                         // (made again from nothing: the defaults added on the next use)
            *OriginalAt<S_OStyles *>(0x008ae3f8) = S_OStyles();
            g_textStyles.~S_TextStyles();
            new (&g_textStyles) S_TextStyles();
            if (P(0.5)) {
                LoadTextStyles();
                LoadTextStyles();
                OThis<void>(0x00642150, OriginalAt<void *>(0x008ae3f8));
                CHECK(size_t(NumTextStyles()) == OriginalAt<S_OStyles *>(0x008ae3f8)->styles.Size(), "the defaults");
            }
        }
    }
    std::printf("xml_diff: %d of the files well formed\nxml_diff: %d checks, %d failures\n", g_parsed, checks, failures);
    return failures != 0;
}
