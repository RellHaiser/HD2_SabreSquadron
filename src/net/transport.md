# The session transport (`net::Transport`)

Work stream C of [the cross-platform plan](../../docs/Cross_Platform_64bit_Plan.md), first step: a seam between
the network game and DirectPlay 8, with the existing `dpnet.dll` (COM) implementation behind it. Behaviour is
unchanged: the same DirectPlay calls happen in the same order, on the same threads, with the same arguments.

## What DirectPlay does in this game

DirectPlay 8 carries only the **session**. It does not carry the game's data.

| Port | What |
|---|---|
| `p` (31567, `0x7B4F`, or the settings' port with GameSpy's listing) | DirectPlay 8: the session (join, players, kicks, keep-alive) and LAN enumeration |
| `p + 1` | the game's own UDP transport (`C_NetTransport`, `net_transport.cpp`): every game packet, its own pings and acknowledgements |
| `p + 2` | the CD-key check socket (`C_NetGame::ProcessKeyQueries`) |
| `p + 3` | GameSpy's query and reporting (qr2) |

The game never sends a message through DirectPlay. There is no `SendTo` or `Send` in the original. It still handles
`DPN_MSGID_RECEIVE`, so that path is kept.

## Inventory: DirectPlay 8 in `src/net/`

### The calls

| Original function | DirectPlay call | Now |
|---|---|---|
| `Host` 0x00722b60 | `CoInitialize` | `Transport::Startup` |
| | `CoCreateInstance(DirectPlay8Server)`, `Initialize(ServerMessageHandler)`, `EnumServiceProviders` ×2, `CoCreateInstance(DirectPlay8Address)`, `SetSP`, `SetDevice`, `AddComponent("port")`, failure paths with `CancelAsyncOperation`/`Close`/`Release` | `Transport::OpenHost` |
| | `SetCaps` (2 s connect timeout, retried for ever, keep-alive after 4 s) | `Transport::ApplyHostSettings` |
| | `Host(DPN_APPLICATION_DESC: client/server, no DPNSVR, the game's GUID, the session name)` | `Transport::StartHost` |
| | the device address's `Release` (after the firewall and the window work) | `Transport::FinishHost` |
| `CreateClient` 0x00723e00 | `CoCreateInstance(DirectPlay8Client)`, `Initialize(ClientMessageHandler)` | `Transport::OpenClient` |
| `CreateAddresses` 0x00723700 | two address objects, `SetSP(TCP/IP)`, `AddComponent("hostname")`, `AddComponent("port")` | `net::CreateAddresses` (DirectPlay's own) |
| `EnumHosts` 0x00723e80 | `CoInitializeEx`; `EnumHosts(request 4 bytes, once/1 s or until cancelled)`; addresses released; on failure the client closed | `LanDiscovery::Startup`, `LanDiscovery::Query`, `Transport::CloseClient` |
| `Connect` 0x007240f0 | `CancelAsyncOperation(ALL)` | `Transport::CancelClient` |
| | `SetClientInfo(name, SYNC)` | `Transport::SetPlayerName` |
| | addresses, `SetCaps`, `Connect(S_JoinRequest, 0x54 bytes)`, addresses released | `Transport::Connect` |
| `Shutdown` 0x0072e830 | server, then client: `CancelAsyncOperation(ALL)`, `Close`, `Release` | `Transport::CloseHost`, `Transport::CloseClient` |
| `UpdateLags` 0x0072cde0 | `DestroyClient` (a player silent for 5 s) | `Transport::Disconnect` |
| `Command` 0x0072d680 | `DestroyClient` (a kick) | `Transport::Disconnect` |
| `Process` 0x0072c9a0, `UpdateLags` | the objects tested for null | `Transport::HostOpen`, `Transport::ClientOpen` |
| `WriteScores` 0x0072fc50 | `GetConnectionInfo(player)`: the round trip, halved, is the ping in the scores | `Transport::GetConnectionInfo` |
| `TakeBandwidth` 0x00724d30 | `GetConnectionInfo` (client: its own; server: each player): bytes sent and received, round trip | `Transport::GetServerConnectionInfo`, `Transport::GetConnectionInfo` |
| server handler, `CREATE_PLAYER` | `GetClientInfo` ×2 (size, then the name) | in `DirectPlay8ServerMessage` |
| `GetHostAddress` 0x00725190 | `GetComponentByName("hostname")` | DirectPlay's own; reached through `net::PeerAddress` |

DirectPlay Voice (`net_voice.cpp`, and the voice block of `net_session.cpp`: `StartVoiceServer`,
`StartVoiceClient`, `MakeVoiceBuffer`, `UpdateVoiceTeam`) is unchanged. It is handed the session's DirectPlay
objects (`C_NetGame::m_server` / `m_client`), as in the original. Those two pointers therefore stay in `C_NetGame`
at the original's offsets. Only the DirectPlay implementation and the voice code touch them.

### The messages the handlers consume

`ClientMessageHandler` 0x00722520 (dropped in a local game) and `ServerMessageHandler` 0x00726440 (dropped unless
hosting) run on DirectPlay's worker threads.

| Message | Side | What the game reads | Event |
|---|---|---|---|
| `CONNECT_COMPLETE` 0xFFFF0005 | client | `hResultCode`; the reply's first byte (accepted: the slot, `& 0x7F`; refused: the join status) | `OnConnectComplete` |
| `ENUM_HOSTS_RESPONSE` 0xFFFF000B | client | the sender's address, `pApplicationDescription->pwszSessionName`, the response data (a bit stream: map, version, game type, players, port, voice; a status query's: the status), `dwRoundTripLatencyMS`, the user context (the entry pinged) | `WantsHostAnswers`, `OnHostAnswer` (returns 1 for a status query) |
| `RECEIVE` 0xFFFF0011 | both | the data, the size; server: the player context (the slot) | `OnServerData`, `OnPlayerData` |
| `RETURN_BUFFER` 0xFFFF0013 | both | the buffer the game handed out (an enumeration answer, a connect reply): freed | (in the implementation) |
| `TERMINATE_SESSION` 0xFFFF0016 | client | nothing | `OnSessionTerminated` |
| `CREATE_PLAYER` 0xFFFF0007 | server | the DPNID, the player context (the slot from `INDICATE_CONNECT`); the name from `GetClientInfo`. `DPNERR_INVALIDPLAYER`: the host's own player | `OnPlayerJoined`, `OnOwnPlayerJoined`, `OnTransportError` |
| `DESTROY_PLAYER` 0xFFFF0009 | server | the DPNID | `OnPlayerLeft` |
| `ENUM_HOSTS_QUERY` 0xFFFF000A | server | the request (4 bytes: 0 a search or ping, 1 a status query, 2 a list's ping); the answer buffer and its size are written back | `OnHostsQuery` |
| `INDICATE_CONNECT` 0xFFFF000E | server | the join request (`S_JoinRequest`, 0x54 bytes: password, version, name), the player's address; writes a 1-byte reply and the player context (the slot); refuses with a failure result | `OnConnectRequest` |
| `INDICATED_CONNECT_ABORTED` 0xFFFF000F | server | the player context | `OnConnectAborted` |
| `SERVER_INFO` 0xFFFF0015 | server | the server's DPNID (the host's own slot gets it) | `OnHostIdentified` |

## The seam

[`transport.h`](transport.h) has no DirectPlay or Windows types.

- **`net::Transport`** is the session: open a host and start it, open a client and connect with a request blob,
  disconnect a connection, read a connection's figures (`ConnectionInfo`: round trip, and bytes sent and received
  with and without reliability), send reliably or unreliably (`SendTo`, `SendToServer`; unused by the game today),
  close, and `Poll`. Connections are `net::ConnectionId`. Results are HRESULT-like, and failures name their text for
  `m_lastErrorText`, as the original's did.
- **`net::LanDiscovery`** is separate from the session: one server's ping or status query, or a LAN broadcast.
  GameNetworkingSockets has no LAN discovery, and GameSpy's listing (`gamespy*.cpp`) stays apart as well. With
  DirectPlay, discovery shares the client object, as in the original.
- **Events** go to `C_NetGame` methods (the "session transport's events" block in `net_game.h`): `OnConnectComplete`,
  `OnServerData`, `OnSessionTerminated`, `WantsHostAnswers`/`OnHostAnswer`, `OnHostsQuery`, `OnConnectRequest`,
  `OnConnectAborted`, `OnPlayerJoined`, `OnOwnPlayerJoined`, `OnPlayerLeft`, `OnPlayerData`, `OnHostIdentified`,
  `OnTransportError`. A per-connection `void *context` (the player's slot) is set by `OnConnectRequest` and handed
  back with that connection's events. A peer's address is a `net::PeerAddress` that is read when the game asks, at
  the point where the original read it.
- **Threading.** Events are delivered one at a time. DirectPlay delivers them on its worker threads, as before, and
  the handlers take the players' lock as they always did. A transport that is polled (GameNetworkingSockets) delivers
  them from `Transport::Poll`. The game would call that on its own thread, from `C_NetGame::Process`, when such a
  transport exists. For DirectPlay, `Poll` does nothing and is not called yet.
- **Binding.** The methods are not virtual. The build links one implementation: today `transport_dplay8*.cpp`. Each
  `Transport` / `LanDiscovery` is a small handle on a `C_NetGame` (`C_NetGame::SessionTransport()`, `Discovery()`).
  When a second implementation arrives, a start-up choice goes inside these methods (dispatching to a backend
  object), and the game does not change. The split into three files follows the differential harness's link sets:
  each diff build links only the pieces it compares.

### The DirectPlay 8 implementation

| File | What |
|---|---|
| `transport_dplay8.h` | the handlers, `DirectPlayMissing`, `GetHostAddress`, the message translators, `CreateAddresses` |
| `transport_dplay8.cpp` | the running session: `HostOpen`, `ClientOpen`, `CloseHost`, `CloseClient`, `Disconnect`, the connection figures, sending, `Poll` |
| `transport_dplay8_setup.cpp` | hosting, the client, `Connect`, LAN discovery, the addresses, `ClientMessageHandler`/`ServerMessageHandler`, the client's message translator (0x00722550's DirectPlay half) |
| `transport_dplay8_server.cpp` | the server's message translator (0x00726470's DirectPlay half) |

Each translator does only DirectPlay's part of a message: the structure's fields, `GetClientInfo`, the buffers
DirectPlay hands back (`operator new` before the event, `operator delete` on `RETURN_BUFFER`), and the handler's
result. The game's part (slots, names, CD keys, join status, server entries) is in the events, in `net_messages.cpp`
(server) and `net_session.cpp` (client).

Two allocations moved slightly. `CREATE_PLAYER`'s player-info buffer is now freed after the event returns; before,
it was freed inside the players' lock, after the name was copied. Nothing observes the difference. The
`INDICATE_CONNECT` reply byte is still allocated first, as before.

## Later: the native DirectPlay 8 protocol

The native implementation replaces `transport_dplay8*.cpp` (or becomes the second backend behind the same
methods). It speaks the wire protocol to original 1.12 clients and servers. It is built from Microsoft's Open
Specifications:

- **[MC-DPL8CS] DirectPlay 8 Protocol: Core and Service Providers.** Session connect, connect info and its
  acknowledgement, player and session messages, connect failure with reply data, destroy player, terminate session.
- **[MC-DPL8R] DirectPlay 8 Protocol: Reliable.** The datagram layer under the core: connection handshake
  (CONNECT / CONNECTED), sequencing, acknowledgements and retries, keep-alives, disconnect, round-trip measurement.
- **[MC-DPLHP] DirectPlay 8 Protocol: Host and Port Enumeration.** EnumQuery / EnumResponse with application data
  (the game's 4-byte request and its bit-stream answer), and the round trip.
- Voice ([MC-DPLVP]) is out of scope (plan decision 2). The native transport refuses or ignores an original peer's
  voice traffic without disturbing the session.

What the game needs from it, in terms of the seam:

1. **Host.** Listen on UDP `p`. Answer enumeration queries through `OnHostsQuery`, only when the game wants to
   answer (a mission running). Accept connections: hand the connect data (the 0x54-byte `S_JoinRequest`) to
   `OnConnectRequest`, and send its 1-byte reply in the accept or the refusal. Learn the client's name from its
   player info (`OnPlayerJoined`). Raise `OnPlayerLeft` on disconnect or timeout, and `OnConnectAborted` when an
   accepted connection never completes. Report the host's own player (`OnOwnPlayerJoined`, `OnHostIdentified`).
   `Disconnect` destroys a player.
2. **Client.** Connect with the same timings `SessionCaps` set: 2 s per attempt, retried for ever, keep-alive after
   4 s idle. Send the player's name and the join request. Raise `OnConnectComplete` with the result and the reply
   byte, and `OnSessionTerminated` when the host ends the session or drops the connection.
3. **Figures.** The round trip for each connection (the scores' ping) and byte counters (the bandwidth display).
4. **Discovery.** EnumQuery to one host (once, 1 s) or broadcast on the LAN (until cancelled), with the 4-byte
   request; each EnumResponse becomes `OnHostAnswer` (session name in UTF-16, sender address, data, round trip).
5. **Not needed.** Groups, peer-to-peer, DPNSVR (the game hosts with `DPNSESSION_NODPNSVR`; clients always name the
   port), lobbies, data sent through DirectPlay (the game's data uses `C_NetTransport`), and voice.

Verification follows the plan: the native transport against Windows' own `dpnet.dll` as host and as client, with
the 32-bit game, comparing traffic with `_re/tools/ds_packets.py`, `ds_relay.py` and `ds_compare.py`.

**Text.** DirectPlay's strings are UTF-16. The seam still passes `wchar_t` (2 bytes on Windows). The plan's
`char16_t` change belongs with the 64-bit text work.

## Later: GameNetworkingSockets

The game's events and the transport's methods stay the same. `HSteamNetConnection` replaces DPNID. The connection's
user data holds the slot. Connect-request data and its 1-byte reply map onto the first reliable messages after the
connection status change. `Poll` runs `RunCallbacks` and receives on the game thread. `LanDiscovery` needs its own
small UDP broadcast, or GameSpy's LAN browser. Moving the game's data (`C_NetTransport`) onto it is a separate step.
