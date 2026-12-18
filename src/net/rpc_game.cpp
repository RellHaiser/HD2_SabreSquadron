// The dedicated server's management protocol on the game's side: see rpc_game.h.
#ifdef HD2_DEDICATED

#define _WINSOCK_DEPRECATED_NO_WARNINGS   // (inet_ntoa, as the game's other sockets)
#include "common/crt.h"
#include "common/win_shim.h"
#include "net/sockets.h"

#include "net/rpc_game.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

#include "game/console.h"
#include "game/game.h"
#include "game/game_app.h"
#include "game/game_state.h"
#include "game/mp_game_setup.h"
#include "game/pending.h"
#include "game/profile.h"
#include "net/gamespy.h"
#include "net/gamespy_internal.h"
#include "net/net_game.h"
#include "net/rpc_listener.h"
#include "net/rpc_protocol.h"

namespace rpc {

namespace {

constexpr int kMaxSlots = 32;
// The longest chat line said for a manager: a player's own line carries 99 characters (C_NetGame::SendChat), and
// `asay` keeps the space before its text.
constexpr size_t kChatLine = 98;
// A console line run for a manager: what the game's own line reader takes (ExecuteConsoleLine's limit).
constexpr size_t kConsoleLine = 499;
// What the command processor reads into (its WORD_SIZE) and a session name's characters.
constexpr size_t kWordLength = 0x1FF;
constexpr size_t kSessionNameLength = 0x32;
// How long after a kick a player's leaving is put down to it (ms).
constexpr uint32_t kKickWindow = 60000;
// The answers and the shutdown's event get this long to go out as the server ends (ms).
constexpr uint32_t kCloseWait = 500;

// ---- texts: the game's are the ANSI code page's (UTF-8 with a Unicode font), the protocol's UTF-8 ----------------

std::string GameToUtf8(const char *text)
{
    const size_t length = std::strlen(text);
    if (json::IsUtf8(text, length))
        return std::string(text, length);
    std::vector<wchar_t> wide(length + 1);
    if (MultiByteToWideChar(CP_ACP, 0, text, -1, wide.data(), static_cast<int>(wide.size())) <= 0)
        return std::string(text, length);   // (written with its bad bytes replaced)
    std::vector<char> utf8(length * 4 + 1);
    const int size = WideCharToMultiByte(CP_UTF8, 0, wide.data(), -1, utf8.data(), static_cast<int>(utf8.size()), nullptr, nullptr);
    return size > 0 ? std::string(utf8.data()) : std::string(text, length);
}

std::string Utf8ToGame(const std::string &text)
{
    bool ascii = true;
    for (const char c : text)
        ascii = ascii && static_cast<unsigned char>(c) < 0x80;
    if (ascii || g_gameProfile.UsesUnicodeFont())
        return text;
    std::vector<wchar_t> wide(text.size() + 1);
    if (MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, wide.data(), static_cast<int>(wide.size())) <= 0)
        return text;
    std::vector<char> ansi(text.size() + 1);
    const int size = WideCharToMultiByte(CP_ACP, 0, wide.data(), -1, ansi.data(), static_cast<int>(ansi.size()), nullptr, nullptr);
    return size > 0 ? std::string(ansi.data()) : text;
}

bool HasControlCharacter(const std::string &text)
{
    for (const char c : text) {
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7F)
            return true;
    }
    return false;
}

// ---- the game's state ----------------------------------------------------------------------------------------------

S_MultiplayerSettings &Settings()
{
    return *g_gameProfile.m_mpSettings;
}

// A session is hosted and a map is running: what the console's own commands ask before they act on one.
bool IsHosting()
{
    return (g_gameRole & GAME_ROLE_SERVER) && (g_gameRole & GAME_ROLE_LOCAL) != GAME_ROLE_LOCAL && GetGame();
}

std::string CurrentMap()
{
    const C_MpMap *map = Settings().GetCurrentMap();
    return map ? GameToUtf8(map->GetName()) : std::string();
}

// One value of the GameSpy status reply (net_search.cpp): the UDP status query's own data.
std::string ServerKey(int key)
{
    S_Qr2Buffer buffer;
    buffer.length = 0;
    buffer.data[0] = 0;
    ReportServerKey(key, &buffer, nullptr);
    return buffer.length > 0 ? GameToUtf8(buffer.data) : std::string();
}

std::vector<Team> Teams()
{
    std::vector<Team> teams;
    if (!IsHosting())
        return teams;
    const int count = ReportCount(QR2_KEY_TEAM, nullptr);
    for (int i = 0; i < count; ++i) {
        Team team;
        S_Qr2Buffer buffer;
        buffer.length = 0;
        buffer.data[0] = 0;
        ReportTeamKey(QR2_TEAM_NAME, i, &buffer, nullptr);
        team.name = buffer.data;
        buffer.length = 0;
        buffer.data[0] = 0;
        ReportTeamKey(QR2_TEAM_SCORE, i, &buffer, nullptr);
        team.score = std::atoi(buffer.data);
        teams.push_back(team);
    }
    return teams;
}

// A player as the table has it now.
struct S_Row {
    Player player;
    int connection = 0;                 // the transport's id: another one in the same slot is another player
    bool spawned = false;               // has a soldier in the game
};

// The connected players: those the console's `listplayers` shows and the status reply counts.
std::vector<S_Row> ReadPlayers()
{
    std::vector<S_Row> rows;
    const S_NetPlayerState *players = g_netGame.LockPlayers();
    const int count = g_netGame.GetPlayerCount();
    for (int slot = 0; slot < count && slot < kMaxSlots; ++slot) {
        const S_NetPlayerState &state = players[slot];
        if (!state.name[0] || state.connection == 0)
            continue;
        S_Row row;
        row.player.name = GameToUtf8(state.name);
        row.player.slot = slot;
        if (state.address) {
            in_addr address;
            address.s_addr = state.address;
            row.player.address = inet_ntoa(address);
        }
        row.player.team = state.team;
        row.player.score = state.stats[NET_STAT_SCORE];
        row.player.deaths = state.stats[NET_STAT_DEATHS];
        row.player.ping = state.stats[NET_STAT_PING];
        row.connection = state.connection;
        row.spawned = state.human != nullptr;
        rows.push_back(row);
    }
    g_netGame.UnlockPlayers();
    return rows;
}

// ---- settings.set: the console's variables -------------------------------------------------------------------------

enum E_Setting {
    SETTING_RULE,                       // a whole number, kept within its limits by the console
    SETTING_AUTO_RESTART,               // ... only before the session
    SETTING_MAX_PING,
    SETTING_MAX_FREQ,
    SETTING_MAX_INACTIVITY,
    SETTING_PORT,
    SETTING_DEDICATED,
    SETTING_PASSWORD,
    SETTING_ADMIN_PASS,
    SETTING_SESSION_NAME,
    SETTING_STYLE,
    SETTING_DOMAIN,
    SETTING_VOICE,
    SETTING_TOKEN,
};

const struct {
    const char *name;
    E_Setting kind;
} SETTINGS[] = {
    {"maxclients", SETTING_RULE},      {"pointlimit", SETTING_RULE},        {"roundlimit", SETTING_RULE},
    {"roundcount", SETTING_RULE},      {"warmup", SETTING_RULE},            {"respawntime", SETTING_RULE},
    {"allowrespawn", SETTING_RULE},    {"friendlyfire", SETTING_RULE},      {"autoteambalance", SETTING_RULE},
    {"3rdpersonview", SETTING_RULE},   {"spawnprotection", SETTING_RULE},   {"inversedamage", SETTING_RULE},
    {"fallingdmg", SETTING_RULE},      {"floodprotect", SETTING_RULE},      {"allowvehicles", SETTING_RULE},
    {"coopdifficulty", SETTING_RULE},  {"cooplives", SETTING_RULE},         {"allowcrosshair", SETTING_RULE},
    {"spawnonstart", SETTING_RULE},    {"teamlives", SETTING_RULE},         {"autorestart", SETTING_AUTO_RESTART},
    {"maxping", SETTING_MAX_PING},     {"maxfreq", SETTING_MAX_FREQ},       {"maxinactivity", SETTING_MAX_INACTIVITY},
    {"port", SETTING_PORT},            {"dedicated", SETTING_DEDICATED},    {"password", SETTING_PASSWORD},
    {"adminpass", SETTING_ADMIN_PASS}, {"sessionname", SETTING_SESSION_NAME}, {"style", SETTING_STYLE},
    {"domain", SETTING_DOMAIN},        {"voicechat", SETTING_VOICE},        {"rpctoken", SETTING_TOKEN},
};

// A whole number that fits an int: a JSON number, or a string that is one.
bool WholeNumber(const json::Value &value, int *out)
{
    long long number;
    if (value.IsInteger()) {
        number = value.AsInteger();
    } else if (value.IsString()) {
        const std::string &text = value.AsString();
        const size_t digits = text.find_first_not_of('-');
        if (text.empty() || text.size() > 11 || digits > 1 || digits == std::string::npos ||
            text.find_first_not_of("0123456789", digits) != std::string::npos)
            return false;
        number = std::atoll(text.c_str());
    } else {
        // (A number written with a point or an exponent: whole if its value is.)
        const double real = value.AsDouble();
        if (real != std::floor(real) || real < -2147483648.0 || real > 2147483647.0)
            return false;
        number = static_cast<long long>(real);
    }
    if (number < -2147483647LL - 1 || number > 2147483647LL)
        return false;
    *out = static_cast<int>(number);
    return true;
}

bool OneOf(const std::string &word, std::initializer_list<const char *> words)
{
    for (const char *known : words) {
        if (_stricmp(word.c_str(), known) == 0)
            return true;
    }
    return false;
}

// ---- the players' comings and goings -------------------------------------------------------------------------------

// A slot's player as last seen.
struct S_Seen {
    bool present = false;
    int connection = 0;
    std::string name;
    // Finished loading: it has had a soldier in this map (a round's restart takes the soldiers away, not this).
    bool inGame = false;
    std::string kick;                   // why it was kicked, at `kickTime`
    uint32_t kickTime = 0;
};

class GameHost : public Host {
public:
    std::string ServerName() override
    {
        char name[64];
        std::snprintf(name, sizeof name, "HD2DS_Port %d.%d", g_versionMajor, g_versionMinor);
        return name;
    }
    std::string GameName() override { return "sabresquadron"; }
    int GamePort() override { return Settings().port; }
    std::vector<std::string> Capabilities() override { return {"events", "chat", "slots", "addresses"}; }
    std::vector<std::string> Events() override
    {
        return {"player_joined", "player_in_game", "player_left", "chat", "map_changed", "round_ended", "shutdown"};
    }
    void Log(const std::string &line) override { GetConsole()->AddLine(line.c_str()); }

    bool Hosting() override { return IsHosting(); }
    Status GetStatus() override;
    std::vector<Player> GetPlayers() override;
    Failure Kick(const Player &player, const std::string &reason) override;
    Failure Say(const std::string &line) override;
    size_t ChatLineLength() override { return kChatLine; }
    Failure NextMap(const std::string *map) override;
    Failure RestartRound() override;
    void Quit() override;
    Failure SetSetting(const std::string &name, const json::Value &value) override;
    Failure AddMap(const std::string &map) override;
    Failure RemoveMap(const std::string &map) override;
    Failure Exec(const std::string &line, std::vector<std::string> *output) override;
};

struct S_State {
    Switches switches;
    bool tokenFileBad = false;          // "-rpctokenfile" named a file with no token in it
    bool started = false;               // Start was called: the config has been read
    GameHost host;
    Server server{host};
    Listener listener{server, host};
    S_Seen seen[kMaxSlots];
    std::string map;                    // the map last told of
};

// (Never destroyed: the process ends with it, after Shutdown closed the sockets.)
S_State &State()
{
    static S_State *const state = new S_State;
    return *state;
}

// The table compared with what was seen last: who came, who finished loading, who left (told as events), and the
// players as they are now.
std::vector<Player> TrackPlayers()
{
    S_State &state = State();
    std::vector<S_Row> rows = ReadPlayers();
    S_Row *bySlot[kMaxSlots] = {};
    for (S_Row &row : rows)
        bySlot[row.player.slot] = &row;
    const uint32_t now = GetTickCount();
    for (int slot = 0; slot < kMaxSlots; ++slot) {
        S_Seen &seen = state.seen[slot];
        S_Row *row = bySlot[slot];
        if (seen.present && (!row || row->connection != seen.connection)) {
            if (state.listener.Wanted("player_left")) {
                json::Value params = json::Value::Object();
                params.Set("name", seen.name);
                params.Set("slot", slot);
                if (!seen.kick.empty() && now - seen.kickTime < kKickWindow)
                    params.Set("reason", seen.kick);
                state.listener.Broadcast("player_left", params);
            }
            seen = S_Seen();
        }
        if (!row)
            continue;
        const bool joined = !seen.present;
        if (joined) {
            seen.present = true;
            seen.connection = row->connection;
            seen.name = row->player.name;
        }
        const bool entered = !seen.inGame && row->spawned;
        if (entered)
            seen.inGame = true;
        row->player.inGame = seen.inGame;
        for (const char *event : {joined ? "player_joined" : nullptr, entered ? "player_in_game" : nullptr}) {
            if (!event || !state.listener.Wanted(event))
                continue;
            json::Value params = json::Value::Object();
            params.Set("player", ToJson(row->player));
            state.listener.Broadcast(event, params);
        }
    }
    std::vector<Player> players;
    for (const S_Row &row : rows)
        players.push_back(row.player);
    return players;
}

// The listener opened, if "-rpc" asked for it and a token is set; the console told either way.
void TryOpen()
{
    S_State &state = State();
    if (!state.switches.listen || state.listener.IsOpen())
        return;
    std::string ip;
    int port = 0;
    if (!ParseAddress(state.switches.address, &ip, &port)) {
        state.host.Log("RPC: not listening: -rpc takes <ip>:<port>, an IPv4 address and a port (got \"" + state.switches.address + "\")");
        return;
    }
    if (!state.server.HasToken()) {
        if (state.tokenFileBad)
            state.host.Log("RPC: the token file \"" + state.switches.tokenFile +
                           "\" cannot be read or holds no token (16 to 128 printable characters, no spaces)");
        state.host.Log("RPC: not listening: no token. Name a token file with -rpctokenfile or set rpctoken in the config.");
        return;
    }
    std::string error;
    if (!state.listener.Open(ip, port, &error)) {
        state.host.Log("RPC: not listening on " + state.switches.address + ": " + error);
        return;
    }
    state.host.Log("RPC: listening on " + state.switches.address);
}

// ---- the requests --------------------------------------------------------------------------------------------------

Status GameHost::GetStatus()
{
    // The UDP status query's fields from where it takes them; empty while no map runs, as its reply is.
    Status status;
    status.hosting = IsHosting();
    status.hostname = ServerKey(QR2_HOSTNAME);
    status.version = ServerKey(QR2_GAMEVER);
    status.map = ServerKey(QR2_MAPNAME);
    status.gameType = ServerKey(QR2_GAMETYPE);
    status.gameMode = ServerKey(QR2_GAMEMODE);
    status.maxPlayers = std::atoi(ServerKey(QR2_MAXPLAYERS).c_str());
    status.dedicated = true;
    status.password = std::atoi(ServerKey(QR2_PASSWORD).c_str()) != 0;
    status.voiceChat = ServerKey(QR2_VOICECHAT);
    status.expansion = true;
    status.players = GetPlayers();
    status.numPlayers = static_cast<int>(status.players.size());
    status.teams = Teams();
    return status;
}

std::vector<Player> GameHost::GetPlayers()
{
    return TrackPlayers();
}

Failure GameHost::Kick(const Player &player, const std::string &reason)
{
    // (The console's `kickplayer <slot>`.)
    g_netGame.KickPlayer(player.slot, 0);
    if (!reason.empty() && player.slot >= 0 && player.slot < kMaxSlots) {
        S_Seen &seen = State().seen[player.slot];
        seen.kick = "kicked: " + reason;
        seen.kickTime = GetTickCount();
    }
    return Done();
}

Failure GameHost::Say(const std::string &line)
{
    // (The console's `asay`: the rest of the line is the admin's chat.)
    GetCommandProcessor()->Execute(("asay " + Utf8ToGame(line)).c_str());
    return Done();
}

Failure GameHost::NextMap(const std::string *map)
{
    // (The console's `nextmap`; a name it does not find it passes over without a word.)
    if (!map) {
        ChangeMap(nullptr);
        return Done();
    }
    const std::string name = Utf8ToGame(*map);
    for (const C_MpMap *known : Settings().maps) {
        if (_stricmp(known->GetName(), name.c_str()) == 0) {
            ChangeMap(known->GetName());
            return Done();
        }
    }
    return Fail(kRefused, "no map named " + *map + " in the rotation");
}

Failure GameHost::RestartRound()
{
    // (The console's `restart`.)
    GetGame()->StartNextRound();
    return Done();
}

void GameHost::Quit()
{
    GetCommandProcessor()->Execute("quit");
}

Failure GameHost::SetSetting(const std::string &name, const json::Value &value)
{
    const E_Setting *kind = nullptr;
    const char *keyword = nullptr;
    for (const auto &setting : SETTINGS) {
        if (_stricmp(setting.name, name.c_str()) == 0) {
            kind = &setting.kind;
            keyword = setting.name;
        }
    }
    if (!kind)
        return Fail(kUnknownSetting, "no setting named " + name);
    const bool hosted = (g_gameRole & GAME_ROLE_LOCAL) != GAME_ROLE_LOCAL;
    const Failure beforeSession = Fail(kRefused, std::string(keyword) + " is set before the session starts");
    const Failure notWhole = Fail(kInvalidValue, std::string(keyword) + " takes a whole number");
    // The console's own line for it, once the value is one the console reads as meant.
    std::string line;
    int number = 0;
    const std::string text = value.IsString() ? Utf8ToGame(value.AsString()) : std::string();
    switch (*kind) {
    case SETTING_AUTO_RESTART:
        if (hosted)
            return beforeSession;
        [[fallthrough]];
    case SETTING_RULE: {
        if (!WholeNumber(value, &number))
            return notWhole;
        // (The console keeps a rule within its limits without a word: a manager is told.)
        GetCommandProcessor();          // (the set-up the limits depend on)
        const int kept = ConsoleRuleValue(keyword, number);
        if (kept != number)
            return Fail(kInvalidValue, std::string(keyword) + " cannot be " + std::to_string(number) + ": the game would make it " +
                                           std::to_string(kept));
        break;
    }
    case SETTING_DEDICATED:
        if (!WholeNumber(value, &number))
            return notWhole;
        break;
    case SETTING_MAX_PING:
        if (!WholeNumber(value, &number))
            return notWhole;
        if (number < 0)
            return Fail(kInvalidValue, "maxping is 0 (no limit) or more");
        break;
    case SETTING_MAX_FREQ:
        if (!WholeNumber(value, &number))
            return notWhole;
        if (number < 1 || number > 1000)
            return Fail(kInvalidValue, "maxfreq is 1 to 1000");
        break;
    case SETTING_MAX_INACTIVITY:
        if (!WholeNumber(value, &number))
            return notWhole;
        if (number < 0 || number > 0x7FFFFFFF / 1000)
            return Fail(kInvalidValue, "maxinactivity is 0 (no limit) to 2147483 seconds");
        break;
    case SETTING_PORT:
        if (hosted)
            return beforeSession;
        if (!WholeNumber(value, &number))
            return notWhole;
        if (number < 1 || number > 0xFFFF)
            return Fail(kInvalidValue, "port is 1 to 65535");
        break;
    case SETTING_SESSION_NAME:
        if (hosted)
            return beforeSession;
        [[fallthrough]];
    case SETTING_PASSWORD:
    case SETTING_ADMIN_PASS: {
        if (!value.IsString())
            return Fail(kInvalidValue, std::string(keyword) + " takes a string");
        if (text.empty() && *kind != SETTING_PASSWORD)
            return Fail(kInvalidValue, std::string(keyword) + " cannot be empty");
        if (text.size() > (*kind == SETTING_SESSION_NAME ? kSessionNameLength : kWordLength))
            return Fail(kInvalidValue, std::string(keyword) + " is too long");
        if (HasControlCharacter(text) || text.find('"') != std::string::npos)
            return Fail(kInvalidValue, "the console takes no '\"' and no control characters");
        // (The console's reader: such a word is a number to it, and the variable is then shown, not set.)
        if (!text.empty() && (text[0] == '-' || (text[0] >= '0' && text[0] <= '9')))
            return Fail(kInvalidValue, std::string("the console reads a value that starts with a digit or '-' as a number: ") +
                                           keyword + " cannot start with one");
        line = std::string(keyword) + " \"" + text + "\"";
        break;
    }
    case SETTING_STYLE:
        if (hosted)
            return beforeSession;
        if (!OneOf(text, {"deathmatch", "occupation", "objectives", "cooperative"}))
            return Fail(kInvalidValue, "style is deathmatch, occupation, objectives or cooperative");
        line = "style " + text;
        break;
    case SETTING_DOMAIN:
        if (!OneOf(text, {"local", "internet"}))
            return Fail(kInvalidValue, "domain is local or internet");
        line = "domain " + text;
        break;
    case SETTING_VOICE:
        if (!OneOf(text, {"vr12", "sc03", "sc06", "truespeech", "gsm", "adpcm", "pcm", "none"}))
            return Fail(kInvalidValue, "voicechat is vr12, sc03, sc06, truespeech, gsm, adpcm, pcm or none");
        line = "voicechat " + text;
        break;
    case SETTING_TOKEN:
        return Fail(kRefused, "rpctoken is set in the server's config, not over the connection it guards");
    }
    if (line.empty())
        line = std::string(keyword) + " " + std::to_string(number);
    GetCommandProcessor()->Execute(line.c_str());
    // Read back: the console says nothing when it does not take a value. A rule as the console shows it
    // ("<keyword>  <value>"), the strings from the set-up.
    if (*kind == SETTING_RULE || *kind == SETTING_AUTO_RESTART) {
        std::vector<std::string> shown;
        GetConsole()->Capture(&shown);
        GetCommandProcessor()->Execute(keyword);
        GetConsole()->Capture(nullptr);
        const size_t at = shown.empty() ? std::string::npos : shown.back().rfind(' ');
        if (at == std::string::npos || std::atoi(shown.back().c_str() + at + 1) != number)
            return Fail(kInternalError, std::string("the console did not take ") + keyword);
        return Done();
    }
    const S_MultiplayerSettings &settings = Settings();
    const bool taken = *kind == SETTING_PASSWORD     ? text == settings.password.c_str()
                       : *kind == SETTING_ADMIN_PASS ? text == settings.adminPassword.c_str()
                       : *kind == SETTING_SESSION_NAME ? text == settings.sessionName
                                                       : true;
    return taken ? Done() : Fail(kInternalError, std::string("the console did not take ") + keyword);
}

Failure GameHost::AddMap(const std::string &map)
{
    // (The console's `mapname <map>`. The processor makes the set-up the maps are taken from.)
    GetCommandProcessor();
    if (map.empty() || !Settings().AddMap(Utf8ToGame(map).c_str()))
        return Fail(kRefused, "no map named " + map + " for this game style");
    return Done();
}

Failure GameHost::RemoveMap(const std::string &map)
{
    // (The console's `removemap <map>`: any but the map being played.)
    S_MultiplayerSettings &settings = Settings();
    const std::string name = Utf8ToGame(map);
    const C_MpMap *current = settings.GetCurrentMap();
    if (settings.RemoveMap(name.c_str()))
        return Done();
    if (current && _stricmp(current->GetName(), name.c_str()) == 0)
        return Fail(kRefused, map + " is the map being played");
    return Fail(kRefused, "no map named " + map + " in the rotation");
}

Failure GameHost::Exec(const std::string &line, std::vector<std::string> *output)
{
    if (line.size() > kConsoleLine)
        return Fail(kBadParams, "a console line is at most " + std::to_string(kConsoleLine) + " characters");
    if (HasControlCharacter(line))
        return Fail(kBadParams, "a console line is one line, without control characters");
    // What the console is given while the line runs is the line's output.
    std::vector<std::string> printed;
    GetConsole()->Capture(&printed);
    GetCommandProcessor()->Execute(Utf8ToGame(line).c_str());
    GetConsole()->Capture(nullptr);
    for (const std::string &text : printed)
        output->push_back(GameToUtf8(text.c_str()));
    return Done();
}

}  // namespace

// ---- the server's side ---------------------------------------------------------------------------------------------

const char *CommandLine()
{
    static const std::string *const line = new std::string(StripSwitches(GetCommandLineA()));
    return line->c_str();
}

void ReadCommandLine()
{
    S_State &state = State();
    state.switches = FindSwitches(GetCommandLineA());
    if (state.switches.hasTokenFile) {
        state.server.SetFileToken(ReadTokenFile(state.switches.tokenFile.c_str()));
        state.tokenFileBad = !state.server.HasToken();
    }
}

void Start()
{
    S_State &state = State();
    if (state.started)
        return;
    state.started = true;
    if (state.switches.hasTokenFile && !state.switches.listen)
        state.host.Log("RPC: not listening: -rpctokenfile without -rpc <ip>:<port>");
    TryOpen();
}

void Poll()
{
    S_State &state = State();
    // (Nothing listens: nothing is done, and the server's loop is the original's.)
    if (!state.started || !state.listener.IsOpen())
        return;
    TrackPlayers();
    state.listener.Poll(GetTickCount());
}

void Shutdown()
{
    S_State &state = State();
    if (!state.listener.IsOpen())
        return;
    json::Value params = json::Value::Object();
    // (The console's `quit` and server.quit, or the process told to end: Ctrl+C, the console closed, SIGTERM.)
    params.Set("reason", C_Console::QuitRequested() ? "stopped" : "quit");
    state.listener.Broadcast("shutdown", params);
    state.listener.Close(kCloseWait);
}

bool SetConfigToken(const char *token)
{
    S_State &state = State();
    if (!Server::IsToken(token))
        return false;
    state.server.SetConfigToken(token);
    // (A token given after the start, at the console: "-rpc" can now be honoured.)
    if (state.started)
        TryOpen();
    return true;
}

bool HasConfigToken()
{
    return State().server.HasConfigToken();
}

void OnChat(const char *name, const char *text, bool teamOnly)
{
    S_State &state = State();
    if (!state.listener.Wanted("chat"))
        return;
    json::Value params = json::Value::Object();
    params.Set("name", GameToUtf8(name));
    params.Set("text", GameToUtf8(text));
    params.Set("team_only", teamOnly);
    state.listener.Broadcast("chat", params);
}

void OnRoundEnded()
{
    S_State &state = State();
    if (!state.listener.Wanted("round_ended"))
        return;
    json::Value params = json::Value::Object();
    params.Set("teams", ToJson(Teams()));
    state.listener.Broadcast("round_ended", params);
}

void OnMapStarted()
{
    S_State &state = State();
    // The players load the new map: in the game again once they have a soldier in it.
    for (S_Seen &seen : state.seen)
        seen.inGame = false;
    const std::string map = CurrentMap();
    json::Value params = json::Value::Object();
    params.Set("from", state.map);
    params.Set("to", map);
    state.map = map;
    state.listener.Broadcast("map_changed", params);
}

void OnPlayerKicked(int slot, int reason)
{
    if (slot < 0 || slot >= kMaxSlots)
        return;
    S_Seen &seen = State().seen[slot];
    static const char *const REASONS[] = {"kicked", "kicked for team kills", "kicked for a high ping", "kicked for being idle"};
    seen.kick = reason >= 0 && reason < 4 ? REASONS[reason] : "kicked";
    seen.kickTime = GetTickCount();
}

}  // namespace rpc

#endif  // HD2_DEDICATED
