// Unit test of the dedicated server's management protocol: the JSON reader and writer (src/common/json.h), the
// protocol over a server that is not the game (src/net/rpc_protocol.h: rpc::Host) and its TCP side over the loopback
// (src/net/rpc_listener.h). Built and run by test_rpc.py; exit code 0 = passed. argv[1] is a scratch folder.
//
// Not covered here: the game's own side of it (src/net/rpc_game.cpp), which needs the game.
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#include "common/win_shim.h"
#include "net/sockets.h"

#include "common/json.h"
#include "net/rpc_listener.h"
#include "net/rpc_protocol.h"

#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#if !defined(_WIN32)
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#endif

namespace {

int g_failures = 0;
int g_checks = 0;

void Check(bool ok, const char *what, const std::string &detail = std::string())
{
    ++g_checks;
    if (!ok) {
        ++g_failures;
        std::printf("FAILED: %s %s\n", what, detail.c_str());
    }
}

void CheckEqual(const std::string &got, const std::string &expected, const char *what)
{
    Check(got == expected, what, "got \"" + got + "\", expected \"" + expected + "\"");
}

void CheckEqual(long long got, long long expected, const char *what)
{
    Check(got == expected, what, "got " + std::to_string(got) + ", expected " + std::to_string(expected));
}

// ---- JSON ----------------------------------------------------------------------------------------------------------

// The text read and written again ("<error>" when it does not read).
std::string Round(const std::string &text)
{
    json::Value value;
    return json::Parse(text, &value) ? json::Write(value) : "<error>";
}

bool Reads(const std::string &text)
{
    json::Value value;
    std::string error;
    const bool ok = json::Parse(text, &value, &error);
    Check(ok || !error.empty(), "a refusal says why", text);
    return ok;
}

void TestJson()
{
    // What reads.
    CheckEqual(Round("null"), "null", "null");
    CheckEqual(Round(" true "), "true", "true");
    CheckEqual(Round("\tfalse\r\n"), "false", "false");
    CheckEqual(Round("0"), "0", "0");
    CheckEqual(Round("-0"), "0", "-0");
    CheckEqual(Round("123"), "123", "a whole number");
    CheckEqual(Round("-9223372036854775808"), "-9223372036854775808", "the least 64-bit number");
    CheckEqual(Round("9223372036854775807"), "9223372036854775807", "the largest 64-bit number");
    CheckEqual(Round("1.5"), "1.5", "a fraction");
    CheckEqual(Round("1e3"), "1000.0", "an exponent is a double");
    CheckEqual(Round("2.0"), "2.0", "a double stays one");
    CheckEqual(Round("-12.25E-1"), "-1.2250000000000001", "a negative exponent");
    CheckEqual(Round("\"\""), "\"\"", "an empty string");
    CheckEqual(Round("\"a\\\"b\\\\c\\/d\""), "\"a\\\"b\\\\c/d\"", "escapes");
    CheckEqual(Round("\"\\b\\f\\n\\r\\t\""), "\"\\u0008\\u000c\\n\\r\\t\"", "control escapes");
    CheckEqual(Round("\"\\u0041\\u00e9\\u20AC\""), "\"A\xC3\xA9\xE2\x82\xAC\"", "\\u escapes become UTF-8");
    CheckEqual(Round("\"\\ud83d\\ude00\""), "\"\xF0\x9F\x98\x80\"", "a surrogate pair");
    CheckEqual(Round("\"\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80\""), "\"\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80\"", "UTF-8 as it is");
    CheckEqual(Round("[]"), "[]", "an empty array");
    CheckEqual(Round("{}"), "{}", "an empty object");
    CheckEqual(Round(" [ 1 , \"a\" , [ ] , { } , null ] "), "[1,\"a\",[],{},null]", "an array");
    CheckEqual(Round("{ \"b\" : 1 , \"a\" : { \"c\" : [ true ] } }"), "{\"b\":1,\"a\":{\"c\":[true]}}", "an object keeps its order");
    CheckEqual(Round("{\"a\":1,\"b\":2,\"a\":3}"), "{\"a\":3,\"b\":2}", "a name given twice: the last value");

    json::Value value;
    Check(json::Parse("{\"id\":7,\"x\":1.0,\"s\":\"t\",\"n\":null}", &value) && value.IsObject(), "an object reads");
    Check(value.Find("id") && value.Find("id")->IsInteger() && value.Find("id")->AsInteger() == 7, "a whole number is an integer");
    Check(value.Find("x") && !value.Find("x")->IsInteger() && value.Find("x")->IsNumber(), "1.0 is a number, not an integer");
    Check(value.Find("s") && value.Find("s")->IsString() && value.Find("s")->AsString() == "t", "a string member");
    Check(value.Find("n") && value.Find("n")->IsNull(), "a null member is there");
    Check(value.Find("none") == nullptr, "no such member");
    Check(json::Parse("18446744073709551616", &value) && !value.IsInteger() && value.IsNumber(), "a whole number over 64 bits is a double");

    // What does not.
    const char *const bad[] = {
        "", " ", "nul", "True", "tru", "01", "1.", ".5", "-", "+1", "1e", "1e+", "0x10", "1 2", "1e999", "NaN", "Infinity",
        "\"", "\"abc", "\"a\nb\"", "\"\\x\"", "\"\\u12\"", "\"\\u12G4\"", "\"\\ud83d\"", "\"\\ud83d\\u0041\"", "\"\\ude00\"",
        "'a'", "[", "[1", "[1,", "[1,]", "[,1]", "[1 2]", "]", "{", "{\"a\"", "{\"a\":", "{\"a\":1", "{\"a\":1,}", "{a:1}",
        "{1:2}", "{\"a\" 1}", "{\"a\":1 \"b\":2}", "}", "null null", "[] x", "\"\xFF\"", "\"\xC3\"", "\"\xC0\xAF\"",
        "\"\xED\xA0\x80\"", "\"\xF4\x90\x80\x80\"", "\"\xE2\x82\"",
    };
    for (const char *text : bad)
        Check(!Reads(text), "this is not JSON:", text);
    Check(!Reads(std::string("\"a\0b\"", 5)), "a NUL in a string is refused");

    // The nesting's limit.
    const auto nested = [](int depth) { return std::string(static_cast<size_t>(depth), '[') + std::string(static_cast<size_t>(depth), ']'); };
    Check(Reads(nested(json::kMaxDepth)), "nesting up to the limit reads");
    Check(!Reads(nested(json::kMaxDepth + 1)), "nesting over the limit is refused");
    Check(!Reads(std::string(100000, '[')), "a flood of brackets is refused, not followed");
    Check(!Reads(std::string(100000, '{')), "a flood of braces is refused");

    // What is written.
    json::Value object = json::Value::Object();
    object.Set("text", "a\"b\\c\n\x01\x7F");
    object.Set("int", -5);
    object.Set("unsigned", 4000000000u);
    object.Set("double", 0.1);
    object.Set("whole", 3.0);
    object.Set("flag", true);
    object.Set("none", json::Value());
    json::Value &list = object.Set("list", json::Value::Array());
    list.Push(1);
    list.Push(std::string("two"));
    CheckEqual(json::Write(object),
               "{\"text\":\"a\\\"b\\\\c\\n\\u0001\\u007f\",\"int\":-5,\"unsigned\":4000000000,\"double\":0.10000000000000001,"
               "\"whole\":3.0,\"flag\":true,\"none\":null,\"list\":[1,\"two\"]}",
               "an object written");
    object.Set("int", 6);
    Check(object.Members().size() == 8 && object.Find("int")->AsInteger() == 6, "a member set again is replaced");
    // (Text that is not UTF-8, as a player's name in another code page: written as U+FFFD, the line stays JSON.)
    CheckEqual(json::Write(json::Value(std::string("a\xFF\xC3z\xE2\x82"))), "\"a\\ufffd\\ufffdz\\ufffd\\ufffd\"", "bytes that are not UTF-8");
    Check(Reads(json::Write(json::Value(std::string("a\xFF\xC3z\xE2\x82")))), "... and what was written reads");
    CheckEqual(json::Write(json::Value(std::numeric_limits<double>::infinity())), "null", "infinity has no JSON");
    std::string all;
    for (int c = 1; c < 256; ++c)
        all += static_cast<char>(c);
    const std::string written = json::Write(json::Value(all));
    Check(written.find('\n') == std::string::npos && written.find('\r') == std::string::npos, "a written text is one line");
    Check(json::IsUtf8(written.data(), written.size()), "a written text is UTF-8");
    Check(Reads(written), "any bytes written read back");

    Check(json::IsUtf8("", 0) && json::IsUtf8("abc", 3) && json::IsUtf8("\xC3\xA9", 2), "IsUtf8 accepts UTF-8");
    Check(!json::IsUtf8("\xC3", 1) && !json::IsUtf8("\xA9", 1) && !json::IsUtf8("\xC0\x80", 2) && !json::IsUtf8("\xED\xA0\x80", 3),
          "IsUtf8 refuses what is not");
}

// ---- a server that is not the game ---------------------------------------------------------------------------------

const char kToken[] = "0123456789abcdef0123456789abcdef";
const char kOtherToken[] = "ZYXWVUTSRQPONMLK";

class FakeHost : public rpc::Host {
public:
    bool hosting = true;
    std::vector<rpc::Player> players;
    std::vector<std::string> log;
    std::vector<std::string> calls;      // what the protocol asked of the server, in order
    int quits = 0;
    int gamePort = 11004;

    FakeHost()
    {
        rpc::Player player;
        player.name = "Alice";
        player.slot = 0;
        player.address = "10.0.0.1";
        player.team = 0;
        player.score = 5;
        player.deaths = 2;
        player.ping = 40;
        players.push_back(player);
        player.name = "Bob";
        player.slot = 3;
        player.address = "10.0.0.2";
        player.inGame = false;
        player.team = 1;
        players.push_back(player);
        player.name = "Alice";               // a second of that name
        player.slot = 5;
        player.address = "10.0.0.3";
        players.push_back(player);
    }

    std::string ServerName() override { return "TestServer 1.0"; }
    std::string GameName() override { return "sabresquadron"; }
    int GamePort() override { return gamePort; }
    std::vector<std::string> Capabilities() override { return {"events", "chat", "slots", "addresses"}; }
    std::vector<std::string> Events() override { return {"player_joined", "player_left", "chat", "map_changed"}; }
    void Log(const std::string &line) override { log.push_back(line); }
    bool Hosting() override { return hosting; }
    rpc::Status GetStatus() override
    {
        rpc::Status status;
        status.hosting = hosting;
        status.hostname = "A \"test\" server";
        status.version = "1.12";
        status.map = "Normandy1";
        status.gameType = "Objectives";
        status.gameMode = "openplaying";
        status.numPlayers = static_cast<int>(players.size());
        status.maxPlayers = 32;
        status.password = true;
        status.voiceChat = "none";
        status.players = players;
        status.teams = {{"axis", 1}, {"allied", 2}};
        return status;
    }
    std::vector<rpc::Player> GetPlayers() override { return players; }
    rpc::Failure Kick(const rpc::Player &player, const std::string &reason) override
    {
        calls.push_back("kick " + std::to_string(player.slot) + " " + player.name + " [" + reason + "]");
        return rpc::Done();
    }
    rpc::Failure Say(const std::string &line) override
    {
        calls.push_back("say " + line);
        return rpc::Done();
    }
    size_t ChatLineLength() override { return 20; }
    rpc::Failure NextMap(const std::string *map) override
    {
        if (map && *map == "Nowhere")
            return rpc::Fail(rpc::kRefused, "no such map");
        calls.push_back(map ? "map " + *map : "nextmap");
        return rpc::Done();
    }
    rpc::Failure RestartRound() override
    {
        calls.push_back("restart");
        return rpc::Done();
    }
    void Quit() override { ++quits; }
    rpc::Failure SetSetting(const std::string &name, const json::Value &value) override
    {
        if (name != "maxplayers" && name != "password")
            return rpc::Fail(rpc::kUnknownSetting, "no setting named " + name);
        if (name == "maxplayers" && (!value.IsInteger() || value.AsInteger() < 1 || value.AsInteger() > 32))
            return rpc::Fail(rpc::kInvalidValue, "maxplayers is 1 to 32");
        calls.push_back("set " + name + " " + json::Write(value));
        return rpc::Done();
    }
    rpc::Failure AddMap(const std::string &map) override
    {
        calls.push_back("addmap " + map);
        return rpc::Done();
    }
    rpc::Failure RemoveMap(const std::string &map) override
    {
        calls.push_back("removemap " + map);
        return rpc::Done();
    }
    rpc::Failure Exec(const std::string &line, std::vector<std::string> *output) override
    {
        calls.push_back("exec " + line);
        output->push_back("> " + line);
        output->push_back("done");
        return rpc::Done();
    }

    std::string TakeCalls()
    {
        std::string all;
        for (const std::string &call : calls)
            all += call + ";";
        calls.clear();
        return all;
    }
};

std::string Ask(rpc::Server &server, rpc::Session &session, const std::string &line, rpc::Reply *whole = nullptr)
{
    const rpc::Reply reply = server.Handle(session, line.data(), line.size());
    if (whole)
        *whole = reply;
    return reply.line;
}

std::string Request(int id, const char *method, const std::string &params = std::string())
{
    std::string line = "{\"jsonrpc\":\"2.0\",\"id\":" + std::to_string(id) + ",\"method\":\"" + method + "\"";
    if (!params.empty())
        line += ",\"params\":" + params;
    return line + "}";
}

std::string Hello(const char *token, int protocol = 1)
{
    return Request(1, "hello", "{\"protocol\":" + std::to_string(protocol) + ",\"token\":\"" + token + "\",\"client\":\"test 1.0\"}");
}

std::string Result(int id, const std::string &result)
{
    return "{\"jsonrpc\":\"2.0\",\"id\":" + std::to_string(id) + ",\"result\":" + result + "}";
}

// The error code of an answer (0: it is none), its id checked.
int ErrorCode(const std::string &line, const char *id = nullptr)
{
    json::Value answer;
    if (!json::Parse(line, &answer) || !answer.IsObject())
        return 0;
    const json::Value *version = answer.Find("jsonrpc");
    Check(version && version->IsString() && version->AsString() == "2.0", "an answer says jsonrpc 2.0", line);
    Check(answer.Find("id") != nullptr, "an error has an id (null when it knows none)", line);
    if (id && answer.Find("id"))
        CheckEqual(json::Write(*answer.Find("id")), id, "an error's id");
    const json::Value *error = answer.Find("error");
    if (!error || !error->IsObject() || answer.Find("result"))
        return 0;
    const json::Value *code = error->Find("code");
    const json::Value *message = error->Find("message");
    Check(message && message->IsString() && !message->AsString().empty(), "an error has a message", line);
    return code && code->IsInteger() ? static_cast<int>(code->AsInteger()) : 0;
}

const char kPlayersJson[] =
    "[{\"name\":\"Alice\",\"slot\":0,\"address\":\"10.0.0.1\",\"in_game\":true,\"team\":0,\"score\":5,\"deaths\":2,\"ping\":40},"
    "{\"name\":\"Bob\",\"slot\":3,\"address\":\"10.0.0.2\",\"in_game\":false,\"team\":1,\"score\":5,\"deaths\":2,\"ping\":40},"
    "{\"name\":\"Alice\",\"slot\":5,\"address\":\"10.0.0.3\",\"in_game\":false,\"team\":1,\"score\":5,\"deaths\":2,\"ping\":40}]";

void TestHello()
{
    FakeHost host;
    rpc::Server server(host);
    Check(!server.HasToken(), "no token at first");
    server.SetFileToken("short");
    Check(!server.HasToken(), "a short token is none");
    server.SetFileToken(kToken);
    Check(server.HasToken() && !server.HasConfigToken(), "the file's token");

    rpc::Session session;
    session.peer = "127.0.0.1:5";
    rpc::Reply reply;

    // Nothing but hello before hello (§3).
    CheckEqual(ErrorCode(Ask(server, session, Request(4, "ping")), "4"), rpc::kHelloRequired, "ping before hello");
    CheckEqual(ErrorCode(Ask(server, session, Request(5, "status.get")), "5"), rpc::kHelloRequired, "status.get before hello");
    CheckEqual(ErrorCode(Ask(server, session, Request(6, "server.quit"), &reply), "6"), rpc::kHelloRequired, "server.quit before hello");
    Check(!reply.quit && !reply.close, "... and the server does not quit");
    CheckEqual(ErrorCode(Ask(server, session, Request(7, "no.such")), "7"), rpc::kHelloRequired, "an unknown method before hello tells nothing");
    Check(host.calls.empty(), "nothing reached the server");

    // A wrong token: refused, the connection closed.
    CheckEqual(ErrorCode(Ask(server, session, Hello("0123456789abcdef0123456789abcdeX"), &reply), "1"), rpc::kUnauthorized, "a wrong token");
    Check(reply.close && !session.greeted && reply.delay == 0, "... closes the connection");
    Check(host.log.size() == 1 && host.log[0] == "RPC: wrong token from 127.0.0.1:5", "... and is logged, without the token");
    CheckEqual(ErrorCode(Ask(server, session, Hello(""), &reply)), rpc::kUnauthorized, "an empty token");
    CheckEqual(ErrorCode(Ask(server, session, Hello("0123456789abcdef"), &reply)), rpc::kUnauthorized, "a token's beginning");
    Check(reply.delay == 0, "three wrong tokens are answered at once");
    CheckEqual(ErrorCode(Ask(server, session, Hello("0123456789abcdef0123456789abcdef0"), &reply)), rpc::kUnauthorized, "a longer token");
    Check(reply.delay == rpc::kFailureDelay && reply.close, "the fourth in a row waits");
    // (A wrong token with a wrong protocol too: the token's refusal, nothing about the protocol.)
    CheckEqual(ErrorCode(Ask(server, session, Hello(kOtherToken, 0), &reply)), rpc::kUnauthorized, "a wrong token says nothing else");

    // What hello must carry.
    CheckEqual(ErrorCode(Ask(server, session, Request(1, "hello"))), rpc::kBadParams, "hello without params");
    CheckEqual(ErrorCode(Ask(server, session, Request(1, "hello", "{\"protocol\":1}"))), rpc::kBadParams, "hello without a token");
    CheckEqual(ErrorCode(Ask(server, session, Request(1, "hello", std::string("{\"token\":\"") + kToken + "\"}"))), rpc::kBadParams,
               "hello without a protocol");
    CheckEqual(ErrorCode(Ask(server, session, Request(1, "hello", std::string("{\"protocol\":\"1\",\"token\":\"") + kToken + "\"}"))),
               rpc::kBadParams, "a protocol that is no number");
    CheckEqual(ErrorCode(Ask(server, session, Request(1, "hello", "{\"protocol\":1,\"token\":5}"))), rpc::kBadParams, "a token that is no string");
    Check(!session.greeted, "none of those greets");

    // A protocol this server has no version for (§3): the range it speaks.
    std::string line = Ask(server, session, Hello(kToken, 0), &reply);
    CheckEqual(ErrorCode(line), rpc::kUnsupportedProtocol, "protocol 0");
    Check(line.find("\"data\":{\"min\":1,\"max\":1}") != std::string::npos, "... with the range", line);
    Check(!session.greeted && !reply.close, "... and the connection stays, not greeted");

    // The right token.
    host.log.clear();
    CheckEqual(Ask(server, session, Hello(kToken), &reply),
               Result(1, "{\"protocol\":1,\"server\":\"TestServer 1.0\",\"game\":\"sabresquadron\","
                         "\"capabilities\":[\"events\",\"chat\",\"slots\",\"addresses\"],\"game_port\":11004}"),
               "hello");
    Check(session.greeted && !reply.close && reply.delay == 0, "hello greets");
    Check(host.log.size() == 1 && host.log[0] == "RPC: test 1.0 connected from 127.0.0.1:5", "... and is logged", host.log.empty() ? "" : host.log[0]);
    // A newer client: the highest version both speak (§3).
    rpc::Session newer;
    line = Ask(server, newer, Hello(kToken, 7));
    Check(line.find("\"result\":{\"protocol\":1,") != std::string::npos && newer.greeted, "a newer client is answered with protocol 1", line);
    // The failures' count starts again after a success.
    rpc::Session guesser;
    for (int i = 0; i < rpc::kFreeFailures; ++i) {
        Ask(server, guesser, Hello(kOtherToken), &reply);
        Check(reply.delay == 0 && reply.close, "a wrong token after a right one is answered at once");
    }

    // Both tokens (§2): either is accepted.
    server.SetConfigToken(kOtherToken);
    Check(server.HasConfigToken(), "the config's token");
    rpc::Session second, third;
    Check(ErrorCode(Ask(server, second, Hello(kOtherToken))) == 0 && second.greeted, "the config's token is accepted");
    Check(ErrorCode(Ask(server, third, Hello(kToken))) == 0 && third.greeted, "the file's token still is");
    server.SetFileToken("");
    rpc::Session fourth;
    CheckEqual(ErrorCode(Ask(server, fourth, Hello(kToken))), rpc::kUnauthorized, "a token taken away is refused");
    // No game port known: the member is left out.
    host.gamePort = 0;
    rpc::Session fifth;
    Check(Ask(server, fifth, Hello(kOtherToken)).find("game_port") == std::string::npos, "no game port, no member");

    // No token at all: nothing is accepted, the empty one neither.
    FakeHost bare;
    rpc::Server open(bare);
    rpc::Session nobody;
    CheckEqual(ErrorCode(Ask(open, nobody, Hello(""))), rpc::kUnauthorized, "without a token nothing is accepted");
}

void TestRequests()
{
    FakeHost host;
    rpc::Server server(host);
    server.SetFileToken(kToken);
    rpc::Session session;
    rpc::Reply reply;
    Ask(server, session, Hello(kToken));
    Check(session.greeted, "greeted");

    // The envelope (§1, §5).
    CheckEqual(ErrorCode(Ask(server, session, "{nonsense"), "null"), rpc::kParseError, "not JSON");
    CheckEqual(ErrorCode(Ask(server, session, "\xFF\xFE"), "null"), rpc::kParseError, "not UTF-8");
    CheckEqual(ErrorCode(Ask(server, session, "[" + Request(1, "ping") + "]"), "null"), rpc::kInvalidRequest, "a batch");
    CheckEqual(ErrorCode(Ask(server, session, "[]"), "null"), rpc::kInvalidRequest, "an empty batch");
    CheckEqual(ErrorCode(Ask(server, session, "5"), "null"), rpc::kInvalidRequest, "a number");
    CheckEqual(ErrorCode(Ask(server, session, "{\"id\":1,\"method\":\"ping\"}"), "1"), rpc::kInvalidRequest, "no jsonrpc");
    CheckEqual(ErrorCode(Ask(server, session, "{\"jsonrpc\":\"1.0\",\"id\":1,\"method\":\"ping\"}"), "1"), rpc::kInvalidRequest, "jsonrpc 1.0");
    CheckEqual(ErrorCode(Ask(server, session, "{\"jsonrpc\":\"2.0\",\"id\":1}"), "1"), rpc::kInvalidRequest, "no method");
    CheckEqual(ErrorCode(Ask(server, session, "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":5}"), "1"), rpc::kInvalidRequest, "a method that is no string");
    CheckEqual(ErrorCode(Ask(server, session, "{\"jsonrpc\":\"2.0\",\"id\":[1],\"method\":\"ping\"}"), "null"), rpc::kInvalidRequest, "an id that is an array");
    CheckEqual(ErrorCode(Ask(server, session, "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\",\"params\":[1]}"), "1"), rpc::kBadParams, "params that are an array");
    CheckEqual(ErrorCode(Ask(server, session, Request(9, "no.such"), &reply), "9"), rpc::kUnknownMethod, "an unknown method");
    Check(!reply.close, "an error keeps the connection");
    // The id comes back as it was sent.
    CheckEqual(Ask(server, session, "{\"jsonrpc\":\"2.0\",\"id\":\"abc\",\"method\":\"ping\"}"), "{\"jsonrpc\":\"2.0\",\"id\":\"abc\",\"result\":{}}", "a string id");
    CheckEqual(Ask(server, session, "{\"jsonrpc\":\"2.0\",\"id\":9007199254740993,\"method\":\"ping\"}"),
               "{\"jsonrpc\":\"2.0\",\"id\":9007199254740993,\"result\":{}}", "a large id");
    CheckEqual(Ask(server, session, "{\"jsonrpc\":\"2.0\",\"id\":null,\"method\":\"ping\"}"), "{\"jsonrpc\":\"2.0\",\"id\":null,\"result\":{}}", "a null id");
    CheckEqual(Ask(server, session, Request(2, "ping") + "\r"), Result(2, "{}"), "a line ending in CR LF");
    CheckEqual(Ask(server, session, "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"ping\",\"params\":null}"), Result(3, "{}"), "null params");
    CheckEqual(Ask(server, session, Request(3, "ping", "{\"more\":1}")), Result(3, "{}"), "members it does not know are passed over");
    // No answer: blank lines, and notifications (which are not run).
    CheckEqual(Ask(server, session, ""), "", "an empty line");
    CheckEqual(Ask(server, session, " \t\r"), "", "a blank line");
    CheckEqual(Ask(server, session, "{\"jsonrpc\":\"2.0\",\"method\":\"server.quit\"}", &reply), "", "a notification is not answered");
    Check(!reply.quit && host.quits == 0, "... and not run");
    CheckEqual(Ask(server, session, "{\"jsonrpc\":\"2.0\",\"method\":\"map.next\"}"), "", "another notification");
    Check(host.calls.empty(), "nothing reached the server so far");

    // status.get, players.list.
    CheckEqual(Ask(server, session, Request(10, "status.get")),
               Result(10, std::string("{\"hosting\":true,\"hostname\":\"A \\\"test\\\" server\",\"version\":\"1.12\",\"map\":\"Normandy1\","
                                      "\"game_type\":\"Objectives\",\"game_mode\":\"openplaying\",\"num_players\":3,\"max_players\":32,"
                                      "\"dedicated\":true,\"password\":true,\"voice_chat\":\"none\",\"expansion\":true,\"players\":") +
                              kPlayersJson + ",\"teams\":[{\"name\":\"axis\",\"score\":1},{\"name\":\"allied\",\"score\":2}]}"),
               "status.get");
    CheckEqual(Ask(server, session, Request(11, "players.list")), Result(11, std::string("{\"players\":") + kPlayersJson + "}"), "players.list");
    // A player with nothing told of its slot and address: the members are left out.
    rpc::Player plain;
    plain.name = "x";
    plain.ping = -1;
    CheckEqual(json::Write(rpc::ToJson(plain)), "{\"name\":\"x\",\"in_game\":true,\"team\":2,\"score\":0,\"deaths\":0,\"ping\":0}", "a player without slot and address");

    // players.kick: the slot if its name matches, else the first of that name (§4).
    CheckEqual(Ask(server, session, Request(20, "players.kick", "{\"name\":\"Alice\",\"slot\":5}")), Result(20, "{}"), "kick by slot and name");
    CheckEqual(host.TakeCalls(), "kick 5 Alice [];", "... kicks that slot");
    CheckEqual(Ask(server, session, Request(20, "players.kick", "{\"name\":\"Alice\"}")), Result(20, "{}"), "kick by name");
    CheckEqual(host.TakeCalls(), "kick 0 Alice [];", "... kicks the first of that name");
    CheckEqual(Ask(server, session, Request(20, "players.kick", "{\"name\":\"Bob\",\"slot\":0,\"reason\":\"team killing\"}")), Result(20, "{}"), "kick with a slot that is another's");
    CheckEqual(host.TakeCalls(), "kick 3 Bob [team killing];", "... goes by the name");
    CheckEqual(Ask(server, session, Request(20, "players.kick", "{\"name\":\"Bob\",\"slot\":null,\"reason\":null}")), Result(20, "{}"), "kick with nulls");
    CheckEqual(host.TakeCalls(), "kick 3 Bob [];", "... as without them");
    CheckEqual(ErrorCode(Ask(server, session, Request(21, "players.kick", "{\"name\":\"Carol\",\"slot\":0}")), "21"), rpc::kNoSuchPlayer, "kick of nobody");
    CheckEqual(ErrorCode(Ask(server, session, Request(21, "players.kick", "{\"name\":\"alice\"}"))), rpc::kNoSuchPlayer, "names are compared exactly");
    CheckEqual(ErrorCode(Ask(server, session, Request(21, "players.kick", "{\"slot\":0}"))), rpc::kBadParams, "kick without a name");
    CheckEqual(ErrorCode(Ask(server, session, Request(21, "players.kick", "{\"name\":\"Bob\",\"slot\":\"3\"}"))), rpc::kBadParams, "kick with a slot that is a string");
    CheckEqual(ErrorCode(Ask(server, session, Request(21, "players.kick", "{\"name\":\"Bob\",\"slot\":1.5}"))), rpc::kBadParams, "kick with half a slot");
    CheckEqual(ErrorCode(Ask(server, session, Request(21, "players.kick", "{\"name\":\"Bob\",\"reason\":5}"))), rpc::kBadParams, "kick with a reason that is a number");
    Check(host.calls.empty(), "none of those kicks");

    // chat.say: split at line ends, wrapped to the game's line (20 here).
    CheckEqual(Ask(server, session, Request(30, "chat.say", "{\"text\":\"hello there\"}")), Result(30, "{}"), "chat.say");
    CheckEqual(host.TakeCalls(), "say hello there;", "... says it");
    Ask(server, session, Request(30, "chat.say", "{\"text\":\"one\\n\\ntwo\\r\\nthe quick brown fox jumps over the lazy dog\"}"));
    CheckEqual(host.TakeCalls(), "say one;say two;say the quick brown fox;say jumps over the lazy;say dog;", "chat.say wraps");
    CheckEqual(Ask(server, session, Request(30, "chat.say", "{\"text\":\"\"}")), Result(30, "{}"), "chat.say of nothing");
    Check(host.calls.empty(), "... says nothing");
    CheckEqual(ErrorCode(Ask(server, session, Request(31, "chat.say"))), rpc::kBadParams, "chat.say without text");
    CheckEqual(ErrorCode(Ask(server, session, Request(31, "chat.say", "{\"text\":7}"))), rpc::kBadParams, "chat.say of a number");

    // map.next, round.restart.
    CheckEqual(Ask(server, session, Request(40, "map.next")), Result(40, "{}"), "map.next");
    CheckEqual(Ask(server, session, Request(40, "map.next", "{\"map\":\"Africa2\"}")), Result(40, "{}"), "map.next with a map");
    CheckEqual(Ask(server, session, Request(40, "round.restart")), Result(40, "{}"), "round.restart");
    CheckEqual(host.TakeCalls(), "nextmap;map Africa2;restart;", "... reach the server");
    CheckEqual(ErrorCode(Ask(server, session, Request(41, "map.next", "{\"map\":\"Nowhere\"}"))), rpc::kRefused, "the server's refusal is passed on");
    CheckEqual(ErrorCode(Ask(server, session, Request(41, "map.next", "{\"map\":3}"))), rpc::kBadParams, "a map that is a number");

    // settings.set.
    CheckEqual(Ask(server, session, Request(50, "settings.set", "{\"name\":\"maxplayers\",\"value\":16}")), Result(50, "{}"), "settings.set of a number");
    CheckEqual(Ask(server, session, Request(50, "settings.set", "{\"name\":\"password\",\"value\":\"secret\"}")), Result(50, "{}"), "settings.set of a string");
    CheckEqual(host.TakeCalls(), "set maxplayers 16;set password \"secret\";", "... reach the server");
    CheckEqual(ErrorCode(Ask(server, session, Request(51, "settings.set", "{\"name\":\"gravity\",\"value\":1}"))), rpc::kUnknownSetting, "an unknown setting");
    CheckEqual(ErrorCode(Ask(server, session, Request(51, "settings.set", "{\"name\":\"maxplayers\",\"value\":99}"))), rpc::kInvalidValue, "a value out of range");
    CheckEqual(ErrorCode(Ask(server, session, Request(51, "settings.set", "{\"name\":\"maxplayers\",\"value\":true}"))), rpc::kInvalidValue, "a value that is a boolean");
    CheckEqual(ErrorCode(Ask(server, session, Request(51, "settings.set", "{\"name\":\"maxplayers\",\"value\":[1]}"))), rpc::kInvalidValue, "a value that is an array");
    CheckEqual(ErrorCode(Ask(server, session, Request(51, "settings.set", "{\"name\":\"maxplayers\"}"))), rpc::kBadParams, "no value");
    CheckEqual(ErrorCode(Ask(server, session, Request(51, "settings.set", "{\"value\":1}"))), rpc::kBadParams, "no name");
    Check(host.calls.empty(), "none of those sets anything");

    // maps.add, maps.remove, console.exec.
    CheckEqual(Ask(server, session, Request(60, "maps.add", "{\"map\":\"Africa1\"}")), Result(60, "{}"), "maps.add");
    CheckEqual(Ask(server, session, Request(60, "maps.remove", "{\"map\":\"Africa1\"}")), Result(60, "{}"), "maps.remove");
    CheckEqual(host.TakeCalls(), "addmap Africa1;removemap Africa1;", "... reach the server");
    CheckEqual(ErrorCode(Ask(server, session, Request(61, "maps.add"))), rpc::kBadParams, "maps.add without a map");
    CheckEqual(Ask(server, session, Request(62, "console.exec", "{\"line\":\"listplayers\"}")), Result(62, "{\"output\":[\"> listplayers\",\"done\"]}"), "console.exec");
    CheckEqual(host.TakeCalls(), "exec listplayers;", "... runs the line");
    CheckEqual(ErrorCode(Ask(server, session, Request(63, "console.exec", "{\"line\":5}"))), rpc::kBadParams, "console.exec of a number");

    // events.subscribe / unsubscribe: the whole set comes back, in order; unknown names are left out.
    CheckEqual(Ask(server, session, Request(70, "events.subscribe", "{\"events\":[\"player_left\",\"chat\",\"bans_changed\",\"chat\"]}")),
               Result(70, "{\"events\":[\"chat\",\"player_left\"]}"), "events.subscribe");
    CheckEqual(Ask(server, session, Request(70, "events.subscribe", "{\"events\":[\"map_changed\"]}")),
               Result(70, "{\"events\":[\"chat\",\"map_changed\",\"player_left\"]}"), "events.subscribe adds");
    CheckEqual(Ask(server, session, Request(70, "events.unsubscribe", "{\"events\":[\"chat\",\"nothing\"]}")),
               Result(70, "{\"events\":[\"map_changed\",\"player_left\"]}"), "events.unsubscribe");
    CheckEqual(Ask(server, session, Request(70, "events.subscribe", "{\"events\":[]}")), Result(70, "{\"events\":[\"map_changed\",\"player_left\"]}"), "events.subscribe of none");
    CheckEqual(ErrorCode(Ask(server, session, Request(71, "events.subscribe"))), rpc::kBadParams, "events.subscribe without events");
    CheckEqual(ErrorCode(Ask(server, session, Request(71, "events.subscribe", "{\"events\":\"chat\"}"))), rpc::kBadParams, "events that are a string");
    CheckEqual(ErrorCode(Ask(server, session, Request(71, "events.subscribe", "{\"events\":[\"chat\",1]}"))), rpc::kBadParams, "an event that is a number");
    Check(session.events.size() == 2 && session.events.count("chat") == 0, "... which subscribes to none of them");
    CheckEqual(rpc::Server::EventLine("map_changed", json::Value::Object()), "{\"jsonrpc\":\"2.0\",\"method\":\"event.map_changed\",\"params\":{}}", "an event's line");

    // No session (§5): what needs one is refused, the rest is not.
    host.hosting = false;
    const char *const needs[] = {"players.kick", "chat.say", "map.next", "round.restart", "maps.remove"};
    for (const char *method : needs)
        CheckEqual(ErrorCode(Ask(server, session, Request(80, method, "{\"name\":\"Bob\",\"text\":\"t\",\"map\":\"m\"}")), "80"), rpc::kNotHosting, method);
    Check(host.calls.empty(), "nothing of that reached the server");
    Check(ErrorCode(Ask(server, session, Request(81, "ping"))) == 0, "ping without a session");
    Check(Ask(server, session, Request(81, "status.get")).find("\"hosting\":false") != std::string::npos, "status.get without a session");
    Check(ErrorCode(Ask(server, session, Request(81, "players.list"))) == 0, "players.list without a session");
    Check(ErrorCode(Ask(server, session, Request(81, "settings.set", "{\"name\":\"maxplayers\",\"value\":8}"))) == 0, "settings.set without a session");
    Check(ErrorCode(Ask(server, session, Request(81, "maps.add", "{\"map\":\"m\"}"))) == 0, "maps.add without a session");
    Check(ErrorCode(Ask(server, session, Request(81, "console.exec", "{\"line\":\"help\"}"))) == 0, "console.exec without a session");
    host.TakeCalls();

    // server.quit: answered, then the server is told (by the listener; here the reply says so).
    CheckEqual(Ask(server, session, Request(90, "server.quit"), &reply), Result(90, "{}"), "server.quit");
    Check(reply.quit && host.quits == 0, "... asks for the quit after the answer");
}

void TestTexts()
{
    // Tokens (§2).
    Check(rpc::Server::IsToken("0123456789abcdef"), "16 characters are a token");
    Check(!rpc::Server::IsToken("0123456789abcde"), "15 are not");
    Check(rpc::Server::IsToken(std::string(128, 'x')) && !rpc::Server::IsToken(std::string(129, 'x')), "128 are, 129 are not");
    Check(!rpc::Server::IsToken("0123456789 abcdef"), "a space is not a token's");
    Check(!rpc::Server::IsToken("0123456789\tabcdef") && !rpc::Server::IsToken("0123456789abcde\x7F") && !rpc::Server::IsToken("0123456789abcde\xE9"),
          "nor a control character, nor one that is not ASCII");
    Check(rpc::Server::IsToken("!\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~"), "every printable character is");

    Check(rpc::SameText("", "") && rpc::SameText("abc", "abc"), "SameText: the same");
    Check(!rpc::SameText("abc", "abd") && !rpc::SameText("abc", "ab") && !rpc::SameText("ab", "abc") && !rpc::SameText("", "a"), "SameText: not the same");
    Check(!rpc::SameText(std::string("ab\0", 3), "ab") && !rpc::SameText("ab", std::string("ab\0", 3)), "SameText: a NUL more is not the same");

    // Chat lines.
    const auto wrap = [](const std::string &text, size_t chars, size_t bytes) {
        std::string all;
        for (const std::string &line : rpc::WrapChat(text, chars, bytes))
            all += "[" + line + "]";
        return all;
    };
    CheckEqual(wrap("hello", 10, 10), "[hello]", "a short line");
    CheckEqual(wrap("  hello  ", 10, 10), "[hello]", "the spaces at its ends are dropped");
    CheckEqual(wrap("", 10, 10), "", "nothing");
    CheckEqual(wrap(" \n \n", 10, 10), "", "blank lines");
    CheckEqual(wrap("a\nb\r\nc", 10, 10), "[a][b][c]", "a line each");
    CheckEqual(wrap("a\tb\x01" "c", 10, 10), "[a b c]", "control characters become spaces");
    CheckEqual(wrap("aaaa bbbb cccc", 10, 10), "[aaaa bbbb][cccc]", "wrapped at a space");
    CheckEqual(wrap("aaaa bbbbbbbbbbbb", 10, 10), "[aaaa][bbbbbbbbbb][bb]", "a word longer than a line is cut");
    CheckEqual(wrap("abcdefghijklmno", 5, 99), "[abcde][fghij][klmno]", "no space: cut at the length");
    CheckEqual(wrap("abcde fghij", 5, 99), "[abcde][fghij]", "a space right at the length");
    CheckEqual(wrap("\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9", 3, 99), "[\xC3\xA9\xC3\xA9\xC3\xA9][\xC3\xA9\xC3\xA9]", "characters are counted, not bytes");
    CheckEqual(wrap("\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9", 99, 5), "[\xC3\xA9\xC3\xA9][\xC3\xA9\xC3\xA9][\xC3\xA9]", "... and bytes: a character is never cut");
    // (Bytes that are no UTF-8, which a request cannot carry: up to four count as one character, and it ends.)
    CheckEqual(wrap(std::string(10, '\x80'), 2, 99), "[\x80\x80\x80\x80\x80\x80\x80\x80][\x80\x80]", "bytes that are no UTF-8 do not hang it");
    Check(rpc::WrapChat("abc", 0, 10).empty() && rpc::WrapChat("abc", 10, 3).empty(), "no room, no lines");
    for (const std::string &line : rpc::WrapChat(std::string(1000, 'x') + " " + std::string(1000, '\xE9'), 98, 98))
        Check(!line.empty() && line.size() <= 98, "every line fits");

    // The command line (§2).
    rpc::Switches switches = rpc::FindSwitches("HD2DS_Port.exe -cmd -exec hd2sm_start.txt -rpc 127.0.0.1:11004 -rpctokenfile hd2sm_rpc_token.txt");
    Check(switches.listen && switches.address == "127.0.0.1:11004" && switches.hasTokenFile && switches.tokenFile == "hd2sm_rpc_token.txt",
          "the switches hd2sm gives");
    CheckEqual(rpc::StripSwitches("HD2DS_Port.exe -cmd -exec hd2sm_start.txt -rpc 127.0.0.1:11004 -rpctokenfile hd2sm_rpc_token.txt"),
               "HD2DS_Port.exe -cmd -exec hd2sm_start.txt", "... are taken out: the console's command ends at the file's name");
    switches = rpc::FindSwitches("\"C:\\Program Files\\HD2\\HD2DS_Port.exe\" -rpctokenfile \"C:\\My Files\\token file.txt\" -rpc 0.0.0.0:5000 -cmd -exec a.cfg");
    Check(switches.listen && switches.address == "0.0.0.0:5000" && switches.tokenFile == "C:\\My Files\\token file.txt", "quoted values, before -cmd");
    CheckEqual(rpc::StripSwitches("\"C:\\Program Files\\HD2\\HD2DS_Port.exe\" -rpctokenfile \"C:\\My Files\\token file.txt\" -rpc 0.0.0.0:5000 -cmd -exec a.cfg"),
               "\"C:\\Program Files\\HD2\\HD2DS_Port.exe\" -cmd -exec a.cfg", "... taken out, the rest as it was");
    CheckEqual(rpc::StripSwitches("server.exe -rpc 1.2.3.4:5 -window -autorestart"), "server.exe -window -autorestart", "a switch in the middle");
    CheckEqual(rpc::StripSwitches("server.exe -cmd -exec a.cfg "), "server.exe -cmd -exec a.cfg ", "a command line without them is unchanged");
    CheckEqual(rpc::StripSwitches("server.exe -rpc"), "server.exe", "a switch without its value");
    CheckEqual(rpc::StripSwitches(""), "", "an empty command line");
    // A switch is a whole argument: not found inside another word, and the original's are not found in a value.
    switches = rpc::FindSwitches("server.exe -cmd -exec my-rpc.cfg -rpctokenfilex t -xrpc 1.2.3.4:5");
    Check(!switches.listen && !switches.hasTokenFile, "no switch inside another word");
    CheckEqual(rpc::StripSwitches("server.exe -cmd -exec my-rpc.cfg -rpctokenfilex t -xrpc 1.2.3.4:5"),
               "server.exe -cmd -exec my-rpc.cfg -rpctokenfilex t -xrpc 1.2.3.4:5", "... and nothing taken out");
    switches = rpc::FindSwitches("server.exe -rpctokenfile -rpc -rpc 127.0.0.1:1");
    Check(switches.hasTokenFile && switches.tokenFile == "-rpc" && switches.listen && switches.address == "127.0.0.1:1",
          "a switch's value is never a switch");
    const std::string stripped = rpc::StripSwitches("server.exe -rpctokenfile my-window-autorestart-cmd.txt -rpc 127.0.0.1:1 -cmd -exec a.cfg");
    CheckEqual(stripped, "server.exe -cmd -exec a.cfg", "a value that holds the original's switches");
    Check(stripped.find("-window") == std::string::npos && stripped.find("-autorestart") == std::string::npos, "... leaves none of them behind");
    switches = rpc::FindSwitches("server.exe -rpc 1.1.1.1:1 -rpc 2.2.2.2:2");
    Check(switches.address == "1.1.1.1:1", "the first of a switch counts");
    CheckEqual(rpc::StripSwitches("server.exe -rpc 1.1.1.1:1 -rpc 2.2.2.2:2 -c"), "server.exe -c", "... and every one is taken out");
    // (The program's name is no switch, whatever it is called.)
    switches = rpc::FindSwitches("-rpc 127.0.0.1:1");
    Check(!switches.listen, "the first argument is the program");
    switches = rpc::FindSwitches("server.exe\t-rpc\t127.0.0.1:1");
    Check(switches.listen && switches.address == "127.0.0.1:1", "tabs split arguments too");
    switches = rpc::FindSwitches("server.exe -RPC 127.0.0.1:1");
    Check(!switches.listen, "the switches are lower case");

    std::string ip;
    int port = 0;
    Check(rpc::ParseAddress("127.0.0.1:11004", &ip, &port) && ip == "127.0.0.1" && port == 11004, "an address");
    Check(rpc::ParseAddress("0.0.0.0:1", &ip, &port) && ip == "0.0.0.0" && port == 1, "any address");
    Check(rpc::ParseAddress("255.255.255.255:65535", &ip, &port) && port == 65535, "the largest of each");
    const char *const badAddresses[] = {
        "", "127.0.0.1", "127.0.0.1:", ":5000", "127.0.0.1:0", "127.0.0.1:65536", "127.0.0.1:123456", "127.0.0.1:-1", "127.0.0.1:5x",
        "127.0.0:5000", "127.0.0.0.1:5000", "256.0.0.1:5000", "127..0.1:5000", "localhost:5000", "1234.0.0.1:5000", "127.0.0.1 :5000",
        "[::1]:5000", "::1:5000", "127.0.0.1.:5000", "5000",
    };
    for (const char *text : badAddresses)
        Check(!rpc::ParseAddress(text, &ip, &port), "this is no address:", text);
}

void WriteFile(const std::string &path, const std::string &text)
{
    if (FILE *file = std::fopen(path.c_str(), "wb")) {
        std::fwrite(text.data(), 1, text.size(), file);
        std::fclose(file);
    }
}

void TestTokenFile(const std::string &folder)
{
    const std::string path = folder + "/test_rpc_token.txt";
    WriteFile(path, std::string(kToken) + "\n");
    CheckEqual(rpc::ReadTokenFile(path.c_str()), kToken, "a token file");
    WriteFile(path, std::string(kToken));
    CheckEqual(rpc::ReadTokenFile(path.c_str()), kToken, "... without a line end");
    WriteFile(path, std::string("\xEF\xBB\xBF") + kToken + "\r\nsecond line\r\n");
    CheckEqual(rpc::ReadTokenFile(path.c_str()), kToken, "... with a byte order mark, CR LF and more lines");
    WriteFile(path, "");
    CheckEqual(rpc::ReadTokenFile(path.c_str()), "", "an empty file holds none");
    WriteFile(path, "too short\n");
    CheckEqual(rpc::ReadTokenFile(path.c_str()), "", "a short token is none");
    WriteFile(path, "\n" + std::string(kToken) + "\n");
    CheckEqual(rpc::ReadTokenFile(path.c_str()), "", "the token is the first line");
    WriteFile(path, std::string(kToken) + " \n");
    CheckEqual(rpc::ReadTokenFile(path.c_str()), "", "a space after it makes it none");
    WriteFile(path, std::string(1000, 'x'));
    CheckEqual(rpc::ReadTokenFile(path.c_str()), "", "a line longer than a token is none");
    std::remove(path.c_str());
    CheckEqual(rpc::ReadTokenFile(path.c_str()), "", "no file, no token");
}

// ---- the listener, over the loopback -------------------------------------------------------------------------------

bool WouldBlock()
{
#if defined(_WIN32)
    return WSAGetLastError() == WSAEWOULDBLOCK;
#else
    return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
#endif
}

// The listener's clock: the test's own, so that the deadlines need no waiting.
uint32_t g_now = 0xFFFFF000u;   // (close to its wrap, which the listener must take)

class Client {
public:
    ~Client() { Close(); }

    bool Connect(int port)
    {
        m_socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (m_socket == INVALID_SOCKET)
            return false;
        sockaddr_in address = {};
        address.sin_family = AF_INET;
        address.sin_port = htons(static_cast<u_short>(port));
        address.sin_addr.s_addr = inet_addr("127.0.0.1");
        if (connect(m_socket, reinterpret_cast<const sockaddr *>(&address), sizeof address) != 0)
            return false;
#if defined(_WIN32)
        u_long on = 1;
        ioctlsocket(m_socket, FIONBIO, &on);
#else
        fcntl(m_socket, F_SETFL, fcntl(m_socket, F_GETFL, 0) | O_NONBLOCK);
#endif
        return true;
    }

    void Close()
    {
        if (m_socket != INVALID_SOCKET)
            closesocket(m_socket);
        m_socket = INVALID_SOCKET;
    }

    // `text` sent whole (the listener polled meanwhile, should the socket be full).
    bool Send(rpc::Listener &listener, const std::string &text)
    {
        size_t sent = 0;
        for (int tries = 0; sent < text.size() && tries < 5000; ++tries) {
            const size_t left = text.size() - sent;
            const int count = static_cast<int>(send(m_socket, text.data() + sent, static_cast<int>(left < 16384 ? left : 16384), 0));
            if (count > 0) {
                sent += static_cast<size_t>(count);
            } else if (WouldBlock()) {
                listener.Poll(g_now);
                Sleep(1);
            } else {
                return false;                   // (closed by the listener: a line too long)
            }
        }
        return sent == text.size();
    }

    // What has come is taken; true: something new, or the end.
    void Receive()
    {
        char buffer[16384];
        for (;;) {
            const int got = static_cast<int>(recv(m_socket, buffer, static_cast<int>(sizeof buffer), 0));
            if (got > 0) {
                m_in.append(buffer, static_cast<size_t>(got));
                continue;
            }
            if (got == 0 || !WouldBlock())
                m_ended = true;
            return;
        }
    }

    // The next line (the listener polled until it is there); "<closed>" at the connection's end, "<nothing>" when
    // none comes within `wait` ms.
    std::string Line(rpc::Listener &listener, int wait = 3000)
    {
        for (int waited = 0;; ++waited) {
            listener.Poll(g_now);
            if (!m_ended)
                Receive();
            const size_t end = m_in.find('\n');
            if (end != std::string::npos) {
                const std::string line(m_in, 0, end);
                m_in.erase(0, end + 1);
                return line;
            }
            if (m_ended)
                return "<closed>";
            if (waited >= wait)
                return "<nothing>";
            Sleep(1);
        }
    }

    std::string Ask(rpc::Listener &listener, const std::string &line)
    {
        if (!Send(listener, line + "\n"))
            return "<not sent>";
        return Line(listener);
    }

private:
    SOCKET m_socket = INVALID_SOCKET;
    std::string m_in;
    bool m_ended = false;
};

void TestListener()
{
    FakeHost host;
    rpc::Server server(host);
    server.SetFileToken(kToken);
    rpc::Listener listener(server, host);
    std::string error;
    Check(!listener.Open("not an address", 0, &error) && !error.empty() && !listener.IsOpen(), "an address that is none is refused");
    Check(listener.Open("127.0.0.1", 0, &error), "the listener opens", error);
    if (!listener.IsOpen())
        return;
    const int port = listener.Port();
    Check(port > 0, "... on a port");
    // The port is taken now: a second listener cannot have it.
    {
        rpc::Listener second(server, host);
        Check(!second.Open("127.0.0.1", port, &error) && !error.empty(), "a port in use is refused");
    }

    // A conversation.
    Client client;
    Check(client.Connect(port), "a client connects");
    CheckEqual(ErrorCode(client.Ask(listener, Request(1, "ping"))), rpc::kHelloRequired, "ping before hello, over TCP");
    Check(client.Ask(listener, Hello(kToken)).find("\"result\":{\"protocol\":1,") != std::string::npos, "hello over TCP");
    CheckEqual(client.Ask(listener, Request(2, "ping")), Result(2, "{}"), "ping over TCP");
    CheckEqual(client.Ask(listener, Request(3, "players.list")), Result(3, std::string("{\"players\":") + kPlayersJson + "}"), "players.list over TCP");
    CheckEqual(listener.Connections(), 1, "one connection");
    // Several requests in one packet, and one request in several.
    Check(client.Send(listener, Request(4, "ping") + "\r\n\r\n" + Request(5, "ping") + "\n{\"jsonrpc\":\"2.0\",\"id\":6,\"method\":\"pi"),
          "two requests and a half sent");
    CheckEqual(client.Line(listener), Result(4, "{}"), "the first of a packet");
    CheckEqual(client.Line(listener), Result(5, "{}"), "the second");
    CheckEqual(client.Line(listener, 50), "<nothing>", "half a request is not answered");
    Check(client.Send(listener, "ng\"}\n"), "its rest sent");
    CheckEqual(client.Line(listener), Result(6, "{}"), "... now it is");
    // More requests than one poll handles: all answered, in order.
    std::string many;
    for (int i = 0; i < 100; ++i)
        many += Request(100 + i, "ping") + "\n";
    Check(client.Send(listener, many), "a hundred requests sent");
    bool ordered = true;
    for (int i = 0; i < 100; ++i)
        ordered = ordered && client.Line(listener) == Result(100 + i, "{}");
    Check(ordered, "a hundred requests are answered in order");

    // The longest line (§1): 65,536 bytes with its end.
    const auto padded = [](size_t size) {
        std::string line = "{\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"ping\",\"params\":{\"pad\":\"";
        const std::string tail = "\"}}";
        line += std::string(size - 1 - line.size() - tail.size(), 'x') + tail;
        return line;
    };
    Check(padded(rpc::kMaxLine).size() == rpc::kMaxLine - 1, "(the test's line has the length it means)");
    CheckEqual(client.Ask(listener, padded(rpc::kMaxLine)), Result(7, "{}"), "a line of the longest length is answered");
    CheckEqual(client.Ask(listener, Request(8, "ping")), Result(8, "{}"), "... and the connection lives on");

    // Events: to those that subscribed, and only once greeted.
    Client other, stranger;
    Check(other.Connect(port) && stranger.Connect(port), "two more clients connect");
    Check(other.Ask(listener, Hello(kToken)).find("\"result\"") != std::string::npos, "the second says hello");
    CheckEqual(listener.Connections(), 3, "three connections");
    Check(!listener.Wanted("chat"), "nobody wants an event yet");
    json::Value said = json::Value::Object();
    said.Set("name", "Alice");
    said.Set("text", "hi");
    listener.Broadcast("chat", said);
    CheckEqual(client.Ask(listener, Request(9, "events.subscribe", "{\"events\":[\"chat\",\"map_changed\"]}")), Result(9, "{\"events\":[\"chat\",\"map_changed\"]}"),
               "the first subscribes");
    CheckEqual(other.Ask(listener, Request(9, "events.subscribe", "{\"events\":[\"map_changed\"]}")), Result(9, "{\"events\":[\"map_changed\"]}"),
               "the second subscribes to another");
    Check(listener.Wanted("chat") && listener.Wanted("map_changed") && !listener.Wanted("player_left"), "the events wanted");
    listener.Broadcast("chat", said);
    CheckEqual(client.Line(listener), "{\"jsonrpc\":\"2.0\",\"method\":\"event.chat\",\"params\":{\"name\":\"Alice\",\"text\":\"hi\"}}", "an event comes");
    CheckEqual(other.Line(listener, 50), "<nothing>", "... not to who did not ask for it");
    CheckEqual(stranger.Line(listener, 20), "<nothing>", "... nor to who has not said hello");
    listener.Broadcast("map_changed", json::Value::Object());
    Check(client.Line(listener).find("event.map_changed") != std::string::npos && other.Line(listener).find("event.map_changed") != std::string::npos,
          "an event to both");
    CheckEqual(client.Ask(listener, Request(9, "events.unsubscribe", "{\"events\":[\"chat\"]}")), Result(9, "{\"events\":[\"map_changed\"]}"), "the first unsubscribes");
    listener.Broadcast("chat", said);
    CheckEqual(client.Line(listener, 50), "<nothing>", "... and is told no more");

    // A wrong token: answered, then closed.
    Client wrong;
    Check(wrong.Connect(port), "a client with a wrong token connects");
    CheckEqual(ErrorCode(wrong.Ask(listener, Hello(kOtherToken))), rpc::kUnauthorized, "its hello is refused");
    CheckEqual(wrong.Line(listener), "<closed>", "... and its connection closed");
    // (What it sends along with the hello is not run.)
    Client sneaky;
    Check(sneaky.Connect(port), "another connects");
    Check(sneaky.Send(listener, Hello(kOtherToken) + "\n" + Request(2, "server.quit") + "\n"), "a wrong hello and a quit sent together");
    CheckEqual(ErrorCode(sneaky.Line(listener)), rpc::kUnauthorized, "the hello is refused");
    CheckEqual(sneaky.Line(listener), "<closed>", "... and nothing more answered");
    Check(host.quits == 0, "... and nothing more run");
    // After wrong tokens in a row the refusal waits (§3: "may delay its answer").
    Client slow;
    Check(slow.Connect(port), "a third wrong client connects");
    Check(slow.Send(listener, Hello(kOtherToken) + "\n"), "its hello sent");
    Client fourth;
    Check(fourth.Connect(port) && fourth.Send(listener, Hello(kOtherToken) + "\n"), "a fourth wrong client");
    CheckEqual(ErrorCode(slow.Line(listener)), rpc::kUnauthorized, "the third refusal comes at once");
    CheckEqual(fourth.Line(listener, 50), "<nothing>", "the fourth is held back");
    CheckEqual(client.Ask(listener, Request(10, "ping")), Result(10, "{}"), "... while others are served");
    g_now += rpc::kFailureDelay;
    CheckEqual(ErrorCode(fourth.Line(listener)), rpc::kUnauthorized, "... and comes after the delay");
    CheckEqual(fourth.Line(listener), "<closed>", "... then the connection closes");
    CheckEqual(slow.Line(listener), "<closed>", "the third closed too");

    // A line too long: the connection is closed, the others live.
    Client flood;
    Check(flood.Connect(port), "a flooding client connects");
    Check(flood.Ask(listener, Hello(kToken)).find("\"result\"") != std::string::npos, "it says hello");
    flood.Send(listener, padded(rpc::kMaxLine + 1) + "\n");
    CheckEqual(flood.Line(listener), "<closed>", "a line one byte too long closes the connection");
    Client endless;
    Check(endless.Connect(port), "another flooding client connects");
    endless.Send(listener, std::string(3 * rpc::kMaxLine, 'x'));
    CheckEqual(endless.Line(listener), "<closed>", "a line without an end closes it too, unanswered");
    CheckEqual(client.Ask(listener, Request(11, "ping")), Result(11, "{}"), "the first connection lives on");

    // The hello deadline (§3): 10 seconds.
    CheckEqual(stranger.Line(listener, 20), "<nothing>", "a silent connection stays for a while");
    Client late;
    Check(late.Connect(port), "a late client connects");
    CheckEqual(late.Line(listener, 20), "<nothing>", "... and is taken");
    g_now += rpc::kHelloDeadline - 1;
    CheckEqual(late.Line(listener, 20), "<nothing>", "just before the deadline it is still there");
    g_now += 1;
    CheckEqual(late.Line(listener), "<closed>", "at the deadline it is closed");
    CheckEqual(stranger.Line(listener), "<closed>", "... and so is the one that never said hello");
    CheckEqual(client.Ask(listener, Request(12, "ping")), Result(12, "{}"), "one that said hello has no deadline");
    CheckEqual(listener.Connections(), 2, "two connections are left");

    // A client that closes: forgotten.
    other.Close();
    for (int i = 0; i < 200 && listener.Connections() != 1; ++i) {
        listener.Poll(g_now);
        Sleep(1);
    }
    CheckEqual(listener.Connections(), 1, "a connection its client closed is dropped");

    // More connections than the listener takes: one more is closed as it comes.
    {
        std::vector<Client> crowd(rpc::Listener::kMaxConnections);
        bool connected = true;
        for (Client &one : crowd) {
            connected = connected && one.Connect(port);
            listener.Poll(g_now);               // (taken as they come: more than its backlog would be refused)
        }
        Check(connected, "a crowd connects");
        for (int i = 0; i < 20; ++i) {
            listener.Poll(g_now);
            Sleep(1);
        }
        CheckEqual(listener.Connections(), rpc::Listener::kMaxConnections, "the listener is full");
        CheckEqual(client.Ask(listener, Request(13, "ping")), Result(13, "{}"), "... and still serves");
    }
    for (int i = 0; i < 500 && listener.Connections() != 1; ++i) {
        listener.Poll(g_now);
        Sleep(1);
    }
    CheckEqual(listener.Connections(), 1, "the crowd gone, one is left");

    // server.quit: answered, then the server is told to end.
    CheckEqual(client.Ask(listener, Request(14, "events.subscribe", "{\"events\":[\"map_changed\"]}")), Result(14, "{\"events\":[\"map_changed\"]}"), "still subscribed");
    Check(host.quits == 0, "no quit so far");
    CheckEqual(client.Ask(listener, Request(15, "server.quit")), Result(15, "{}"), "server.quit is answered");
    CheckEqual(host.quits, 1, "... and the server told to end, once");
    // What a closing server still says goes out before the connections end.
    listener.Broadcast("map_changed", json::Value::Object());
    listener.Close(500);
    Check(!listener.IsOpen() && listener.Connections() == 0, "the listener closes");
    Check(client.Line(listener).find("event.map_changed") != std::string::npos, "the last event arrived");
    CheckEqual(client.Line(listener), "<closed>", "... and then the end");
    Client nobody;
    Check(!nobody.Connect(port), "nothing listens any more");
}

}  // namespace

int main(int argc, char **argv)
{
    const std::string folder = argc > 1 ? argv[1] : ".";
#if defined(_WIN32)
    WSADATA data;
    WSAStartup(0x202, &data);
#else
    // (The test's own client writes to connections the listener has closed: an error, not a signal.)
    std::signal(SIGPIPE, SIG_IGN);
#endif
    TestJson();
    TestHello();
    TestRequests();
    TestTexts();
    TestTokenFile(folder);
    TestListener();
    std::printf("%d checks, %d failed\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
