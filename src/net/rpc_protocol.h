// The dedicated server's management protocol, version 1: JSON-RPC 2.0, one JSON value per line, by which a manager
// (hd2sm) asks for the status and the players, runs commands and is told what happens. The contract is hd2sm's
// docs/10-management-protocol.md; its sections are quoted here as "§n". Not the original server's: the port's own,
// built only with HD2_DEDICATED.
//
// This file is the protocol alone: what a request line is answered with, for a server it reaches through rpc::Host.
// No sockets (net/rpc_listener.h) and nothing of the game (net/rpc_game.cpp), so it is tested on its own
// (_re/tools/test_rpc.py).
#pragma once

#ifdef HD2_DEDICATED

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "common/json.h"

namespace rpc {

constexpr int kProtocol = 1;
// A line (one message) is at most this many bytes, its end included (§1).
constexpr size_t kMaxLine = 65536;
// A connection that has not said hello within this is closed (§3; ms).
constexpr uint32_t kHelloDeadline = 10000;
// After this many wrong tokens in a row a refusal waits kFailureDelay ms (§3: "may delay its answer").
constexpr int kFreeFailures = 3;
constexpr uint32_t kFailureDelay = 2000;

// The command line's switches (§2).
constexpr char kListenSwitch[] = "-rpc";
constexpr char kTokenFileSwitch[] = "-rpctokenfile";

// The error codes (§5).
enum : int {
    kParseError = -32700,
    kInvalidRequest = -32600,
    kUnknownMethod = -32601,
    kBadParams = -32602,
    kInternalError = -32603,
    kUnauthorized = -32001,
    kUnsupportedProtocol = -32002,
    kHelloRequired = -32003,
    kNoSuchPlayer = -32010,
    kNotHosting = -32011,
    kRefused = -32012,
    kUnknownSetting = -32013,
    kInvalidValue = -32014,
};

// How a command ended: code 0 is done, else one of the codes above and a text for a log or an admin.
struct Failure {
    int code = 0;
    std::string message;
    bool Ok() const { return code == 0; }
};
inline Failure Done() { return Failure(); }
inline Failure Fail(int code, std::string message) { return Failure{code, std::move(message)}; }

// §4's Player. Texts are UTF-8.
struct Player {
    std::string name;
    int slot = -1;                  // (-1: not told)
    std::string address;            // an IP address alone (empty: not told)
    bool inGame = true;
    int team = 2;
    int score = 0;
    int deaths = 0;
    int ping = 0;
};

struct Team {
    std::string name;
    int score = 0;
};

// §4's Status: the UDP status query's fields, and `hosting`.
struct Status {
    bool hosting = false;
    std::string hostname;
    std::string version;
    std::string map;
    std::string gameType;
    std::string gameMode;
    int numPlayers = 0;
    int maxPlayers = 0;
    bool dedicated = true;
    bool password = false;
    std::string voiceChat;
    bool expansion = true;
    std::vector<Player> players;
    std::vector<Team> teams;
};

json::Value ToJson(const Player &player);
json::Value ToJson(const std::vector<Team> &teams);
json::Value ToJson(const Status &status);

// The server the protocol manages. Every call comes on the thread that calls Server::Handle.
class Host {
public:
    virtual ~Host() = default;

    // hello's `server`, `game`, `game_port` (0: not known) and `capabilities`; the events it raises.
    virtual std::string ServerName() = 0;
    virtual std::string GameName() = 0;
    virtual int GamePort() = 0;
    virtual std::vector<std::string> Capabilities() = 0;
    virtual std::vector<std::string> Events() = 0;
    // A line for the server's own log (its console).
    virtual void Log(const std::string &line) = 0;

    // A session is running: the commands that need one are refused with -32011 otherwise.
    virtual bool Hosting() = 0;
    virtual Status GetStatus() = 0;
    virtual std::vector<Player> GetPlayers() = 0;
    // The player in `slot` (one of GetPlayers') kicked; `reason` is the manager's own text, if any.
    virtual Failure Kick(const Player &player, const std::string &reason) = 0;
    // One chat line from the admin, to everyone (already split and wrapped).
    virtual Failure Say(const std::string &line) = 0;
    // The longest chat line the game carries: characters, and bytes of UTF-8.
    virtual size_t ChatLineLength() = 0;
    // The next map of the rotation (`map` null), or the named one.
    virtual Failure NextMap(const std::string *map) = 0;
    virtual Failure RestartRound() = 0;
    // The server ends, as its `quit` command does. Called once the answer is on its way.
    virtual void Quit() = 0;
    virtual Failure SetSetting(const std::string &name, const json::Value &value) = 0;
    virtual Failure AddMap(const std::string &map) = 0;
    virtual Failure RemoveMap(const std::string &map) = 0;
    // A console line run; `output`: what it printed.
    virtual Failure Exec(const std::string &line, std::vector<std::string> *output) = 0;
};

// One connection's state.
struct Session {
    bool greeted = false;               // hello succeeded
    std::set<std::string> events;       // the events it subscribed to
    std::string peer;                   // where it comes from, for the log
};

// What to do with a request line.
struct Reply {
    std::string line;                   // the answer, without its line end (empty: none: a notification, a blank line)
    bool close = false;                 // close the connection once the answer is out
    bool quit = false;                  // then call Host::Quit
    uint32_t delay = 0;                 // hold the answer back this long (ms), reading nothing more meanwhile
};

class Server {
public:
    explicit Server(Host &host) : m_host(host) {}

    // The tokens (§2): the token file's and the `rpctoken` variable's. One that is no token (IsToken) counts as none.
    void SetFileToken(const std::string &token) { m_fileToken = IsToken(token) ? token : std::string(); }
    void SetConfigToken(const std::string &token) { m_configToken = IsToken(token) ? token : std::string(); }
    bool HasToken() const { return !m_fileToken.empty() || !m_configToken.empty(); }
    bool HasConfigToken() const { return !m_configToken.empty(); }

    // A line received (without its line end; a '\r' at its end is dropped): the answer.
    Reply Handle(Session &session, const char *line, size_t length);
    // The notification of event `name` (one of Host::Events), as a line without its end.
    static std::string EventLine(const std::string &name, const json::Value &params);

    // A token: 16 to 128 printable ASCII characters without spaces (§2).
    static bool IsToken(const std::string &text);

private:
    bool Accepts(const std::string &token) const;
    Failure Hello(Session &session, const json::Value &params, json::Value *result, json::Value *errorData, Reply *reply);
    Failure Call(Session &session, const std::string &method, const json::Value &params, json::Value *result, Reply *reply);
    Failure Kick(const json::Value &params);
    Failure Say(const json::Value &params);
    Failure Subscribe(Session &session, const json::Value &params, bool add, json::Value *result);

    Host &m_host;
    std::string m_fileToken;
    std::string m_configToken;
    int m_failures = 0;                 // wrong tokens in a row
};

// Whether two texts are the same, in a time that depends only on their lengths' larger (a token's comparison).
bool SameText(const std::string &a, const std::string &b);

// A token file's token: its first line (a line end and a UTF-8 byte order mark dropped); empty when the file cannot be
// read or holds no token.
std::string ReadTokenFile(const char *path);

// `text` as chat lines: a new one at each '\n', each wrapped (at a space where it can) to `maxChars` characters and
// `maxBytes` bytes of UTF-8; control characters become spaces, blank lines are left out.
std::vector<std::string> WrapChat(const std::string &text, size_t maxChars, size_t maxBytes);

// ---- the command line (§2) ---------------------------------------------------------------------------------------

struct Switches {
    bool listen = false;                // "-rpc" is there
    std::string address;                // its value ("" when it has none)
    bool hasTokenFile = false;          // "-rpctokenfile" is there
    std::string tokenFile;
};

// The switches of a command line. A switch is a whole argument, exactly "-rpc" or "-rpctokenfile" (so not one found
// inside another word, as the original's strstr would), followed by its value; the first of each counts. Arguments
// are split at white space, '"' quoting; the program's name (the first) is passed over.
Switches FindSwitches(const std::string &commandLine);
// The command line without those switches and their values: what the original's own lookups (" -cmd ", " -c",
// "-window", "-autorestart") and the console command after "-cmd" are given, so that a value is never taken for
// one of them and the console never reads the switches as commands.
std::string StripSwitches(const std::string &commandLine);
// "<ip>:<port>" taken apart (an IPv4 address in dotted form; a port from 1 to 65535).
bool ParseAddress(const std::string &text, std::string *ip, int *port);

}  // namespace rpc

#endif  // HD2_DEDICATED
