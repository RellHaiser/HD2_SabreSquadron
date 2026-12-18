// The network game's messages (part 10d-v): the server's DirectPlay messages (players joining and leaving, the
// hosts' queries, the connections asked for, data), the game messages C_GameApp queues and sends (SendGameMessage,
// PostCommand), a soldier's state in a message. See net_game.h, game/game_app.h.
#include "common/crt.h"
#include "common/win_shim.h"
#include "net/sockets.h"
#if !LS3D_POSIX
#include <mmsystem.h>
#endif

#include "net/net_game.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <list>

#include "game/actors_module.h"
#include "game/game.h"
#include "game/game_app.h"
#include "game/game_texts.h"
#include "game/human.h"
#include "game/items.h"
#include "game/item_defs.h"
#include "game/module.h"
#include "game/pending.h"
#include "game/profile.h"
#include "game/soldier.h"
#include "game/text_box.h"
#include "ls3d/i3d.h"
#include "net/net_channel.h"
#include "net/net_transport.h"
#include "net/transport_backends.h"

namespace {

// `name` with the lowest free number (2 and up) appended (the players locked by the caller or not, as the callers).
void AppendFreeNumber(C_NetGame &net, char *name, int number)
{
    if (number > 1)
        std::strcat(name, C_fstr("%i", number).c_str());
    (void)net;
}

// A player's slot freed (no connection, no name).
void ClearSlot(S_NetPlayerState &player)
{
    player.connection = 0;
    player.name[0] = 0;
}

// The direction a frame's z axis gives, normalised as the game's inline copies (the sum's order given: the players'
// places (game message 5) add x, y, z; the whole game's (0x15) y and z, then x).
S_vector Unit(float x, float y, float z, bool zFirst)
{
    const float sq = zFirst ? (z * z + y * y) + x * x : (x * x + y * y) + z * z;
    if (std::fabs(sq - 1.0f) < 1e-8f)
        return S_vector(x, y, z);
    if (!(sq < 1e-8f)) {
        const float k = 1.0f / std::sqrt(sq);
        return S_vector(x * k, y * k, k * z);
    }
    if (x != 0.0f)
        return S_vector(x >= 0.0f ? 1.0f : -1.0f, y, z);
    if (z != 0.0f)
        return S_vector(x, y, z >= 0.0f ? 1.0f : -1.0f);
    return S_vector(x, y >= 0.0f ? 1.0f : -1.0f, z);
}

void WriteFloat(C_BitStream *stream, float value)
{
    uint32_t bits;
    std::memcpy(&bits, &value, sizeof bits);
    stream->WriteBits(bits, 32);
}

// A human's place and facing (its frame's world position, its z axis).
void WritePlace(C_BitStream *stream, const C_Human *human, bool zFirst)
{
    if (!human) {
        // Fix: a player without a human (spectating, joining) sends zeros (the original read null).
        for (int i = 0; i < 6; ++i)
            WriteFloat(stream, 0.0f);
        return;
    }
    const S_matrix &m = human->GetFrame()->GetMatrix();
    WriteFloat(stream, m(3).x);
    WriteFloat(stream, m(3).y);
    WriteFloat(stream, m(3).z);
    const S_vector dir = Unit(m(2).x, m(2).y, m(2).z, zFirst);
    WriteFloat(stream, dir.x);
    WriteFloat(stream, dir.y);
    WriteFloat(stream, dir.z);
}

// The messages SendGameMessage / PostCommand queue (the original's lists at 0x0097ca00 / 0x0097c9f0).
struct S_QueuedGameMessage {
    int type;
    intptr_t a;
    int b;
    int to;
};
struct S_QueuedCommand {
    intptr_t a;
    intptr_t b;
    int command;
};
std::list<S_QueuedGameMessage> g_gameMessages;
std::list<S_QueuedCommand> g_commands;

}  // namespace

// ---- a soldier's state ----------------------------------------------------------------------------------------------

namespace {

void WriteItem(C_BitStream *stream, const S_SoldierItem &item)       // 0x00727820
{
    stream->WriteBits(static_cast<uint32_t>(item.uid), 16);
    stream->WriteBits(static_cast<uint32_t>(item.typeId), 16);
    stream->WriteBits(static_cast<uint32_t>(item.present), 8);
}

void ReadItem(C_BitStream *stream, S_SoldierItem &item)               // 0x007277f0
{
    item.uid = static_cast<int16_t>(stream->ReadBits(16));
    item.typeId = static_cast<int16_t>(stream->ReadBits(16));
    item.present = static_cast<int16_t>(stream->ReadBits(8));
}

}  // namespace

void NetWriteSoldierState(C_NetMessage *msg, S_SoldierState &state, bool itemsOnly)
{
    if (!itemsOnly) {
        msg->WriteString(state.name.c_str());
        msg->WriteBits(static_cast<uint32_t>(state.team), 1);
        // (-1 goes as all bits set: stored so in the state.)
        if (state.profileIndex == -1)
            state.profileIndex = 0xFF;
        msg->WriteBits(static_cast<uint32_t>(state.profileIndex), 8);
        if (state.spawnZone == -1)
            state.spawnZone = 0x3FF;
        msg->WriteBits(static_cast<uint32_t>(state.spawnZone), 10);
        msg->WriteBits(state.spectating, 1);
        msg->WriteBits(state.vip, 1);
        msg->WriteBits(static_cast<uint32_t>(state.health), 10);
    }
    WriteItem(msg, state.head);
    WriteItem(msg, state.uniform);
    WriteItem(msg, state.backpack);
    WriteItem(msg, state.longGun);
    WriteItem(msg, state.hands);
    msg->WriteBits(static_cast<uint32_t>(state.belt.size()), 8);
    for (const S_SoldierItem &item : state.belt)
        WriteItem(msg, item);
    msg->WriteBits(static_cast<uint32_t>(state.backpackContents.size()), 8);
    for (const S_SoldierItem &item : state.backpackContents)
        WriteItem(msg, item);
    if (!itemsOnly) {
        // The load: 256 bits.
        uint32_t words[8];
        std::memcpy(words, &state.load, sizeof words);
        for (uint32_t word : words)
            msg->WriteBits(word, 32);
    }
}

void NetReadSoldierState(C_NetMessage *msg, S_SoldierState &state, bool itemsOnly)
{
    if (!itemsOnly) {
        char name[256];
        msg->ReadString(name, 0xFF);
        state.name = name;
        state.team = static_cast<int>(msg->ReadBits(1));
        state.profileIndex = static_cast<int>(msg->ReadBits(8));
        state.spawnZone = static_cast<int>(msg->ReadBits(10));
        state.spectating = msg->ReadBits(1) != 0;
        state.vip = msg->ReadBits(1) != 0;
        state.health = static_cast<int>(msg->ReadBits(10));
    }
    ReadItem(msg, state.head);
    ReadItem(msg, state.uniform);
    ReadItem(msg, state.backpack);
    ReadItem(msg, state.longGun);
    ReadItem(msg, state.hands);
    for (std::vector<S_SoldierItem> *list : {&state.belt, &state.backpackContents}) {
        const auto count = static_cast<int>(msg->ReadBits(8));
        for (int i = 0; i < count; ++i) {
            S_SoldierItem item;
            ReadItem(msg, item);
            list->push_back(item);
        }
    }
    if (!itemsOnly) {
        uint32_t words[8];
        for (uint32_t &word : words)
            word = msg->ReadBits(32);
        std::memcpy(&state.load, words, sizeof words);
    }
}

// ---- the game messages' streams -------------------------------------------------------------------------------------

C_BitStream *C_NetGame::BeginGameMessage(int to, int id, bool reliable)
{
    C_NetMessage *msg;
    if (!reliable && (g_gameRole & GAME_ROLE_SERVER))
        msg = &m_unreliable;
    else
        msg = to ? &m_direct : &m_messages[0];
    msg->m_channel = 0;
    msg->m_pending = 1;
    msg->m_target = to;
    msg->m_unreliable = !reliable;
    msg->WriteBits(NET_MESSAGE_GAME, 5);
    msg->m_type = NET_MESSAGE_GAME;
    msg->WriteBits(static_cast<uint32_t>(id), 32);
    return msg;
}

C_BitStream *C_NetGame::BeginCommand(int id)
{
    return BeginGameMessage(0, id, false);
}

C_BitStream *C_NetGame::BeginReply(int to, int id)
{
    return BeginGameMessage(to, id, true);
}

// ---- the server's session events (net/transport.h; the cases of HandleServerMessage 0x00726470 (DS 0x0077e120),
// whose DirectPlay half is net/transport_dplay8_server.cpp) ----------------------------------------------------------

void C_NetGame::OnPlayerJoined(net::ConnectionId connection, void *context, const wchar_t *playerName)
{
    // A player connected: its slot (INDICATE_CONNECT's) given its DirectPlay id and name (made unique), its link.
    C_NetGame *net = this;
    const auto slot = static_cast<size_t>(reinterpret_cast<intptr_t>(context));
    net->m_playersLock.Enter();
    S_NetPlayerState &player = net->m_players[slot];
    player.connection = static_cast<int>(connection);
    char name[0x34];
    if (g_gameProfile.UsesUnicodeFont() || HasCjkCharacters(reinterpret_cast<const uint16_t *>(playerName)))
        NetWideToUtf8(name, playerName, 0x32);
    else
        NetWideToAnsi(name, playerName, 0x32);
    const int number = net->FindFreeNameNumber(name, 1);
    std::strcpy(player.name, name);
    AppendFreeNumber(*net, player.name, number);
    player.activityTime = timeGetTime();
    player.admin = false;
    player.link = new C_NetConnection(static_cast<int>(slot), player.address, &net->m_transport->m_socket);
    player.stats = S_NetStats();
    net->m_playersLock.Leave();
    net->m_transport->Add(player.link);
}

void C_NetGame::OnOwnPlayerJoined(net::ConnectionId connection)
{
    // The server's own player (a playing server): a slot of its own at the end.
    if (g_gameRole & GAME_ROLE_CLIENT_TEST) {
        S_NetPlayerState own;
        own.connection = static_cast<int>(connection);
        m_playersLock.Enter();
        m_players.push_back(own);
        m_playersLock.Leave();
    }
}

void C_NetGame::OnPlayerLeft(net::ConnectionId connection)
{
    // A player gone: its link, its key check; told to the others.
    C_NetGame *net = this;
    const net::ConnectionId id = connection;
    net->m_playersLock.Enter();
    size_t slot = 0;
    for (; slot < net->m_players.size(); ++slot) {
        if (static_cast<net::ConnectionId>(net->m_players[slot].connection) == id)
            break;
    }
    if (slot < net->m_players.size()) {
        S_NetPlayerState &player = net->m_players[slot];
        if (player.link) {
            // (g_netGame's transport, as the original's absolute address.)
            g_netGame.m_transport->Remove(player.link);
            delete player.link;
            player.link = nullptr;
        }
        g_netGame.DropKeyQuery(player.keyQuery);
        player.keyQuery = -1;
    }
    net->m_playersLock.Leave();
    if (GetGame() && slot != net->m_players.size())
        GetGameApp()->SendGameMessage(2, 0, static_cast<intptr_t>(id), 0, false);
}

long C_NetGame::OnHostsQuery(const void *data, uint32_t size, void **response, uint32_t *responseSize)
{
    // A search's, ping's or status query's answer (a mission running): the request, the map, the version, the
    // rules; a status query's: the status.
    C_NetGame *net = this;
    if (!GetGame() || GetGame()->GetMissionTime() <= 99)
        return -1;
    // Fix (1.12-improved, N8): the request is read only if the query has its 4 bytes (the original read it
    // whatever its size, from anyone on the network).
    if (!data || size < sizeof(int))
        return -1;
    void *buffer = operator new(1000);
    C_GrowingBitStream stream;
    stream.Attach(buffer, 0x1F40);
    const int request = *static_cast<const int *>(data);
    stream.WriteBits(static_cast<uint32_t>(request), 2);
    stream.WriteString(g_gameProfile.m_mpSettings->GetCurrentMap()->GetName());
    stream.WriteBits(static_cast<uint32_t>(g_versionMinor), 8);
    stream.WriteBits(static_cast<uint32_t>(g_versionMajor), 8);
    const S_MultiplayerSettings &settings = *g_gameProfile.m_mpSettings;
    stream.WriteBits(static_cast<uint32_t>(settings.gameType), 3);
    stream.WriteBits(settings.dedicated, 1);
    stream.WriteBits(static_cast<uint32_t>(settings.maxClients), 6);
    stream.WriteBits(static_cast<uint32_t>(net->CountPlayers()), 6);
    stream.WriteBits(settings.password.Size() != 0, 1);
    stream.WriteBits(static_cast<uint32_t>(settings.unknown174 == 1 ? settings.port : 0x7B4F), 16);
#if NET_TRANSPORT_NATIVE
    // (No voice over the native transport: none offered.)
    stream.WriteBits(settings.unknown178 != 0 && net::TransportCarriesVoice(), 1);
#else
    stream.WriteBits(settings.unknown178 != 0, 1);
#endif
    stream.WriteBits(2, 2);
    if (request == 1) {
        S_ServerStatus status;
        net->FillServerStatus(&status);
        status.Write(&stream);
    }
    *response = buffer;
    *responseSize = static_cast<uint32_t>(stream.ByteSize() + 1);
    return 0;
}

long C_NetGame::OnConnectRequest(const void *data, uint32_t size, const net::PeerAddress &address, uint8_t *reply,
                                 void **context)
{
    // A connection asked for: the version, the room, the password; a slot (a free one reused, else one more);
    // GameSpy's listing: the CD key checked. The reply's byte: the refusal, or the slot (the transport's session
    // bit at 0x80).
    C_NetGame *net = this;
    const auto *request = static_cast<const S_JoinRequest *>(data);
    const S_MultiplayerSettings &settings = *g_gameProfile.m_mpSettings;
    if (!request || size != sizeof(S_JoinRequest) || request->versionMajor != g_versionMajor ||
        request->versionMinor != g_versionMinor || request->unknown1C == 1) {
        *reply = NET_JOIN_BAD_VERSION;
        return -1;
    }
    // Fix (1.12-improved, N8): the password and name, copied with their ends (the original used them with
    // strcmp / strcpy as sent, unterminated if the joiner filled them).
    S_JoinRequest terminated = *request;
    terminated.password[sizeof terminated.password - 1] = 0;
    terminated.name[sizeof terminated.name - 1] = 0;
    request = &terminated;
    if (settings.maxClients <= net->CountPlayers()) {
        *reply = NET_JOIN_FULL;
        return -1;
    }
    net->m_playersLock.Enter();
    if (settings.password.Size() != 0 && std::strcmp(settings.password.c_str(), request->password) != 0) {
        net->m_playersLock.Leave();
        *reply = NET_JOIN_BAD_PASSWORD;
        return -1;
    }
    S_NetPlayerState fresh;
    fresh.connection = -1;
    size_t slot = 0;
    for (; slot < net->m_players.size(); ++slot) {
        if (net->m_players[slot].connection == 0 && !net->m_players[slot].left)
            break;
    }
    if (slot < net->m_players.size()) {
        net->m_players[slot] = fresh;
    } else {
        if (net->m_players.size() == 32) {
            net->m_playersLock.Leave();
            *reply = NET_JOIN_FULL;
            return -1;
        }
        slot = net->m_players.size();
        net->m_players.push_back(fresh);
    }
    S_NetPlayerState &player = net->m_players[slot];
    player.address = address.Read();
    if (settings.unknown174 != 1) {
        player.keyQuery = -1;
        net->m_playersLock.Leave();
        *context = reinterpret_cast<void *>(static_cast<intptr_t>(slot));
        *reply = static_cast<uint8_t>((net->m_transport->m_session & 0xFF) << 7 | slot);
        return 0;
    }
    // The CD key: a good check of that name from that address (taken: 7, the slot's), in use: 6, none: 5.
    char name[0x34 + 16];
    std::strcpy(name, request->name);
    net->LockPlayers();
    const int number = net->FindFreeNameNumber(name, 1);
    net->UnlockPlayers();
    AppendFreeNumber(*net, name, number);
    for (int i = 0; i < 100; ++i) {
        S_KeyQuery &query = net->m_keyQueries[i];
        if (query.address != player.address || std::strcmp(query.name, name) != 0)
            continue;
        bool good = false;
        if (query.state == KEY_GOOD) {
            query.state = KEY_KEPT;
            player.keyQuery = i;
            good = true;
        }
        if (query.state == KEY_IN_USE) {
            ClearSlot(player);
            *reply = NET_JOIN_KEY_IN_USE;
            net->m_playersLock.Leave();
            return -1;
        }
        if (good) {
            net->m_playersLock.Leave();
            *context = reinterpret_cast<void *>(static_cast<intptr_t>(slot));
            *reply = static_cast<uint8_t>((net->m_transport->m_session & 0xFF) << 7 | slot);
            return 0;
        }
        // (Not checked yet or refused: a bad key, as the original; the checks after it are not looked at.)
        break;
    }
    ClearSlot(player);
    *reply = NET_JOIN_BAD_CD_KEY;
    net->m_playersLock.Leave();
    return -1;
}

void C_NetGame::OnConnectAborted(void *context)
{
    m_playersLock.Enter();
    const auto slot = static_cast<size_t>(reinterpret_cast<intptr_t>(context));
    S_NetPlayerState &player = m_players[slot];
    ClearSlot(player);
    if (player.link) {
        m_transport->Remove(player.link);
        delete player.link;
    }
    m_playersLock.Leave();
}

void C_NetGame::OnPlayerData(net::ConnectionId, void *context, const void *data, uint32_t size)
{
    // (1.12-improved: the sender's slot is kept with the data, so the commands can check who sent them.)
    if (size != 0)
        QueueReceived(data, static_cast<int>(size), static_cast<uint32_t>(reinterpret_cast<uintptr_t>(context)) | 0x80,
                      static_cast<int>(reinterpret_cast<intptr_t>(context)));
}

void C_NetGame::OnHostIdentified(net::ConnectionId connection)
{
    if (g_gameRole & GAME_ROLE_SERVER)
        m_players[static_cast<size_t>(g_localPlayerSlot)].connection = static_cast<int>(connection);
}

// ---- the game messages ----------------------------------------------------------------------------------------------

void C_GameApp::SendGameMessage(int type, int to, intptr_t a, int b, bool reliable)
{
    if (!reliable) {
        // Queued (locked unless a local game) until a reliable call sends them.
        if ((g_gameRole & GAME_ROLE_LOCAL) != GAME_ROLE_LOCAL)
            EnterCriticalSection(&m_commandLock);
        g_gameMessages.push_back({type, a, b, to});
        if ((g_gameRole & GAME_ROLE_LOCAL) != GAME_ROLE_LOCAL)
            LeaveCriticalSection(&m_commandLock);
        return;
    }
    while (!g_gameMessages.empty()) {
        const S_QueuedGameMessage queued = g_gameMessages.front();
        g_netGame.Process(1000, false);
        auto *msg = static_cast<C_NetMessage *>(g_netGame.BeginReply(queued.to, queued.type));
        const intptr_t value = queued.a;
        switch (queued.type) {
        case 0: {
            // The join data: the session's ids, the rules, the map, the players (their names, teams, ranks).
            msg->WriteBits(GetGameApp()->m_randomId, 32);
            msg->WriteBits(static_cast<uint32_t>(g_netGame.m_unknown448), 32);
            g_gameProfile.m_mpSettings->WriteRules(msg);
            g_gameProfile.m_mpSettings->WriteCurrentMap(msg);
            const S_NetPlayerState *players = g_netGame.LockPlayers();
            const int count = g_netGame.GetPlayerCount();
            int named = 0;
            for (int i = 0; i < count; ++i)
                named += players[i].name[0] != 0;
            msg->WriteBits(static_cast<uint32_t>(named), 8);
            for (int i = 0; i < count; ++i) {
                const S_NetPlayerState &player = players[i];
                if (!player.name[0])
                    continue;
                msg->WriteString(player.name);
                int team = player.team;
                if (g_gameProfile.m_mpSettings->gameType == MP_GAME_DEATHMATCH && player.human) {
                    const C_Item *uniform = player.human->GetContainer(ITEM_CONTAINER_UNIFORM)->GetItem();
                    team = (!uniform || uniform->GetDef()->GetTeam() != SIDE_ALLIES) ? 0 : 1;
                }
                msg->WriteBits(static_cast<uint32_t>(team), 2);
                msg->WriteBits(static_cast<uint32_t>(player.stats[NET_STAT_RANK]), 5);
            }
            g_netGame.UnlockPlayers();
            break;
        }
        case 2: {
            // A player left (told locally too).
            const int slot = g_netGame.FindPlayer(static_cast<int>(value));
            if (g_netGame.GetPlayerName(slot)) {
                const C_str text = g_texts.Get(0x22CB);
                const C_fstr line("%s %s", g_netGame.GetPlayerName(g_netGame.FindPlayer(static_cast<int>(value))),
                                  text.c_str());
                GetGameApp()->PrintMessage(line.c_str());
            }
            GetGame()->OnPlayerLeft(static_cast<int>(value));
            msg->WriteBits(static_cast<uint32_t>(value), 32);
            break;
        }
        case 0x13:
            msg->WriteBits(static_cast<uint32_t>(value), 32);
            break;
        case 3: {
            // A player spawned: its slot, place, facing, soldier state, stats (the block freed).
            auto *pending = reinterpret_cast<S_PendingSpawn *>(value);
            auto *spawn = &pending->pos.x;
            S_SoldierState *state = pending->state;
            int *stats = pending->stats;
            const int slot = pending->slot;
            g_netGame.SetPlayerTeam(slot, state->team, false);
            g_netGame.SetPlayerTeam(slot, state->team, true);
            msg->WriteBits(static_cast<uint32_t>(slot), 32);
            msg->WriteQuantized(spawn, msg->GetSender(-1), 7);
            msg->WriteDirection3D(*reinterpret_cast<const S_vector *>(&pending->dir), -1);
            NetWriteSoldierState(msg, *state, false);
            msg->WriteBits(static_cast<uint32_t>(stats[0]), 10);
            for (int index : {2, 1, 3, 4, 5, 6, 7, 8, 9, 11, 10})
                msg->WriteBits(static_cast<uint32_t>(stats[index]), 7);
            delete state;                           // (Fix: destroyed; the original only frees it)
            operator delete(stats);
            _aligned_free(spawn);
            break;
        }
        case 4: {
            // A chat line.
            const auto *line = reinterpret_cast<const char *>(value);
            msg->WriteBits(*reinterpret_cast<const uint32_t *>(line + 0x104), 32);
            msg->WriteBits(*reinterpret_cast<const uint32_t *>(line + 0x108), 32);
            msg->WriteBits(static_cast<uint8_t>(line[0x10C]), 1);
            msg->WriteString(line);
            operator delete(const_cast<char *>(line));
            break;
        }
        case 5: {
            // The players' places (the last first).
            const S_NetPlayerState *players = g_netGame.LockPlayers();
            const int count = g_netGame.GetPlayerCount();
            if (count != 0) {
                msg->WriteBits(static_cast<uint32_t>(count), 32);
                for (int i = count - 1; i >= 0; --i)
                    WritePlace(msg, players[i].human, false);
            }
            g_netGame.UnlockPlayers();
            break;
        }
        case 6:
            g_gameProfile.m_mpSettings->WriteCurrentMap(msg);
            break;
        case 7:
        case 0x14:
            g_temporaryActors.WriteState(msg);
            break;
        case 8:
            g_netGame.WriteScores(msg);
            break;
        case 9: {
            // A player joined (told locally too).
            const auto *name = reinterpret_cast<const char *>(value);
            msg->WriteString(name);
            const C_str text = g_texts.Get(0x22CA);
            const C_fstr line("%s %s", name, text.c_str());
            GetGameApp()->PrintMessage(line.c_str());
            break;
        }
        case 10:
            msg->WriteBits(static_cast<uint32_t>(value), 5);
            msg->WriteBits(static_cast<uint32_t>(queued.b), 4);
            break;
        case 0xC: {
            // The teams: each named slot (6 bits) and its team (2 bits); 0x21 ends.
            const S_NetPlayerState *players = g_netGame.LockPlayers();
            for (int i = 0; i < g_netGame.GetPlayerCount(); ++i) {
                if (!players[i].name[0])
                    continue;
                msg->WriteBits(static_cast<uint32_t>(i), 6);
                msg->WriteBits(static_cast<uint32_t>(players[i].team), 2);
            }
            msg->WriteBits(0x21, 6);
            g_netGame.UnlockPlayers();
            break;
        }
        case 0xD:
            msg->WriteBits(static_cast<uint32_t>(value), 2);
            break;
        case 0xE:
            msg->WriteBits(static_cast<uint32_t>(value), 5);
            msg->WriteBits(static_cast<uint32_t>(queued.b), 2);
            break;
        case 0xF:
            msg->WriteBits(static_cast<uint32_t>(value), 5);
            msg->WriteBits(static_cast<uint32_t>(queued.b), 1);
            break;
        case 0x11:
            msg->WriteBits(static_cast<uint32_t>(value), 32);
            msg->WriteBits(static_cast<uint32_t>(queued.b), 32);
            break;
        case 0x12:
            g_gameProfile.m_mpSettings->WriteRules(msg);
            break;
        case 0x15:
            // The whole game for a joining player: every player (its id, name, human, stats, place, soldier),
            // the modules' states, the objectives; the player's join done.
            if (!value) {
                msg->WriteBits(0, 1);
            } else {
                msg->WriteBits(1, 1);
                const S_NetPlayerState *players = g_netGame.LockPlayers();
                const int count = g_netGame.GetPlayerCount();
                msg->WriteBits(static_cast<uint32_t>(count), 8);
                for (int i = 0; i < count; ++i) {
                    S_NetPlayerState &player = const_cast<S_NetPlayerState &>(players[i]);
                    msg->WriteBits(static_cast<uint32_t>(player.connection), 32);
                    msg->WriteString(player.name);
                    const int human = player.human ? player.human->GetNetId() : -1;
                    msg->WriteBits(static_cast<uint32_t>(human), 32);
                    player.stats.Write(msg);
                    if (human == -1)
                        continue;
                    WritePlace(msg, player.human, true);
                    S_SoldierState state;
                    state.profileIndex = -1;
                    state.unknown34 = -1;
                    state.unknown38 = -1;
                    state.team = -1;
                    state.spawnZone = 0x3FF;
                    state.deployed = true;
                    state.speechSet = -1;
                    player.human->GetSoldierState(state);
                    NetWriteSoldierState(msg, state, false);
                }
                g_netGame.UnlockPlayers();
                ModuleManager::BroadcastWriteState(msg);
                GetGame()->WriteObjectiveStates(msg);
                const int slot = g_netGame.FindPlayer(queued.to);
                if (slot != -1) {
                    S_NetPlayerState *all = g_netGame.LockPlayers();
                    all[slot].joinStage = 2;
                    g_netGame.UnlockPlayers();
                }
                g_netGame.m_unknown8 = true;
            }
            break;
        case 0x16:
            msg->WriteBits(static_cast<uint32_t>(value), 7);
            msg->WriteBits(static_cast<uint32_t>(queued.b), 10);
            break;
        case 0x17:
            msg->WriteBits(static_cast<uint32_t>(value), 1);
            break;
        default:
            break;
        }
        g_netGame.SendNetMessage(msg);
        g_gameMessages.pop_front();
    }
}

void C_GameApp::PostCommand(int command, intptr_t a, intptr_t b, bool flush)
{
    if (!flush) {
        if ((g_gameRole & GAME_ROLE_LOCAL) != GAME_ROLE_LOCAL)
            EnterCriticalSection(&m_commandLock);
        g_commands.push_back({a, b, command});
        if ((g_gameRole & GAME_ROLE_LOCAL) != GAME_ROLE_LOCAL)
            LeaveCriticalSection(&m_commandLock);
        return;
    }
    while (!g_commands.empty()) {
        const S_QueuedCommand queued = g_commands.front();
        C_BitStream *msg = g_netGame.BeginCommand(queued.command);
        auto *text = reinterpret_cast<char *>(queued.a);
        const auto local = static_cast<uint32_t>(g_localPlayerSlot);
        switch (queued.command) {
        case 0:
        case 1: {
            // The player's soldier (the squad's first; Fix: none sends an empty state, the original read null).
            msg->WriteBits(local, 32);
            const std::vector<S_SquadSoldier *> &soldiers = g_gameProfile.m_missionSquad->states;
            if (soldiers.empty()) {
                S_SoldierState none;
                NetWriteSoldierState(static_cast<C_NetMessage *>(msg), none, false);
            } else {
                NetWriteSoldierState(static_cast<C_NetMessage *>(msg), *soldiers[0], false);
            }
            break;
        }
        case 2:
            msg->WriteBits(local, 32);
            break;
        case 3:
            // A chat line.
            msg->WriteBits(*reinterpret_cast<const uint32_t *>(text + 0x104), 32);
            msg->WriteBits(*reinterpret_cast<const uint32_t *>(text + 0x108), 32);
            msg->WriteBits(static_cast<uint8_t>(text[0x10C]), 1);
            msg->WriteString(text);
            operator delete(text);
            break;
        case 4:
            msg->WriteBits(static_cast<uint32_t>(queued.a), 32);
            break;
        case 5:
            msg->WriteBits(local, 32);
            msg->WriteBits(static_cast<uint32_t>(queued.a), 32);
            break;
        case 6:
        case 7:
            msg->WriteBits(local, 5);
            msg->WriteString(text);
            operator delete(text);
            break;
        case 8:
            msg->WriteString(text);
            operator delete(text);
            break;
        case 9: {
            // The actors from 32 counted.
            msg->WriteBits(local, 5);
            int actors = 0;
            for (int i = 32; i < g_actorsModule.GetActorCount(); ++i)
                actors += g_actorsModule.GetActor(i) != nullptr;
            msg->WriteBits(static_cast<uint32_t>(actors), 16);
            break;
        }
        case 10:
            msg->WriteBits(static_cast<uint32_t>(queued.a), 7);
            msg->WriteBits(static_cast<uint32_t>(queued.b), 10);
            break;
        default:
            break;
        }
        g_netGame.SendNetMessage(msg);
        g_commands.pop_front();
    }
}
