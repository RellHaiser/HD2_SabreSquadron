// The dedicated server's management protocol (net/rpc_protocol.h), on the game's side: the command line's switches,
// the listener's place in the server's loop, the game's answers to the requests and what the game tells of as
// events. Only in HD2_DEDICATED: the port's own, the original server has nothing of it.
//
// Everything here runs on the game's thread (the server's loop and what it calls), the hooks too.
#pragma once

#ifdef HD2_DEDICATED

namespace rpc {

// The process's command line without the management switches and their values (rpc_protocol.h's StripSwitches):
// what the server's own lookups ("-cmd", "-c", "-window", "-autorestart", "-nettransport") read, so that no value of
// "-rpc" or "-rpctokenfile" is taken for one of them.
const char *CommandLine();

// At the program's start, before the game changes the working directory: the switches found, the token file read
// ("relative paths are from the working directory", "read once, at start", §2).
void ReadCommandLine();
// Once the command line's console command has run, its config file with it (so `rpctoken` is known): listens, if
// "-rpc" asks for it and there is a token; says on the console why not otherwise.
void Start();
// Each frame of the server's loop: the players' comings and goings noted, the connections served.
void Poll();
// At the loop's end: the `shutdown` event, what is queued sent, everything closed.
void Shutdown();

// The `rpctoken` console variable (§2). False: `token` is no token (16 to 128 printable characters, no spaces).
bool SetConfigToken(const char *token);
bool HasConfigToken();
// What the console keeps of `value` for the rule `keyword` ("maxclients" ...): its limits, which the console applies
// without a word (net_console_commands.cpp). `value` itself for a keyword that is no rule.
int ConsoleRuleValue(const char *keyword, int value);

// ---- what the game tells (the events of §6) ----
// A player's chat line, as the server's console shows it.
void OnChat(const char *name, const char *text, bool teamOnly);
// A round ended (C_game::AnnounceRoundEnd).
void OnRoundEnded();
// A map began: loaded, the game running (C_GameApp::StartNextMap).
void OnMapStarted();
// The server kicks the player in `slot` (C_NetGame::KickPlayer's reason: 0 by the server, 1 team kills, 2 its ping,
// 3 idle): the reason of the `player_left` that follows.
void OnPlayerKicked(int slot, int reason);

}  // namespace rpc

#endif  // HD2_DEDICATED
