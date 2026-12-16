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

## The native DirectPlay 8 protocol

A second implementation of the same methods. It speaks DirectPlay 8's wire protocol itself, so the game and the DS
network without `dpnet.dll`. That is needed on Linux, macOS and FreeBSD, and in the POSIX-mode Windows build. It was
built from Microsoft's Open Specifications:

- **[MC-DPL8R] Reliable.** The datagram layer: CONNECT / CONNECTED, sequencing, selective acknowledgements and
  retries, keep-alives, disconnect, round trip.
- **[MC-DPL8CS] Core and Service Providers.** Connect info and its acknowledgement, connect failure with reply data,
  terminate session.
- **[MC-DPLHP] Host and Port Enumeration.** EnumQuery and EnumResponse with the game's application data.

### Choosing it

`transport_backends.h` defines `NET_TRANSPORT_NATIVE` as `LS3D_PORTABLE` (x64 or POSIX builds). In those builds
`Transport` and `LanDiscovery` dispatch (`transport_select.cpp`) to `NativeTransport`/`NativeDiscovery` or to
`DirectPlay8Transport`/`DirectPlay8Discovery`. The choice is made once, from the command line:
`-nettransport=native` or `-nettransport=dplay8`. The default is native on POSIX and DirectPlay on Windows. The
32-bit build aliases `DirectPlay8Transport = Transport`, and its code is unchanged: the objects of both programs
compare equal with the pre-change build (disassembly and data, 277 game and 272 DS objects).

### Files

| File | What |
|---|---|
| `transport_native_protocol.{h,cpp}` | `net::dp8::Endpoint`: one UDP socket, its links (handshake, DFRAMEs, SACKs, retries, fragments of 1024 bytes, keep-alives, disconnect) and enumeration frames. No game knowledge. |
| `transport_native.{h,cpp}` | The engine: a host endpoint and a client endpoint, the core messages, the name table, enumeration timers, the event queue, the trace. `NativeTransport` and `NativeDiscovery` wrap it. |
| `_re/tools/dp8_packets.py` | Decodes the native trace (and `ds_relay.py` logs) into frames and core messages. |

### Threads and events

A worker thread runs every 4 ms under one lock: it receives on both endpoints, runs their timers and sends
enumeration rounds. Events are queued with their side (host or client) and the side's generation. `Poll`, called
from the game loop (`app.cpp`), runs them on the game's thread. It drops events from an older generation (a host
closed or a client reconnected since), and applies the role filters DirectPlay's handlers apply. `StartHost` raises
`OnOwnPlayerJoined` synchronously, as DirectPlay does.

### Interoperability notes

- **Name table.** The server is DPNID index 1 version 2, the client index 2 version 3, as `dpnet.dll` does it
  (DPNID = ((version << 20) | index) ^ instance.Data1). The entry flags are dpnet's own: server 0x402, client 0x200.
- **CONNECT_INFO.** The application GUIDs follow 12 dwords after the packet type (instance at +48, application at
  +64). The client sends the EX form with the 0x54-byte `S_JoinRequest` as its connect data.
- **Enumeration.** A `dpnet.dll` client sends one query per network adapter, each from its own address, so the same
  query arrives several times within a few milliseconds. The native host answers a source port and payload once in
  250 ms; without that, an original client listed the server five times. The native client broadcasts to
  255.255.255.255 and to each local address's /24 broadcast. 255.255.255.255 leaves through one interface only, and
  the original DS listens on one address. A host's query (ENTER SERVER IP) is sent once and answered for 1 s; a LAN
  search repeats every 1.5 s until cancelled.
- **Voice.** Off (plan decision 2). The native server advertises no voice in its query answer, and the native client
  starts no voice client. If an original client still sends a voice connect (USER_2 0x51), the host answers
  CONNECTREFUSE with DVERR_NOTHOSTING. That path has not been exercised: no original client tried voice in the tests.
- **Trace.** `HD2_NET_TRACE=<file>` writes every datagram as a JSON line. Read it with
  `python _re/tools/dp8_packets.py <file>`.

### Tested (2026-12-16, x64 MSVC builds, one Windows 11 machine)

| Server | Client | Result |
|---|---|---|
| x64 DS, native | original 1.12 client (`dpnet.dll`) | Listed once in the LAN list; joined, player setup, spawned in Africa1 deathmatch, walked and fired through warm-up and into the round, left with EXIT TO MAIN MENU (END_STREAM both ways). |
| original 1.12 DS (`dpnet.dll`) | x64 game, native | Found by LAN search with its name; joined, spawned, walked and fired, left cleanly. |

The traces matched `dpnet.dll`'s own frames: handshake, keep-alive every 4 s, SACK per reliable frame, the same
END_STREAM exchange on leaving. Not yet tested: a full round to its end, more than one client, a kick from the
server, packet loss, a POSIX build, and the 32-bit port's DS as the server.

### Not needed

Groups, peer-to-peer, DPNSVR (the game hosts with `DPNSESSION_NODPNSVR`; clients always name the port), lobbies,
data sent through DirectPlay (the game's data uses `C_NetTransport`), and voice.

**Text.** DirectPlay's strings are UTF-16. The seam still passes `wchar_t`; the native transport converts
explicitly, so it is correct with 4-byte `wchar_t` too.

## Later: GameNetworkingSockets

The game's events and the transport's methods stay the same. `HSteamNetConnection` replaces DPNID. The connection's
user data holds the slot. Connect-request data and its 1-byte reply map onto the first reliable messages after the
connection status change. `Poll` runs `RunCallbacks` and receives on the game thread. `LanDiscovery` needs its own
small UDP broadcast, or GameSpy's LAN browser. Moving the game's data (`C_NetTransport`) onto it is a separate step.
