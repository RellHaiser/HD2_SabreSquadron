// The dedicated server's management protocol: see rpc_protocol.h.
#ifdef HD2_DEDICATED

#include "net/rpc_protocol.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace rpc {

// ---- the wire's values ---------------------------------------------------------------------------------------------

json::Value ToJson(const Player &player)
{
    json::Value value = json::Value::Object();
    value.Set("name", player.name);
    if (player.slot >= 0)
        value.Set("slot", player.slot);
    if (!player.address.empty())
        value.Set("address", player.address);
    value.Set("in_game", player.inGame);
    value.Set("team", player.team);
    value.Set("score", player.score);
    value.Set("deaths", player.deaths);
    value.Set("ping", player.ping < 0 ? 0 : player.ping);
    return value;
}

json::Value ToJson(const std::vector<Team> &teams)
{
    json::Value value = json::Value::Array();
    for (const Team &team : teams) {
        json::Value &item = value.Push(json::Value::Object());
        item.Set("name", team.name);
        item.Set("score", team.score);
    }
    return value;
}

json::Value ToJson(const Status &status)
{
    json::Value value = json::Value::Object();
    value.Set("hosting", status.hosting);
    value.Set("hostname", status.hostname);
    value.Set("version", status.version);
    value.Set("map", status.map);
    value.Set("game_type", status.gameType);
    value.Set("game_mode", status.gameMode);
    value.Set("num_players", status.numPlayers);
    value.Set("max_players", status.maxPlayers);
    value.Set("dedicated", status.dedicated);
    value.Set("password", status.password);
    value.Set("voice_chat", status.voiceChat);
    value.Set("expansion", status.expansion);
    json::Value &players = value.Set("players", json::Value::Array());
    for (const Player &player : status.players)
        players.Push(ToJson(player));
    value.Set("teams", ToJson(status.teams));
    return value;
}

namespace {

json::Value Strings(const std::vector<std::string> &texts)
{
    json::Value value = json::Value::Array();
    for (const std::string &text : texts)
        value.Push(text);
    return value;
}

// A member of `params` that is there and not null.
const json::Value *Param(const json::Value &params, const char *name)
{
    const json::Value *value = params.Find(name);
    return value && !value->IsNull() ? value : nullptr;
}

// A text the request must carry.
Failure TextParam(const json::Value &params, const char *name, std::string *out)
{
    const json::Value *value = Param(params, name);
    if (!value)
        return Fail(kBadParams, std::string("no \"") + name + "\"");
    if (!value->IsString())
        return Fail(kBadParams, std::string("\"") + name + "\" is not a string");
    *out = value->AsString();
    return Done();
}

// A text for the log: printable ASCII, cut short.
std::string ForLog(const std::string &text)
{
    std::string shown;
    for (const char c : text) {
        if (shown.size() == 64)
            break;
        shown += c >= 0x20 && c < 0x7F ? c : '?';
    }
    return shown;
}

std::string ErrorLine(const json::Value &id, const Failure &failure, const json::Value *data = nullptr)
{
    json::Value response = json::Value::Object();
    response.Set("jsonrpc", "2.0");
    response.Set("id", id);
    json::Value &error = response.Set("error", json::Value::Object());
    error.Set("code", failure.code);
    error.Set("message", failure.message);
    if (data && !data->IsNull())
        error.Set("data", *data);
    return json::Write(response);
}

std::string ResultLine(const json::Value &id, json::Value result)
{
    json::Value response = json::Value::Object();
    response.Set("jsonrpc", "2.0");
    response.Set("id", id);
    response.Set("result", std::move(result));
    return json::Write(response);
}

}  // namespace

// ---- a request -----------------------------------------------------------------------------------------------------

std::string Server::EventLine(const std::string &name, const json::Value &params)
{
    json::Value note = json::Value::Object();
    note.Set("jsonrpc", "2.0");
    note.Set("method", "event." + name);
    note.Set("params", params);
    return json::Write(note);
}

bool Server::IsToken(const std::string &text)
{
    if (text.size() < 16 || text.size() > 128)
        return false;
    for (const char c : text) {
        if (c <= 0x20 || c >= 0x7F)
            return false;
    }
    return true;
}

bool SameText(const std::string &a, const std::string &b)
{
    // Every byte of the longer is looked at, whatever the other holds: the time tells a guesser nothing of how much
    // of a guess was right.
    const size_t size = a.size() > b.size() ? a.size() : b.size();
    unsigned difference = static_cast<unsigned>(a.size() ^ b.size());
    for (size_t i = 0; i < size; ++i) {
        const unsigned char x = i < a.size() ? static_cast<unsigned char>(a[i]) : 0;
        const unsigned char y = i < b.size() ? static_cast<unsigned char>(b[i]) : 0;
        difference |= static_cast<unsigned>(x ^ y);
    }
    return difference == 0;
}

bool Server::Accepts(const std::string &token) const
{
    // (Both compared, always: with both set either is accepted, §2.)
    const bool file = SameText(token, m_fileToken) && !m_fileToken.empty();
    const bool config = SameText(token, m_configToken) && !m_configToken.empty();
    return file || config;
}

Reply Server::Handle(Session &session, const char *line, size_t length)
{
    Reply reply;
    if (length && line[length - 1] == '\r')
        --length;
    // (A blank line is no message: passed over, so a person typing at a terminal is not answered with errors.)
    size_t blank = 0;
    while (blank < length && (line[blank] == ' ' || line[blank] == '\t'))
        ++blank;
    if (blank == length)
        return reply;

    const json::Value noId;
    json::Value request;
    std::string error;
    if (!json::Parse(line, length, &request, &error)) {
        reply.line = ErrorLine(noId, Fail(kParseError, "not JSON: " + error));
        return reply;
    }
    if (!request.IsObject()) {
        reply.line = ErrorLine(noId, Fail(kInvalidRequest, request.IsArray() ? "batches are not used" : "a request is an object"));
        return reply;
    }
    const json::Value *id = request.Find("id");
    if (id && !id->IsNull() && !id->IsString() && !id->IsNumber()) {
        reply.line = ErrorLine(noId, Fail(kInvalidRequest, "\"id\" is a number or a string"));
        return reply;
    }
    const json::Value *version = request.Find("jsonrpc");
    const json::Value *method = request.Find("method");
    const char *wrong = nullptr;
    if (!version || !version->IsString() || version->AsString() != "2.0")
        wrong = "\"jsonrpc\" is not \"2.0\"";
    else if (!method || !method->IsString())
        wrong = "no \"method\"";
    if (wrong) {
        reply.line = ErrorLine(id ? *id : noId, Fail(kInvalidRequest, wrong));
        return reply;
    }
    // A notification: the protocol has none from a manager (§1), and nothing can be answered. Not run.
    if (!id)
        return reply;

    const json::Value *given = request.Find("params");
    json::Value params = json::Value::Object();
    if (given && !given->IsNull()) {
        if (!given->IsObject()) {
            reply.line = ErrorLine(*id, Fail(kBadParams, "\"params\" is an object"));
            return reply;
        }
        params = *given;
    }

    json::Value result = json::Value::Object();
    json::Value errorData;
    Failure failure;
    if (method->AsString() == "hello")
        failure = Hello(session, params, &result, &errorData, &reply);
    else if (!session.greeted)
        failure = Fail(kHelloRequired, "say hello first");
    else
        failure = Call(session, method->AsString(), params, &result, &reply);
    if (failure.Ok()) {
        reply.line = ResultLine(*id, std::move(result));
    } else {
        reply.line = ErrorLine(*id, failure, &errorData);
        reply.quit = false;
    }
    return reply;
}

Failure Server::Hello(Session &session, const json::Value &params, json::Value *result, json::Value *errorData, Reply *reply)
{
    std::string token;
    Failure failure = TextParam(params, "token", &token);
    if (!failure.Ok())
        return failure;
    const json::Value *protocol = Param(params, "protocol");
    if (!protocol || !protocol->IsInteger())
        return Fail(kBadParams, "\"protocol\" is not a whole number");
    std::string client;
    if (const json::Value *name = Param(params, "client")) {
        if (!name->IsString())
            return Fail(kBadParams, "\"client\" is not a string");
        client = name->AsString();
    }
    // The token first: a connection without it learns nothing else.
    if (!Accepts(token)) {
        ++m_failures;
        m_host.Log("RPC: wrong token from " + session.peer);
        reply->close = true;
        if (m_failures > kFreeFailures)
            reply->delay = kFailureDelay;
        return Fail(kUnauthorized, "unauthorized");
    }
    m_failures = 0;
    if (protocol->AsInteger() < kProtocol) {
        json::Value &range = *errorData = json::Value::Object();
        range.Set("min", kProtocol);
        range.Set("max", kProtocol);
        return Fail(kUnsupportedProtocol, "this server speaks protocol " + std::to_string(kProtocol));
    }
    if (!session.greeted)
        m_host.Log("RPC: " + (client.empty() ? std::string("a manager") : ForLog(client)) + " connected from " + session.peer);
    session.greeted = true;
    result->Set("protocol", kProtocol);
    result->Set("server", m_host.ServerName());
    result->Set("game", m_host.GameName());
    result->Set("capabilities", Strings(m_host.Capabilities()));
    if (const int port = m_host.GamePort())
        result->Set("game_port", port);
    return Done();
}

Failure Server::Call(Session &session, const std::string &method, const json::Value &params, json::Value *result, Reply *reply)
{
    const Failure notHosting = Fail(kNotHosting, "the server is not hosting a session");
    if (method == "ping")
        return Done();
    if (method == "status.get") {
        *result = ToJson(m_host.GetStatus());
        return Done();
    }
    if (method == "players.list") {
        json::Value &players = result->Set("players", json::Value::Array());
        for (const Player &player : m_host.GetPlayers())
            players.Push(ToJson(player));
        return Done();
    }
    if (method == "players.kick")
        return m_host.Hosting() ? Kick(params) : notHosting;
    if (method == "chat.say")
        return m_host.Hosting() ? Say(params) : notHosting;
    if (method == "map.next") {
        if (!m_host.Hosting())
            return notHosting;
        const json::Value *map = Param(params, "map");
        if (map && !map->IsString())
            return Fail(kBadParams, "\"map\" is not a string");
        return m_host.NextMap(map ? &map->AsString() : nullptr);
    }
    if (method == "round.restart")
        return m_host.Hosting() ? m_host.RestartRound() : notHosting;
    if (method == "server.quit") {
        reply->quit = true;
        return Done();
    }
    if (method == "settings.set") {
        std::string name;
        const Failure failure = TextParam(params, "name", &name);
        if (!failure.Ok())
            return failure;
        const json::Value *value = Param(params, "value");
        if (!value)
            return Fail(kBadParams, "no \"value\"");
        if (!value->IsNumber() && !value->IsString())
            return Fail(kInvalidValue, "a value is a number or a string");
        return m_host.SetSetting(name, *value);
    }
    if (method == "maps.add" || method == "maps.remove") {
        std::string map;
        const Failure failure = TextParam(params, "map", &map);
        if (!failure.Ok())
            return failure;
        if (method == "maps.add")
            return m_host.AddMap(map);
        return m_host.Hosting() ? m_host.RemoveMap(map) : notHosting;
    }
    if (method == "console.exec") {
        std::string line;
        Failure failure = TextParam(params, "line", &line);
        if (!failure.Ok())
            return failure;
        std::vector<std::string> output;
        failure = m_host.Exec(line, &output);
        if (!failure.Ok())
            return failure;
        result->Set("output", Strings(output));
        return Done();
    }
    if (method == "events.subscribe" || method == "events.unsubscribe")
        return Subscribe(session, params, method == "events.subscribe", result);
    return Fail(kUnknownMethod, "no method named " + ForLog(method));
}

Failure Server::Kick(const json::Value &params)
{
    std::string name;
    const Failure failure = TextParam(params, "name", &name);
    if (!failure.Ok())
        return failure;
    const json::Value *slot = Param(params, "slot");
    if (slot && !slot->IsInteger())
        return Fail(kBadParams, "\"slot\" is not a whole number");
    std::string reason;
    if (const json::Value *given = Param(params, "reason")) {
        if (!given->IsString())
            return Fail(kBadParams, "\"reason\" is not a string");
        reason = given->AsString();
    }
    // The player in `slot` if its name matches, else the first of that name (§4).
    const std::vector<Player> players = m_host.GetPlayers();
    const Player *found = nullptr;
    if (slot) {
        for (const Player &player : players) {
            if (player.slot == slot->AsInteger() && player.name == name)
                found = &player;
        }
    }
    if (!found) {
        for (const Player &player : players) {
            if (player.name == name) {
                found = &player;
                break;
            }
        }
    }
    if (!found)
        return Fail(kNoSuchPlayer, "no player named " + ForLog(name));
    return m_host.Kick(*found, reason);
}

Failure Server::Say(const json::Value &params)
{
    std::string text;
    const Failure failure = TextParam(params, "text", &text);
    if (!failure.Ok())
        return failure;
    const size_t length = m_host.ChatLineLength();
    for (const std::string &line : WrapChat(text, length, length)) {
        const Failure said = m_host.Say(line);
        if (!said.Ok())
            return said;
    }
    return Done();
}

Failure Server::Subscribe(Session &session, const json::Value &params, bool add, json::Value *result)
{
    const json::Value *events = Param(params, "events");
    if (!events || !events->IsArray())
        return Fail(kBadParams, "\"events\" is not an array");
    const std::vector<std::string> known = m_host.Events();
    for (const json::Value &event : events->Items()) {
        if (!event.IsString())
            return Fail(kBadParams, "an event's name is a string");
    }
    for (const json::Value &event : events->Items()) {
        const std::string &name = event.AsString();
        if (!add)
            session.events.erase(name);
        else if (std::find(known.begin(), known.end(), name) != known.end())   // (unknown names are left out, §4)
            session.events.insert(name);
    }
    // (A set: in order.)
    result->Set("events", Strings(std::vector<std::string>(session.events.begin(), session.events.end())));
    return Done();
}

// ---- tokens and chat lines -----------------------------------------------------------------------------------------

std::string ReadTokenFile(const char *path)
{
    FILE *file = std::fopen(path, "rb");
    if (!file)
        return std::string();
    char buffer[512];
    const size_t read = std::fread(buffer, 1, sizeof buffer, file);
    std::fclose(file);
    std::string line(buffer, read);
    if (line.compare(0, 3, "\xEF\xBB\xBF") == 0)
        line.erase(0, 3);
    line.erase(std::min(line.find_first_of("\r\n"), line.size()));
    return Server::IsToken(line) ? line : std::string();
}

std::vector<std::string> WrapChat(const std::string &text, size_t maxChars, size_t maxBytes)
{
    std::vector<std::string> lines;
    if (maxChars == 0 || maxBytes < 4)
        return lines;
    size_t at = 0;
    while (at <= text.size()) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos)
            end = text.size();
        // One line of the text: its control characters as spaces, the spaces at its ends dropped.
        std::string rest(text, at, end - at);
        at = end + 1;
        for (char &c : rest) {
            if (static_cast<unsigned char>(c) < 0x20 || c == 0x7F)
                c = ' ';
        }
        while (!rest.empty()) {
            rest.erase(0, rest.find_first_not_of(' '));
            // As much as fits: whole characters (a UTF-8 sequence is never cut).
            size_t chars = 0, fit = 0, lastSpace = std::string::npos;
            while (fit < rest.size()) {
                size_t next = fit + 1;
                while (next < rest.size() && next - fit < 4 && (static_cast<unsigned char>(rest[next]) & 0xC0) == 0x80)
                    ++next;
                if (chars + 1 > maxChars || next > maxBytes)
                    break;
                if (rest[fit] == ' ')
                    lastSpace = fit;
                ++chars;
                fit = next;
            }
            // (A text longer than a line breaks at its last space, if it has one.)
            if (fit < rest.size() && rest[fit] != ' ' && lastSpace != std::string::npos && lastSpace > 0)
                fit = lastSpace;
            std::string line(rest, 0, fit);
            rest.erase(0, fit);
            line.erase(line.find_last_not_of(' ') + 1);
            if (!line.empty())
                lines.push_back(std::move(line));
        }
    }
    return lines;
}

// ---- the command line ----------------------------------------------------------------------------------------------

namespace {

struct S_Argument {
    size_t begin;                       // in the command line
    size_t end;
    std::string text;                   // without its quotes
};

bool IsSpace(char c)
{
    return c == ' ' || c == '\t';
}

std::vector<S_Argument> SplitArguments(const std::string &line)
{
    std::vector<S_Argument> arguments;
    size_t at = 0;
    while (at < line.size()) {
        while (at < line.size() && IsSpace(line[at]))
            ++at;
        if (at == line.size())
            break;
        S_Argument argument;
        argument.begin = at;
        bool quoted = false;
        for (; at < line.size() && (quoted || !IsSpace(line[at])); ++at) {
            if (line[at] == '"')
                quoted = !quoted;
            else
                argument.text += line[at];
        }
        argument.end = at;
        arguments.push_back(std::move(argument));
    }
    return arguments;
}

// The switches' arguments: the index of each switch (0: none); its value is the argument after it, if there is one.
void LocateSwitches(const std::vector<S_Argument> &arguments, size_t *listen, size_t *tokenFile)
{
    *listen = *tokenFile = 0;
    for (size_t i = 1; i < arguments.size(); ++i) {
        size_t *found = arguments[i].text == kListenSwitch      ? listen
                        : arguments[i].text == kTokenFileSwitch ? tokenFile
                                                                : nullptr;
        if (!found)
            continue;
        // (The first counts; a later one is cut out all the same, by StripSwitches.)
        if (*found == 0)
            *found = i;
        ++i;   // its value is no switch, whatever it says
    }
}

}  // namespace

Switches FindSwitches(const std::string &commandLine)
{
    const std::vector<S_Argument> arguments = SplitArguments(commandLine);
    size_t listen, tokenFile;
    LocateSwitches(arguments, &listen, &tokenFile);
    Switches switches;
    if (listen) {
        switches.listen = true;
        if (listen + 1 < arguments.size())
            switches.address = arguments[listen + 1].text;
    }
    if (tokenFile) {
        switches.hasTokenFile = true;
        if (tokenFile + 1 < arguments.size())
            switches.tokenFile = arguments[tokenFile + 1].text;
    }
    return switches;
}

std::string StripSwitches(const std::string &commandLine)
{
    const std::vector<S_Argument> arguments = SplitArguments(commandLine);
    std::string stripped;
    size_t copied = 0;
    for (size_t i = 1; i < arguments.size(); ++i) {
        if (arguments[i].text != kListenSwitch && arguments[i].text != kTokenFileSwitch)
            continue;
        // The switch and its value go, with the space after them: what stood before joins what comes after.
        const size_t last = i + 1 < arguments.size() ? i + 1 : i;
        size_t end = arguments[last].end;
        while (end < commandLine.size() && IsSpace(commandLine[end]))
            ++end;
        stripped.append(commandLine, copied, arguments[i].begin - copied);
        copied = end;
        i = last;
    }
    stripped.append(commandLine, copied, std::string::npos);
    // (No space left at the end where a switch was the last argument. One that was there before is kept: " -cmd "
    // is looked for with it.)
    if (copied == commandLine.size() && copied != 0)
        stripped.erase(stripped.find_last_not_of(" \t") + 1);
    return stripped;
}

bool ParseAddress(const std::string &text, std::string *ip, int *port)
{
    const size_t colon = text.rfind(':');
    if (colon == std::string::npos || colon == 0 || colon + 1 == text.size())
        return false;
    // The address: four numbers of 0 to 255, three points.
    const std::string address(text, 0, colon);
    int parts = 0;
    for (size_t at = 0; at <= address.size(); ++parts) {
        size_t end = address.find('.', at);
        if (end == std::string::npos)
            end = address.size();
        if (end == at || end - at > 3)
            return false;
        int value = 0;
        for (size_t i = at; i < end; ++i) {
            if (address[i] < '0' || address[i] > '9')
                return false;
            value = value * 10 + (address[i] - '0');
        }
        if (value > 255)
            return false;
        at = end + 1;
    }
    if (parts != 4)
        return false;
    const std::string number(text, colon + 1);
    if (number.size() > 5 || number.find_first_not_of("0123456789") != std::string::npos)
        return false;
    const int value = std::atoi(number.c_str());
    if (value < 1 || value > 65535)
        return false;
    *ip = address;
    *port = value;
    return true;
}

}  // namespace rpc

#endif  // HD2_DEDICATED
