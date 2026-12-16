// The native DirectPlay 8 protocol's lower half: the connections of [MC-DPL8R] and the enumeration datagrams of
// [MC-DPLHP] on one UDP socket. See net/transport_native_protocol.h. (Empty in the 32-bit Windows build, whose only
// transport is dpnet.dll: net/transport_backends.h.)
#include "common/win_shim.h"
#include "net/sockets.h"

#include "net/transport_backends.h"

#if NET_TRANSPORT_NATIVE

#include "net/transport_native_protocol.h"

#include <algorithm>
#include <chrono>
#include <cstring>

namespace net {
namespace dp8 {

uint64_t Now()
{
    using namespace std::chrono;
    return static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

uint32_t Random32()
{
    // SplitMix64, seeded from the clock and an address (the owner's lock serialises the calls).
    static uint64_t state = 0;
    if (state == 0) {
        state = static_cast<uint64_t>(std::chrono::high_resolution_clock::now().time_since_epoch().count()) ^
                static_cast<uint64_t>(reinterpret_cast<uintptr_t>(&state)) * 0x9E3779B97F4A7C15ull;
    }
    uint64_t z = (state += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return static_cast<uint32_t>(z ^ (z >> 31));
}

namespace {

SOCKET AsSocket(intptr_t s) { return static_cast<SOCKET>(s); }
constexpr intptr_t kNoSocket = -1;

// Our CFRAMEs' and DFRAMEs' timestamps: the low 32 bits of the clock.
uint32_t Timestamp(uint64_t now) { return static_cast<uint32_t>(now); }

bool Live(Link::State s) { return s == Link::State::Established || s == Link::State::Closing; }

}  // namespace

Endpoint::~Endpoint()
{
    Close();
}

bool Endpoint::Open(uint16_t port, bool broadcast)
{
    Close();
    const SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET)
        return false;
    if (broadcast) {
        int on = 1;
        setsockopt(s, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char *>(&on), sizeof on);
    }
    sockaddr_in address;
    std::memset(&address, 0, sizeof address);
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(s, reinterpret_cast<const sockaddr *>(&address), sizeof address) != 0) {
        closesocket(s);
        return false;
    }
    m_socket = static_cast<intptr_t>(s);
    return true;
}

bool Endpoint::IsOpen() const
{
    return m_socket != kNoSocket;
}

void Endpoint::Close()
{
    if (m_socket != kNoSocket) {
        closesocket(AsSocket(m_socket));
        m_socket = kNoSocket;
    }
    m_links.clear();
    m_listening = false;
}

Link *Endpoint::Find(uint32_t id)
{
    for (auto &link : m_links) {
        if (link->m_id == id)
            return link.get();
    }
    return nullptr;
}

Link *Endpoint::FindPeer(const Address &peer)
{
    for (auto &link : m_links) {
        if (link->m_peer == peer && link->m_state != Link::State::Closed)
            return link.get();
    }
    return nullptr;
}

// ---- sending ------------------------------------------------------------------------------------------------------

void Endpoint::Raw(const Address &to, const std::vector<uint8_t> &bytes)
{
    SendRaw(to, bytes.data(), bytes.size());
}

void Endpoint::SendRaw(const Address &to, const void *data, size_t size)
{
    if (m_socket == kNoSocket)
        return;
    sockaddr_in address;
    std::memset(&address, 0, sizeof address);
    address.sin_family = AF_INET;
    address.sin_port = htons(to.port);
    address.sin_addr.s_addr = to.ip;
    sendto(AsSocket(m_socket), static_cast<const char *>(data), static_cast<int>(size), 0,
           reinterpret_cast<const sockaddr *>(&address), sizeof address);
    if (m_trace)
        m_trace(m_traceContext, true, to, static_cast<const uint8_t *>(data), size);
}

// A CONNECT, CONNECTED or HARD_DISCONNECT ([MC-DPL8R] 2.2.1.1, 2.2.1.2, 2.2.1.4): 16 bytes.
void Endpoint::SendCframe(Link &link, uint8_t command, uint8_t opcode, uint8_t msgId, uint8_t rspId)
{
    std::vector<uint8_t> b;
    b.push_back(command);
    b.push_back(opcode);
    b.push_back(msgId);
    b.push_back(rspId);
    Put32(b, kProtocolVersion);
    Put32(b, link.m_sessId);
    Put32(b, Timestamp(Now()));
    Raw(link.m_peer, b);
}

// The SACK mask: bit i is the frame bNRcv + 1 + i, received out of order.
uint64_t Endpoint::SackMask(const Link &link) const
{
    uint64_t mask = 0;
    for (int i = 0; i < 63; ++i) {
        if (link.m_ahead[static_cast<uint8_t>(link.m_nextReceive + 1 + i)].present)
            mask |= uint64_t(1) << i;
    }
    return mask;
}

// The send mask: bit i is the frame `base` - 1 - i, unreliable and given up.
uint64_t Endpoint::SendMask(const Link &link, uint8_t base) const
{
    uint64_t mask = 0;
    for (const Link::Frame &f : link.m_window) {
        if (!f.dropped)
            continue;
        const uint8_t back = static_cast<uint8_t>(base - 1 - f.seq);
        if (back < 64)
            mask |= uint64_t(1) << back;
    }
    return mask;
}

void Endpoint::SendSack(Link &link)
{
    const uint64_t sack = SackMask(link);
    const uint64_t send = SendMask(link, link.m_nextSend);
    uint8_t flags = SACK_FLAGS_RESPONSE;
    if (sack & 0xFFFFFFFFu)
        flags |= SACK_FLAGS_SACK_MASK1;
    if (sack >> 32)
        flags |= SACK_FLAGS_SACK_MASK2;
    if (send & 0xFFFFFFFFu)
        flags |= SACK_FLAGS_SEND_MASK1;
    if (send >> 32)
        flags |= SACK_FLAGS_SEND_MASK2;
    std::vector<uint8_t> b;
    b.push_back(PACKET_COMMAND_CFRAME);
    b.push_back(FRAME_EXOPCODE_SACK);
    b.push_back(flags);
    b.push_back(link.m_lastWasRetry ? 1 : 0);
    b.push_back(link.m_nextSend);
    b.push_back(link.m_nextReceive);
    Put16(b, 0);
    Put32(b, Timestamp(Now()));
    if (flags & SACK_FLAGS_SACK_MASK1)
        Put32(b, static_cast<uint32_t>(sack));
    if (flags & SACK_FLAGS_SACK_MASK2)
        Put32(b, static_cast<uint32_t>(sack >> 32));
    if (flags & SACK_FLAGS_SEND_MASK1)
        Put32(b, static_cast<uint32_t>(send));
    if (flags & SACK_FLAGS_SEND_MASK2)
        Put32(b, static_cast<uint32_t>(send >> 32));
    Raw(link.m_peer, b);
    link.m_ackDue = 0;
    link.m_sendMaskDue = 0;
}

void Endpoint::Transmit(Link &link, Link::Frame &frame, bool retry, bool poll)
{
    uint8_t control = frame.control | (retry ? PACKET_CONTROL_RETRY : 0);
    const uint64_t sack = SackMask(link);
    const uint64_t send = SendMask(link, frame.seq);
    if (sack & 0xFFFFFFFFu)
        control |= PACKET_CONTROL_SACK1;
    if (sack >> 32)
        control |= PACKET_CONTROL_SACK2;
    if (send & 0xFFFFFFFFu)
        control |= PACKET_CONTROL_SEND1;
    if (send >> 32)
        control |= PACKET_CONTROL_SEND2;
    std::vector<uint8_t> b;
    b.push_back(static_cast<uint8_t>(frame.command | (poll ? PACKET_COMMAND_POLL : 0)));
    b.push_back(control);
    b.push_back(frame.seq);
    b.push_back(link.m_nextReceive);
    if (control & PACKET_CONTROL_SACK1)
        Put32(b, static_cast<uint32_t>(sack));
    if (control & PACKET_CONTROL_SACK2)
        Put32(b, static_cast<uint32_t>(sack >> 32));
    if (control & PACKET_CONTROL_SEND1)
        Put32(b, static_cast<uint32_t>(send));
    if (control & PACKET_CONTROL_SEND2)
        Put32(b, static_cast<uint32_t>(send >> 32));
    if (frame.control & PACKET_CONTROL_KEEPALIVE_OR_CORRELATE)
        Put32(b, link.m_sessId);                    // a 1.5+ keep-alive's payload ([MC-DPL8R] 2.2.2 dwSessID)
    b.insert(b.end(), frame.payload.begin(), frame.payload.end());
    Raw(link.m_peer, b);
    frame.sentAt = Now();
    link.m_ackDue = 0;                              // the acknowledgement went with it
    if (send)
        link.m_sendMaskDue = 0;
}

uint32_t Endpoint::RetryTimeout(const Link &link, uint32_t retries) const
{
    // [MC-DPL8R] 3.1.2.5: 2.5 round trips and the delayed acknowledgement; linear for the 2nd and 3rd retries,
    // exponential from the 4th; at most 5 s.
    const double base = std::max(50.0, 2.5 * link.m_rtt + kDelayedAckMs);
    double timeout = base;
    if (retries == 2)
        timeout = 2 * base;
    else if (retries == 3)
        timeout = 3 * base;
    else if (retries >= 4)
        timeout = 3 * base * double(1u << std::min(retries - 3, 5u));
    return static_cast<uint32_t>(std::min(timeout, double(kMaxRetryMs)));
}

void Endpoint::Pump(Link &link)
{
    const uint64_t now = Now();
    while (!link.m_queue.empty() && link.m_window.size() < kWindow) {
        Link::Message m = std::move(link.m_queue.front());
        link.m_queue.pop_front();
        Link::Frame f;
        f.seq = link.m_nextSend++;
        f.command = static_cast<uint8_t>(PACKET_COMMAND_DATA | m.command);
        f.control = m.control;
        f.payload = std::move(m.data);
        f.deadline = now + RetryTimeout(link, 0);
        if (f.command & PACKET_COMMAND_RELIABLE)
            link.bytesSentReliable += static_cast<uint32_t>(f.payload.size());
        else
            link.bytesSentUnreliable += static_cast<uint32_t>(f.payload.size());
        link.m_window.push_back(std::move(f));
        // An acknowledgement asked for at the end of a burst.
        Transmit(link, link.m_window.back(), false, link.m_queue.empty());
    }
}

bool Endpoint::Send(Link &link, const void *data, size_t size, uint8_t command)
{
    if (!(link.m_state == Link::State::Established ||
          (link.m_state == Link::State::Closing && !link.m_endStreamQueued)))
        return false;
    command &= PACKET_COMMAND_RELIABLE | PACKET_COMMAND_USER_1 | PACKET_COMMAND_USER_2;
    command |= PACKET_COMMAND_SEQUENTIAL;
    const auto *bytes = static_cast<const uint8_t *>(data);
    size_t offset = 0;
    do {
        const size_t part = std::min(kMaxFramePayload, size - offset);
        Link::Message m;
        m.data.assign(bytes + offset, bytes + offset + part);
        m.command = command;
        if (offset == 0)
            m.command |= PACKET_COMMAND_NEW_MSG;
        offset += part;
        if (offset == size)
            m.command |= PACKET_COMMAND_END_MSG;
        m.control = 0;
        link.m_queue.push_back(std::move(m));
    } while (offset < size);
    Pump(link);
    return true;
}

void Endpoint::QueueKeepAlive(Link &link)
{
    // [MC-DPL8R] 3.1.6.6: a reliable DFRAME without application data; between 1.5+ partners, marked and carrying
    // the session id.
    Link::Message m;
    m.command = PACKET_COMMAND_RELIABLE | PACKET_COMMAND_SEQUENTIAL | PACKET_COMMAND_NEW_MSG | PACKET_COMMAND_END_MSG;
    m.control = link.m_remoteVersion >= 0x00010005 ? PACKET_CONTROL_KEEPALIVE_OR_CORRELATE : 0;
    link.m_queue.push_back(std::move(m));
    Pump(link);
}

void Endpoint::Disconnect(Link &link)
{
    switch (link.m_state) {
    case Link::State::Connecting:
    case Link::State::Accepting:
        Finish(link, false);
        return;
    case Link::State::Established:
        break;
    default:
        return;
    }
    // [MC-DPL8R] 3.1.4.3: END_STREAM after what is queued, in a frame of its own.
    link.m_state = Link::State::Closing;
    link.m_closeDeadline = Now() + kCloseTimeoutMs;
    link.m_endStreamQueued = true;
    Link::Message m;
    m.command = PACKET_COMMAND_RELIABLE | PACKET_COMMAND_SEQUENTIAL | PACKET_COMMAND_NEW_MSG | PACKET_COMMAND_END_MSG;
    m.control = PACKET_CONTROL_END_STREAM;
    link.m_queue.push_back(std::move(m));
    Pump(link);
}

void Endpoint::HardDisconnect(Link &link)
{
    switch (link.m_state) {
    case Link::State::Connecting:
    case Link::State::Accepting:
        Finish(link, false);
        return;
    case Link::State::HardClosing:
    case Link::State::Closed:
        return;
    default:
        break;
    }
    // [MC-DPL8R] 3.1.4.5: what is queued or unacknowledged dropped; three HARD_DISCONNECTs half a round trip apart.
    link.m_queue.clear();
    link.m_window.clear();
    link.m_state = Link::State::HardClosing;
    link.m_hardByUs = true;
    link.m_hardSent = 1;
    SendCframe(link, PACKET_COMMAND_CFRAME, FRAME_EXOPCODE_HARD_DISCONNECT, ++link.m_msgId, 0);
    link.m_hardNext = Now() + std::min<uint64_t>(500, std::max<uint64_t>(10, link.RoundTrip() / 2));
}

Link *Endpoint::Connect(const Address &to)
{
    std::unique_ptr<Link> link(new Link);
    link->m_id = m_nextId++;
    link->m_peer = to;
    link->m_outbound = true;
    link->m_state = Link::State::Connecting;
    link->m_sessId = Random32() | 1;                // never 0 (1.5+: [MC-DPL8R] 2.2.1.1)
    const uint64_t now = Now();
    link->m_handshakeAt = now;
    link->m_handshakeDeadline = now + m_timings.connectRetryMs;
    SendCframe(*link, PACKET_COMMAND_CFRAME | PACKET_COMMAND_POLL, FRAME_EXOPCODE_CONNECT, link->m_msgId, 0);
    m_links.push_back(std::move(link));
    return m_links.back().get();
}

void Endpoint::Finish(Link &link, bool graceful)
{
    if (link.m_state == Link::State::Closed)
        return;
    link.m_state = Link::State::Closed;
    link.m_graceful = graceful;
}

void Endpoint::Lost(Link &link)
{
    Finish(link, false);
}

void Endpoint::Established(Link &link, uint64_t now)
{
    link.m_state = Link::State::Established;
    link.m_lastReceive = now;
    link.m_keepAliveAt = now + m_timings.keepAliveMs;
    m_handler.OnEstablished(*this, link);
    // [MC-DPL8R] 4.1: a keep-alive at once from each side measures the round trip.
    if (link.m_state == Link::State::Established)
        QueueKeepAlive(link);
}

// ---- receiving ----------------------------------------------------------------------------------------------------

void Endpoint::ReceiveAll()
{
    if (m_socket == kNoSocket)
        return;
    const SOCKET s = AsSocket(m_socket);
    for (int i = 0; i < 512; ++i) {
        fd_set readable;
        FD_ZERO(&readable);
        FD_SET(s, &readable);
        timeval wait = {0, 0};
        if (select(static_cast<int>(s) + 1, &readable, nullptr, nullptr, &wait) <= 0)
            return;
        uint8_t buffer[2048];
        sockaddr_in from;
        socklen_t length = sizeof from;
        const int size = recvfrom(s, reinterpret_cast<char *>(buffer), sizeof buffer, 0,
                                  reinterpret_cast<sockaddr *>(&from), &length);
        if (size <= 0)
            continue;                               // (Windows: a port unreachable reported for an earlier send)
        Address peer;
        peer.ip = from.sin_addr.s_addr;
        peer.port = ntohs(from.sin_port);
        if (m_trace)
            m_trace(m_traceContext, false, peer, buffer, static_cast<size_t>(size));
        Datagram(peer, buffer, static_cast<size_t>(size));
    }
}

void Endpoint::Datagram(const Address &from, const uint8_t *data, size_t size)
{
    if (size == 0)
        return;
    if (data[0] == 0) {
        // [MC-DPLHP] 2.2: lead byte 0, the command byte, the EnumPayload.
        if (size < 4)
            return;
        const uint16_t key = static_cast<uint16_t>(Get16(data + 2));
        if (data[1] == kEnumQuery && m_listening && size >= 5) {
            if (data[4] == 0x01 && size >= 21)
                m_handler.OnEnumQuery(*this, from, key, data + 5, data + 21, size - 21);
            else if (data[4] == 0x02)
                m_handler.OnEnumQuery(*this, from, key, nullptr, data + 5, size - 5);
        } else if (data[1] == kEnumResponse) {
            m_handler.OnEnumResponse(*this, from, key, data + 4, size - 4);
        }
        return;
    }
    // [MC-DPL8R] 3.1.5: a DFRAME (4 bytes at least, PACKET_COMMAND_DATA), else a CFRAME (12 at least, 0x80 or 0x88).
    if (size >= 4 && (data[0] & PACKET_COMMAND_DATA)) {
        Link *link = FindPeer(from);
        if (!link)
            return;
        if (link->m_state == Link::State::Accepting) {
            // The connector's last CONNECTED was lost, but its data shows it has ours: established.
            link->m_rtt = static_cast<double>(Now() - link->m_handshakeAt);
            Established(*link, Now());
        }
        if (Live(link->m_state))
            DataFrame(*link, data, size);
        return;
    }
    if (size >= 12 && (data[0] == PACKET_COMMAND_CFRAME || data[0] == (PACKET_COMMAND_CFRAME | PACKET_COMMAND_POLL)))
        CommandFrame(from, data, size);
}

void Endpoint::CommandFrame(const Address &from, const uint8_t *data, size_t size)
{
    const uint64_t now = Now();
    const bool poll = (data[0] & PACKET_COMMAND_POLL) != 0;
    Link *link = FindPeer(from);
    switch (data[1]) {
    case FRAME_EXOPCODE_CONNECT: {
        if (size < 16)
            return;
        const uint32_t version = Get32(data + 4);
        const uint32_t sessId = Get32(data + 8);
        if ((version >> 16) != 1)
            return;
        if (link) {
            // A retried CONNECT of the connection being accepted: our CONNECTED again ([MC-DPL8R] 3.1.5.1.1).
            if (link->m_state == Link::State::Accepting && link->m_sessId == sessId) {
                link->m_lastRemoteMsgId = data[2];
                SendCframe(*link, PACKET_COMMAND_CFRAME | PACKET_COMMAND_POLL, FRAME_EXOPCODE_CONNECTED,
                           link->m_msgId, data[2]);
            }
            return;
        }
        if (!m_listening || (sessId == 0 && (version & 0xFFFF) >= 5) || !m_handler.OnAccept(*this, from))
            return;
        std::unique_ptr<Link> accepted(new Link);
        accepted->m_id = m_nextId++;
        accepted->m_peer = from;
        accepted->m_outbound = false;
        accepted->m_state = Link::State::Accepting;
        accepted->m_sessId = sessId;
        accepted->m_remoteVersion = version;
        accepted->m_lastRemoteMsgId = data[2];
        accepted->m_handshakeAt = now;
        accepted->m_handshakeDeadline = now + m_timings.connectRetryMs;
        SendCframe(*accepted, PACKET_COMMAND_CFRAME | PACKET_COMMAND_POLL, FRAME_EXOPCODE_CONNECTED,
                   accepted->m_msgId, data[2]);
        m_links.push_back(std::move(accepted));
        return;
    }
    case FRAME_EXOPCODE_CONNECTED: {
        if (!link || size < 16 || Get32(data + 8) != link->m_sessId || (Get32(data + 4) >> 16) != 1)
            return;
        if (link->m_state == Link::State::Connecting) {
            // The listener's answer (POLL set): established; our CONNECTED confirms it.
            if (!poll)
                return;
            link->m_remoteVersion = Get32(data + 4);
            link->m_rtt = static_cast<double>(now - link->m_handshakeAt);
            link->m_lastRemoteMsgId = data[2];
            SendCframe(*link, PACKET_COMMAND_CFRAME, FRAME_EXOPCODE_CONNECTED, ++link->m_msgId, data[2]);
            Established(*link, now);
        } else if (link->m_state == Link::State::Accepting) {
            // The connector's confirmation (no POLL).
            if (poll)
                return;
            link->m_rtt = static_cast<double>(now - link->m_handshakeAt);
            Established(*link, now);
        } else if (Live(link->m_state) && link->m_outbound && poll) {
            // Our confirmation was lost: again.
            SendCframe(*link, PACKET_COMMAND_CFRAME, FRAME_EXOPCODE_CONNECTED, link->m_msgId, data[2]);
        }
        return;
    }
    case FRAME_EXOPCODE_HARD_DISCONNECT: {
        if (!link || size < 16 || Get32(data + 8) != link->m_sessId)
            return;
        if (link->m_state == Link::State::HardClosing) {
            if (link->m_hardByUs)
                Finish(*link, false);               // the partner's acknowledgement of ours
            return;
        }
        if (!Live(link->m_state))
            return;
        // [MC-DPL8R] 3.1.5.1.4: the partner's: three of ours at once, and it is over.
        link->m_queue.clear();
        link->m_window.clear();
        for (uint32_t i = 0; i < kHardDisconnects; ++i)
            SendCframe(*link, PACKET_COMMAND_CFRAME, FRAME_EXOPCODE_HARD_DISCONNECT, ++link->m_msgId, 0);
        Finish(*link, false);
        return;
    }
    case FRAME_EXOPCODE_SACK: {
        if (!link || !Live(link->m_state))
            return;
        const uint8_t flags = data[2];
        size_t at = 12;
        uint64_t sack = 0, send = 0;
        auto field = [&](uint8_t bit, uint64_t *mask, int shift) {
            if (!(flags & bit))
                return true;
            if (at + 4 > size)
                return false;
            *mask |= uint64_t(Get32(data + at)) << shift;
            at += 4;
            return true;
        };
        if (!field(SACK_FLAGS_SACK_MASK1, &sack, 0) || !field(SACK_FLAGS_SACK_MASK2, &sack, 32) ||
            !field(SACK_FLAGS_SEND_MASK1, &send, 0) || !field(SACK_FLAGS_SEND_MASK2, &send, 32))
            return;
        link->m_lastReceive = now;
        Acknowledged(*link, data[5], sack, (flags & (SACK_FLAGS_SACK_MASK1 | SACK_FLAGS_SACK_MASK2)) != 0);
        if (send) {
            SendMaskReceived(*link, data[4], send);
            Deliver(*link);
        }
        Pump(*link);
        return;
    }
    default:
        // CONNECTED_SIGNED (the game's sessions are not signed) and anything unknown: ignored.
        return;
    }
}

void Endpoint::Acknowledged(Link &link, uint8_t nrcv, uint64_t sackMask, bool hasSack)
{
    const uint64_t now = Now();
    if (!link.m_window.empty()) {
        // Every frame before bNRcv is acknowledged ([MC-DPL8R] 3.1.5.2.2); a bNRcv outside the window is stale.
        const size_t acked = static_cast<uint8_t>(nrcv - link.m_window.front().seq);
        if (acked <= link.m_window.size()) {
            for (size_t i = 0; i < acked; ++i) {
                const Link::Frame &f = link.m_window.front();
                if (f.retries == 0 && !f.dropped) {
                    const double sample = static_cast<double>(now - f.sentAt);
                    link.m_rtt = link.m_rttMeasured ? link.m_rtt * 0.875 + sample * 0.125 : sample;
                    link.m_rttMeasured = true;
                }
                if (f.control & PACKET_CONTROL_END_STREAM)
                    link.m_endStreamAcked = true;
                link.m_window.pop_front();
            }
        }
    }
    if (hasSack && sackMask) {
        // [MC-DPL8R] 3.1.5.2.3: bit i is bNRcv + 1 + i, received; bNRcv itself was lost: retried soon.
        for (Link::Frame &f : link.m_window) {
            const uint8_t ahead = static_cast<uint8_t>(f.seq - nrcv);
            if (ahead == 0)
                f.deadline = std::min<uint64_t>(f.deadline, now + 10);
            else if (ahead <= 64 && (sackMask >> (ahead - 1) & 1))
                f.selectivelyAcked = true;
        }
    }
}

void Endpoint::SendMaskReceived(Link &link, uint8_t base, uint64_t sendMask)
{
    // [MC-DPL8R] 3.1.5.2.4: bit i is the frame `base` - 1 - i: never to come; its place in the sequence released.
    for (int i = 0; i < 64; ++i) {
        if (!(sendMask >> i & 1))
            continue;
        const uint8_t seq = static_cast<uint8_t>(base - 1 - i);
        if (static_cast<uint8_t>(seq - link.m_nextReceive) >= 64)
            continue;
        Link::Received &slot = link.m_ahead[seq];
        if (!slot.present)
            slot.skipped = true;
    }
}

void Endpoint::DataFrame(Link &link, const uint8_t *data, size_t size)
{
    const uint64_t now = Now();
    const uint8_t command = data[0];
    const uint8_t control = data[1];
    const uint8_t seq = data[2];
    const uint8_t nrcv = data[3];
    size_t at = 4;
    uint64_t sack = 0, send = 0;
    const uint8_t fields[4] = {PACKET_CONTROL_SACK1, PACKET_CONTROL_SACK2, PACKET_CONTROL_SEND1, PACKET_CONTROL_SEND2};
    for (int i = 0; i < 4; ++i) {
        if (!(control & fields[i]))
            continue;
        if (at + 4 > size)
            return;
        uint64_t &mask = i < 2 ? sack : send;
        mask |= uint64_t(Get32(data + at)) << (i % 2 ? 32 : 0);
        at += 4;
    }
    const uint8_t *payload = data + at;
    size_t length = size - at;
    if ((control & PACKET_CONTROL_KEEPALIVE_OR_CORRELATE) && link.m_remoteVersion >= 0x00010005) {
        // A keep-alive: the session id its only payload, not the application's.
        if (length < 4 || Get32(payload) != link.m_sessId)
            return;
        length = 0;
    }
    link.m_lastReceive = now;
    link.m_lastWasRetry = (control & PACKET_CONTROL_RETRY) != 0;
    Acknowledged(link, nrcv, sack, (control & (PACKET_CONTROL_SACK1 | PACKET_CONTROL_SACK2)) != 0);
    if (send)
        SendMaskReceived(link, seq, send);
    const bool poll = (command & PACKET_COMMAND_POLL) != 0;
    const uint8_t ahead = static_cast<uint8_t>(seq - link.m_nextReceive);
    if (ahead >= 64 || link.m_remoteEnded) {
        // A duplicate (or beyond the window, or after the partner's END_STREAM): our state, soon.
        const uint64_t due = poll ? now : now + kQuickAckMs;
        if (!link.m_ackDue || due < link.m_ackDue)
            link.m_ackDue = due;
    } else {
        Link::Received &slot = link.m_ahead[seq];
        if (!slot.present && !slot.skipped) {
            slot.present = true;
            slot.command = command;
            slot.control = control & (PACKET_CONTROL_END_STREAM | PACKET_CONTROL_COALESCE);
            slot.payload.assign(payload, payload + length);
        }
        const uint64_t due = poll ? now : now + (ahead == 0 ? kDelayedAckMs : kQuickAckMs);
        if (!link.m_ackDue || due < link.m_ackDue)
            link.m_ackDue = due;
    }
    Deliver(link);
    if (link.m_ackDue && link.m_ackDue <= now && Live(link.m_state))
        SendSack(link);
    Pump(link);
}

void Endpoint::Deliver(Link &link)
{
    while (Live(link.m_state)) {
        Link::Received &slot = link.m_ahead[link.m_nextReceive];
        if (!slot.present && !slot.skipped)
            return;
        Link::Received r = std::move(slot);
        slot = Link::Received();
        ++link.m_nextReceive;
        if (r.skipped) {
            // An unreliable frame that will never come: a message it was part of is lost.
            link.m_assembling = false;
            link.m_assembly.clear();
            continue;
        }
        Payload(link, r.command, r.control, r.payload.data(), r.payload.size());
        if ((r.control & PACKET_CONTROL_END_STREAM) && !link.m_remoteEnded) {
            link.m_remoteEnded = true;
            m_handler.OnRemoteEnded(*this, link);
            if (!link.m_endStreamQueued)
                Disconnect(link);
            return;
        }
    }
}

void Endpoint::Payload(Link &link, uint8_t command, uint8_t control, const uint8_t *data, size_t size)
{
    const bool reliable = (command & PACKET_COMMAND_RELIABLE) != 0;
    (reliable ? link.bytesReceivedReliable : link.bytesReceivedUnreliable) += static_cast<uint32_t>(size);
    if (control & PACKET_CONTROL_COALESCE) {
        // [MC-DPL8R] 2.2.3: up to 32 2-byte headers (the last marked), padded to 4 bytes; then the payloads, each
        // but the last padded to 4 bytes.
        size_t count = 0;
        while (count < 32 && 2 * count + 2 <= size) {
            ++count;
            if (data[2 * count - 1] & PACKET_COMMAND_END_COALESCE)
                break;
        }
        if (count == 0 || !(data[2 * count - 1] & PACKET_COMMAND_END_COALESCE))
            return;
        size_t at = 2 * count + (count % 2 ? 2 : 0);
        for (size_t i = 0; i < count; ++i) {
            const uint8_t sub = data[2 * i + 1];
            const size_t length = data[2 * i] | (static_cast<size_t>(sub & PACKET_COMMAND_COALESCE_BIG_MASK) << 5);
            if (at + length > size)
                return;
            m_handler.OnMessage(*this, link, data + at, length,
                                static_cast<uint8_t>(sub & (PACKET_COMMAND_RELIABLE | PACKET_COMMAND_SEQUENTIAL |
                                                            PACKET_COMMAND_USER_1 | PACKET_COMMAND_USER_2)));
            if (!Live(link.m_state))
                return;
            at += (length + 3) & ~size_t(3);
        }
        return;
    }
    // A message in one frame or several ([MC-DPL8R] 3.1.5.2.6).
    const bool first = (command & PACKET_COMMAND_NEW_MSG) || !link.m_assembling;
    if (first) {
        link.m_assembly.clear();
        link.m_assemblyCommand = command;
        link.m_assembling = true;
    }
    if (link.m_assembly.size() + size > kMaxMessage) {
        HardDisconnect(link);
        return;
    }
    link.m_assembly.insert(link.m_assembly.end(), data, data + size);
    if (!(command & PACKET_COMMAND_END_MSG))
        return;
    link.m_assembling = false;
    std::vector<uint8_t> message;
    message.swap(link.m_assembly);
    if (!message.empty()) {
        m_handler.OnMessage(*this, link, message.data(), message.size(),
                            static_cast<uint8_t>(link.m_assemblyCommand &
                                                 (PACKET_COMMAND_RELIABLE | PACKET_COMMAND_SEQUENTIAL |
                                                  PACKET_COMMAND_USER_1 | PACKET_COMMAND_USER_2)));
    }
}

// ---- the timers -----------------------------------------------------------------------------------------------------

void Endpoint::Tick()
{
    const uint64_t now = Now();
    for (auto &owned : m_links) {
        Link &link = *owned;
        switch (link.m_state) {
        case Link::State::Connecting:
            if (now >= link.m_handshakeDeadline) {
                if (link.m_handshakeRetries >= m_timings.connectRetries) {
                    Lost(link);
                    break;
                }
                ++link.m_handshakeRetries;
                link.m_handshakeAt = now;
                link.m_handshakeDeadline = now + m_timings.connectRetryMs;
                SendCframe(link, PACKET_COMMAND_CFRAME | PACKET_COMMAND_POLL, FRAME_EXOPCODE_CONNECT, ++link.m_msgId, 0);
            }
            break;
        case Link::State::Accepting:
            if (now >= link.m_handshakeDeadline) {
                if (link.m_handshakeRetries >= kAcceptRetries) {
                    Lost(link);
                    break;
                }
                ++link.m_handshakeRetries;
                link.m_handshakeAt = now;
                link.m_handshakeDeadline = now + m_timings.connectRetryMs;
                SendCframe(link, PACKET_COMMAND_CFRAME | PACKET_COMMAND_POLL, FRAME_EXOPCODE_CONNECTED, ++link.m_msgId,
                           link.m_lastRemoteMsgId);
            }
            break;
        case Link::State::Established:
        case Link::State::Closing: {
            bool lost = false;
            for (Link::Frame &f : link.m_window) {
                if (f.selectivelyAcked || f.dropped || now < f.deadline)
                    continue;
                if (!(f.command & PACKET_COMMAND_RELIABLE)) {
                    // [MC-DPL8R] 3.1.6.5: unreliable: given up, and the partner told (the send mask).
                    f.dropped = true;
                    if (!link.m_sendMaskDue)
                        link.m_sendMaskDue = now + kSendMaskDelayMs;
                    continue;
                }
                if (f.retries >= kMaxRetries) {
                    lost = true;
                    break;
                }
                ++f.retries;
                Transmit(link, f, true, true);
                f.deadline = now + RetryTimeout(link, f.retries);
            }
            if (lost) {
                Lost(link);
                break;
            }
            if ((link.m_ackDue && now >= link.m_ackDue) || (link.m_sendMaskDue && now >= link.m_sendMaskDue))
                SendSack(link);
            if (link.m_state == Link::State::Established && now >= link.m_keepAliveAt) {
                link.m_keepAliveAt = now + m_timings.keepAliveMs;
                bool reliableInFlight = !link.m_queue.empty();
                for (const Link::Frame &f : link.m_window)
                    reliableInFlight = reliableInFlight || (f.command & PACKET_COMMAND_RELIABLE);
                if (now - link.m_lastReceive >= m_timings.keepAliveMs && !reliableInFlight)
                    QueueKeepAlive(link);
            }
            if (link.m_state == Link::State::Closing) {
                if (link.m_endStreamAcked && link.m_remoteEnded) {
                    if (link.m_ackDue)
                        SendSack(link);             // the partner's END_STREAM acknowledged first
                    Finish(link, true);
                } else if (now >= link.m_closeDeadline) {
                    HardDisconnect(link);
                }
            }
            break;
        }
        case Link::State::HardClosing:
            if (now >= link.m_hardNext) {
                if (link.m_hardSent >= kHardDisconnects) {
                    Finish(link, false);
                    break;
                }
                ++link.m_hardSent;
                SendCframe(link, PACKET_COMMAND_CFRAME, FRAME_EXOPCODE_HARD_DISCONNECT, ++link.m_msgId, 0);
                link.m_hardNext = now + std::min<uint64_t>(500, std::max<uint64_t>(10, link.RoundTrip() / 2));
            }
            break;
        case Link::State::Closed:
            break;
        }
    }
    // The closed links reported, then destroyed (the handler may open others meanwhile).
    std::vector<std::unique_ptr<Link>> closed;
    for (auto it = m_links.begin(); it != m_links.end();) {
        if ((*it)->m_state == Link::State::Closed) {
            closed.push_back(std::move(*it));
            it = m_links.erase(it);
        } else {
            ++it;
        }
    }
    for (auto &link : closed)
        m_handler.OnClosed(*this, *link, link->m_graceful);
}

uint64_t Endpoint::NextDeadline() const
{
    uint64_t next = 0;
    auto consider = [&](uint64_t t) {
        if (t && (!next || t < next))
            next = t;
    };
    for (const auto &owned : m_links) {
        const Link &link = *owned;
        switch (link.m_state) {
        case Link::State::Connecting:
        case Link::State::Accepting:
            consider(link.m_handshakeDeadline);
            break;
        case Link::State::Established:
        case Link::State::Closing:
            for (const Link::Frame &f : link.m_window) {
                if (!f.selectivelyAcked && !f.dropped)
                    consider(f.deadline);
            }
            consider(link.m_ackDue);
            consider(link.m_sendMaskDue);
            consider(link.m_keepAliveAt);
            if (link.m_state == Link::State::Closing)
                consider(link.m_closeDeadline);
            break;
        case Link::State::HardClosing:
            consider(link.m_hardNext);
            break;
        case Link::State::Closed:
            consider(1);                            // to be reported at once
            break;
        }
    }
    return next;
}

}  // namespace dp8
}  // namespace net

#endif  // NET_TRANSPORT_NATIVE
