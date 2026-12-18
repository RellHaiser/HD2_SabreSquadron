# The dedicated server's management protocol

The port's dedicated server can be managed over TCP by a server manager (hd2sm): the manager asks for the status and
the players, runs commands, and is told of what happens. The contract is hd2sm's `docs/10-management-protocol.md`
(protocol version 1): JSON-RPC 2.0, one JSON value per line. This page says how the server offers it.

It is the port's own, not the original server's: all of it is in `#ifdef HD2_DEDICATED` code, the client is unchanged,
and a server started without `-rpc` opens no socket and behaves as before.

## Switches

```
HD2DS_Port.exe -cmd -exec ServerConfigs\NAME.cfg -rpc 127.0.0.1:11004 -rpctokenfile rpc_token.txt
```

| | |
|---|---|
| `-rpc <ip>:<port>` | Listen for managers on this address: an IPv4 address in dotted form (`127.0.0.1` for this computer only, `0.0.0.0` for every interface) and a TCP port. Without it nothing listens. |
| `-rpctokenfile <path>` | The file whose first line is the token a manager must present. Read once, at start; a relative path is taken from the working directory the server was started in. A path with spaces is quoted. |
| `rpctoken "<token>"` | A console variable, for the server's config file: a fixed token for a server no manager starts. `rpctoken` alone says whether one is set; the token is never shown. |

- A token is 16 to 128 printable ASCII characters without spaces. With a token file and `rpctoken` both, either token
  is accepted.
- No token, no listener: with `-rpc` but no valid token (no file named, the file missing, empty or not a token, and no
  `rpctoken`) the server hosts as usual and says on its console why it does not listen. So it does with an address
  that is no `<ip>:<port>`, or one that cannot be bound.
- The two switches may stand anywhere on the command line, before or after `-cmd`. They are whole arguments: the
  original's own lookups (`-cmd`, `-c`, `-window`, `-autorestart`, `-nettransport=`), which search the command line as
  text, are given the command line without the two switches and their values, so a token file's name is never taken
  for one of them, and the console command after `-cmd` (its `exec` reads the rest of the line as the file's name)
  never sees them.
- `rpctoken` cannot be set over the protocol (`settings.set` refuses it), only in the config or at the console.
- A server that the original's `-autorestart` watchdog starts again is started from its `XDServer_<port>.txt` alone,
  without the switches: a manager that starts servers itself keeps `autorestart 0`.

The token goes over the connection as plain text, as the protocol says: for anything but the loopback, the network
between the manager and the server must be trusted or tunnelled.

## How it runs

The listener has no thread of its own. Its sockets are non-blocking, and the server's main loop serves them once per
frame, at the point where it runs the console's typed commands (`rpc::Poll` in `RunGame`, [src/game/app.cpp](../../src/game/app.cpp)):
new connections are taken, what has arrived is read, complete lines are answered, what can be sent is sent. Nothing
in it waits.

- Every request reads or changes the game, and the game is one thread's: handled between two frames, a request needs
  no lock and sees the game as a console command does.
- An answer takes up to one frame (20 ms at `maxfreq 50`).
- `ping` is answered by the game's loop, so it tells that the loop is alive. While a map loads the loop does not
  turn, and requests are answered when it does again (a few seconds).
- Up to 16 connections at once; a line is at most 65,536 bytes with its end, and a longer one closes the connection. A
  connection that has not said `hello` within 10 seconds is closed. At most 32 requests of one connection are handled
  per frame.

Layers: [src/common/json.h](../../src/common/json.h) (the JSON reader and writer), [src/net/rpc_protocol.h](../../src/net/rpc_protocol.h)
(requests and answers, over an interface to "a server"), [src/net/rpc_listener.h](../../src/net/rpc_listener.h) (TCP),
[src/net/rpc_game.cpp](../../src/net/rpc_game.cpp) (the game's side: what each method does, and the events).

## What is implemented

`hello` answers `{"protocol":1,"server":"HD2DS_Port 1.12","game":"sabresquadron","capabilities":["events","chat","slots","addresses"],"game_port":<port>}`.
The `bans` capability is not offered.

| Method | What the server does |
|---|---|
| `ping` | Answers `{}`. |
| `status.get` | The values of the GameSpy status reply, from the same functions that answer the UDP query (so `game_type` is `Deathmatch`, `Occupation`, `Objectives` or `Cooperative`, the teams `axis` and `allied`, `game_mode` and `voice_chat` the reply's `0` / `1`). `hosting` is true once the session's first map runs; before, the texts are empty. |
| `players.list` | Every connected player with a name, as the console's `listplayers`: `slot`, `address` (the IP alone), `team`, `score`, `deaths`, `ping`, `in_game`. |
| `players.kick` | As the console's `kickplayer`, by slot. A `reason` is not shown to the player (the game's kick carries none); it is in the `player_left` event. The answer comes at once; the player is gone a few seconds later (4 s when checked), and `player_left` follows then. |
| `chat.say` | The console's `asay`, a chat line each for the text's lines, wrapped at 98 characters. |
| `map.next` | The console's `nextmap`; with `map`, a change to that map of the rotation (`-32012` if it is not in it). |
| `round.restart` | The console's `restart`. |
| `server.quit` | Answers, then the console's `quit`. |
| `settings.set` | Runs the console's own line for the variable (below). |
| `maps.add`, `maps.remove` | The console's `mapname` and `removemap`: `-32012` for a map the game style does not have, one not in the rotation, or the map being played. |
| `console.exec` | Runs the line (at most 499 characters) and returns what it printed on the console. |
| `events.subscribe`, `events.unsubscribe` | The connection's set of events. |

`players.kick`, `chat.say`, `map.next`, `round.restart` and `maps.remove` need a running session (`-32011` otherwise).

**`settings.set`** takes these names: the rules `maxclients`, `pointlimit`, `roundlimit`, `roundcount`, `warmup`,
`respawntime`, `allowrespawn`, `friendlyfire`, `autoteambalance`, `3rdpersonview`, `spawnprotection`, `inversedamage`,
`fallingdmg`, `floodprotect`, `allowvehicles`, `coopdifficulty`, `cooplives`, `allowcrosshair`, `spawnonstart`,
`teamlives`; and `maxping`, `maxfreq`, `maxinactivity`, `dedicated`, `password`, `adminpass`, `voicechat`, `domain`,
and before the session starts `autorestart`, `port`, `sessionname`, `style`. Any other name is `-32013`.

- A number may be sent as a JSON number or as a string of digits.
- `-32014` for a value the console would not keep as given: a rule outside its limits (the console itself changes
  such a value without a word: `maxclients 99` becomes 32; here it is refused and nothing changes), a word `voicechat`
  or `style` does not know, an empty `adminpass`.
- A `password`, `adminpass` or `sessionname` cannot start with a digit or `-` and cannot hold `"`: the console's
  reader takes such a word for a number. `-32014`. An empty `password` takes the password away.
- `-32012` for `autorestart`, `port`, `sessionname` and `style` once the session is hosted, and for `rpctoken`.

**Events**: `player_joined`, `player_in_game`, `player_left`, `chat`, `map_changed`, `round_ended`, `shutdown`.

| Event | When, here |
|---|---|
| `player_joined` | A slot of the player table has a new connected, named player (looked at once per frame). Params: `player`. |
| `player_in_game` | That player has a soldier in the map for the first time since the map began. Params: `player`. |
| `player_left` | The slot is empty again, or holds another connection. Params: `name`, `slot`, and `reason` only after a kick: `kicked`, `kicked for team kills`, `kicked for a high ping`, `kicked for being idle`, or `kicked: <the manager's reason>`. |
| `chat` | A player's chat line as the server's console gets it: `name`, `text`, `team_only` (true for a line to the player's side). The admin's own lines (`chat.say`, `asay`) are not echoed. |
| `map_changed` | A map is loaded and its game runs: `from` (empty for the first map), `to`. |
| `round_ended` | A round ends: where the game announces its winner (occupation, objectives, cooperative), and where a deathmatch round reaches its time or point limit. Params: `teams`, as in the status. The last round of a map is followed by `map_changed` about five seconds later. |
| `shutdown` | The server's loop ends: `reason` is `quit` after `server.quit`, else `stopped`. Sent before the connections are closed. |

`in_game` (and `player_in_game`) means "has had a soldier in this map": false from the join until the player's first
spawn, and false again for everyone when the next map begins; a round's restart does not reset it.

Texts are UTF-8 on the wire. The game's own texts are in the Windows code page (UTF-8 with a Unicode font) and are
converted both ways; a byte that cannot be converted is sent as U+FFFD.

## Where it differs from, or adds to, the contract

- `-rpc` takes an IPv4 address only.
- A blank line is passed over without an answer. A request without an `id` (a notification) is not run: the protocol
  has none from a manager to the server.
- After three wrong tokens in a row, the refusal of the next is held back for two seconds (the contract allows a
  delay); a right token starts the count again.
- Two players may bear the same name (the original allows it, and the port keeps that): `players.kick` then needs
  the `slot`.
- A status asked for while no session runs has `hosting: false` and empty texts.

## Tests

`python _re/tools/test_rpc.py [--toolchain msvc|gcc|clang] [--arch x86|x64]` builds and runs
[_re/tools/test_rpc.cpp](../../_re/tools/test_rpc.cpp): the JSON reader and writer, every method and error code over a
server that is not the game, the tokens, the command line's switches, and the listener over the loopback (several
connections, the line limit, the hello deadline, events, `server.quit`). The game's side is not in it: that was
checked by hand against a running server (hello, a wrong token, `status.get` against the UDP status reply,
`players.list`, the settings' limits, a map change with its event, `server.quit`), with no player connected.

Checked with one client of the port's in the game (x64 server, deathmatch, `roundlimit 1`, LAN): `player_joined` at
the join (`in_game` false, `team` 2, the client's `address`); a chat line typed on the Player Setup screen as `chat`;
`player_in_game` at the first spawn, and `in_game` kept over a round's restart and false again after the map change;
`round_ended` at each round's time limit; `chat.say` shown to the player; `players.kick` with a reason
(`player_left` with `kicked: <reason>`) and without one (`kicked`); `player_left` without a `reason` when the client's
process ends. The player's `team`, `score`, `deaths` and `ping` were the UDP status reply's.

The test passes natively on FreeBSD 14.5 (clang 21) and Linux Mint 22.3 (g++ 13.3), as in CI on Linux, macOS and
FreeBSD. On FreeBSD 14.5 the server (clang, x64) was also run with `-rpc` and `-rpctokenfile`: every method and error as
on Windows, `status.get` equal to the UDP reply, and with the x64 Windows client joined over the LAN `player_joined`,
`chat`, `round_ended`, `player_in_game`, a `ping` of 2, `players.kick` with a reason, and `server.quit` (the
process ended, no core file).

Not checked: a `score` or `deaths` other than 0 (one client, nobody to shoot); the server with a client on Linux or macOS;
`team_only` true and the two sides' scores (a team game with players on both sides); the kicks the game makes itself
(team kills, ping, idle); two players of one name.
