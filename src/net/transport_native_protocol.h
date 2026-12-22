// The native DirectPlay 8 protocol's lower half (net/transport.md, "The native DirectPlay 8 protocol"): one UDP
// socket and its connections, as Microsoft's Open Specifications define them.
//   [MC-DPL8R] DirectPlay 8 Protocol: Reliable           the connections: CONNECT / CONNECTED, the data frames (DFRAME),
//                                                          their acknowledgements (SACK), retries, keep-alives,
//                                                          the graceful and the hard disconnects
//   [MC-DPLHP] DirectPlay 8 Protocol: Host and Port Enumeration   EnumQuery / EnumResponse (lead byte 0)
// The session above it ([MC-DPL8CS]: players, connect info, termination) is net/transport_native.cpp's.
//
// Not used by either side here, so not implemented: signing (a CONNECTED_SIGNED is ignored: the game's sessions are
// not signed), coalescing on send (coalesced frames are read), host migration and peer-to-peer.
//
// An Endpoint is not thread-safe: its owner (net/transport_native.cpp's engine) locks around every call. Its handler
// is called from inside those calls.
#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace net {
namespace dp8 {

// A monotonic clock in milliseconds.
uint64_t Now();
// A random 32-bit number (not the C library's rand(): the game's sequence is not disturbed).
uint32_t Random32();

// An IPv4 address (in_addr's: a.b.c.d with a in the low byte) and a port.
struct Address {
    uint32_t ip = 0;
    uint16_t port = 0;

    bool operator==(const Address &o) const { return ip == o.ip && port == o.port; }
    bool operator!=(const Address &o) const { return !(*this == o); }
};

// Little-endian reading and writing.
inline void Put16(std::vector<uint8_t> &b, uint32_t v)
{
    b.push_back(static_cast<uint8_t>(v));
    b.push_back(static_cast<uint8_t>(v >> 8));
}
inline void Put32(std::vector<uint8_t> &b, uint32_t v)
{
    Put16(b, v & 0xFFFF);
    Put16(b, v >> 16);
}
inline uint32_t Get16(const uint8_t *p) { return p[0] | p[1] << 8; }
inline uint32_t Get32(const uint8_t *p) { return Get16(p) | Get16(p + 2) << 16; }
inline void Set32(std::vector<uint8_t> &b, size_t at, uint32_t v)
{
    for (int i = 0; i < 4; ++i)
        b[at + i] = static_cast<uint8_t>(v >> (8 * i));
}

// [MC-DPL8R] 2.2: the frames' flags.
enum : uint8_t {
    // DFRAME bCommand (a coalesced payload's bCommand shares RELIABLE, SEQUENTIAL and the USER bits)
    PACKET_COMMAND_DATA = 0x01,
    PACKET_COMMAND_RELIABLE = 0x02,
    PACKET_COMMAND_SEQUENTIAL = 0x04,
    PACKET_COMMAND_POLL = 0x08,
    PACKET_COMMAND_NEW_MSG = 0x10,
    PACKET_COMMAND_END_MSG = 0x20,
    PACKET_COMMAND_USER_1 = 0x40,                   // [MC-DPL8CS] 2.1.1: a core (session) message
    PACKET_COMMAND_USER_2 = 0x80,                   // [MC-DPLVP]: DirectPlay Voice
    PACKET_COMMAND_CFRAME = 0x80,
    // DFRAME bControl
    PACKET_CONTROL_RETRY = 0x01,
    PACKET_CONTROL_KEEPALIVE_OR_CORRELATE = 0x02,
    PACKET_CONTROL_COALESCE = 0x04,
    PACKET_CONTROL_END_STREAM = 0x08,
    PACKET_CONTROL_SACK1 = 0x10,
    PACKET_CONTROL_SACK2 = 0x20,
    PACKET_CONTROL_SEND1 = 0x40,
    PACKET_CONTROL_SEND2 = 0x80,
    // CFRAME bExtOpCode
    FRAME_EXOPCODE_CONNECT = 0x01,
    FRAME_EXOPCODE_CONNECTED = 0x02,
    FRAME_EXOPCODE_CONNECTED_SIGNED = 0x03,
    FRAME_EXOPCODE_HARD_DISCONNECT = 0x04,
    FRAME_EXOPCODE_SACK = 0x06,
    // SACK bFlags
    SACK_FLAGS_RESPONSE = 0x01,
    SACK_FLAGS_SACK_MASK1 = 0x02,
    SACK_FLAGS_SACK_MASK2 = 0x04,
    SACK_FLAGS_SEND_MASK1 = 0x08,
    SACK_FLAGS_SEND_MASK2 = 0x10,
    // a coalesced payload's bCommand
    PACKET_COMMAND_END_COALESCE = 0x01,
    PACKET_COMMAND_COALESCE_BIG_MASK = 0x38,
};

// The version this implementation reports: 1.6 (coalescence read; signing never asked for).
constexpr uint32_t kProtocolVersion = 0x00010006;

// [MC-DPLHP] 2.2: the enumeration's command bytes (after the lead byte 0).
constexpr uint8_t kEnumQuery = 0x02;
constexpr uint8_t kEnumResponse = 0x03;

// The timings. The game's own (DPN_CAPS, net/transport_dplay8_setup.cpp's SessionCaps): a connect retried every 2 s,
// for ever on the connecting side; a keep-alive after 4 s without traffic. The others are [MC-DPL8R] 3.1.2's
// recommendations.
struct Timings {
    uint32_t connectRetryMs = 2000;
    uint32_t connectRetries = 0xFFFFFFFF;           // the connector's (the listener's: kAcceptRetries)
    uint32_t keepAliveMs = 4000;
};
constexpr uint32_t kAcceptRetries = 14;
constexpr uint32_t kDelayedAckMs = 100;
constexpr uint32_t kQuickAckMs = 20;                // out of order or a duplicate
constexpr uint32_t kSendMaskDelayMs = 40;
constexpr uint32_t kMaxRetryMs = 5000;
constexpr uint32_t kMaxRetries = 10;
constexpr uint32_t kHardDisconnects = 3;
constexpr uint32_t kCloseTimeoutMs = 5000;          // a graceful disconnect not finished: a hard one
constexpr size_t kWindow = 32;                      // frames in flight (the protocol allows 64)
constexpr size_t kMaxFramePayload = 1024;           // a message's part in one DFRAME (under any MTU)
constexpr size_t kMaxMessage = 0x10000;             // a received message's size at most

class Endpoint;

// A connection ([MC-DPL8R] 3.1).
class Link {
public:
    enum class State {
        Connecting,                                 // CONNECT sent, waiting for CONNECTED
        Accepting,                                  // CONNECTED sent, waiting for the connector's CONNECTED
        Established,
        Closing,                                    // END_STREAM sent or due, waiting for the partner's
        HardClosing,                                // HARD_DISCONNECTs being sent
        Closed,
    };

    uint32_t Id() const { return m_id; }
    const Address &Peer() const { return m_peer; }
    State GetState() const { return m_state; }
    bool Outbound() const { return m_outbound; }
    uint32_t RoundTrip() const { return static_cast<uint32_t>(m_rtt); }

    // The connection's figures (DPN_CONNECTION_INFO's): payload bytes.
    uint32_t bytesSentReliable = 0;
    uint32_t bytesSentUnreliable = 0;
    uint32_t bytesReceivedReliable = 0;
    uint32_t bytesReceivedUnreliable = 0;

private:
    friend class Endpoint;

    struct Frame {                                  // a DFRAME sent and not yet acknowledged
        uint8_t seq = 0;
        uint8_t command = 0;                        // bCommand without POLL
        uint8_t control = 0;                        // END_STREAM, KEEPALIVE
        std::vector<uint8_t> payload;
        uint32_t retries = 0;
        uint64_t sentAt = 0;                        // the last transmission
        uint64_t deadline = 0;                      // retried (reliable) or given up (unreliable) then
        bool selectivelyAcked = false;              // the partner has it (a SACK mask said so)
        bool dropped = false;                       // unreliable, given up: in the send mask until acknowledged
    };
    struct Message {                                // a message waiting for room in the window
        std::vector<uint8_t> data;
        uint8_t command;                            // RELIABLE, SEQUENTIAL, USER bits
        uint8_t control;
    };
    struct Received {                               // a DFRAME received ahead of the next expected
        bool present = false;
        bool skipped = false;                       // the partner's send mask: never coming
        uint8_t command = 0;
        uint8_t control = 0;
        std::vector<uint8_t> payload;
    };

    uint32_t m_id = 0;
    Address m_peer;
    bool m_outbound = false;
    State m_state = State::Connecting;
    uint32_t m_sessId = 0;
    uint32_t m_remoteVersion = 0;
    uint8_t m_msgId = 0;                            // our CFRAMEs' bMsgID
    uint8_t m_lastRemoteMsgId = 0;
    uint32_t m_handshakeRetries = 0;
    uint64_t m_handshakeAt = 0;                     // the last CONNECT / CONNECTED sent
    uint64_t m_handshakeDeadline = 0;
    double m_rtt = 200.0;
    bool m_rttMeasured = false;

    // sending
    uint8_t m_nextSend = 0;
    std::deque<Frame> m_window;                     // m_window.front().seq is the oldest unacknowledged
    std::deque<Message> m_queue;
    bool m_endStreamQueued = false;
    bool m_endStreamAcked = false;
    uint64_t m_sendMaskDue = 0;

    // receiving
    uint8_t m_nextReceive = 0;
    Received m_ahead[256];
    std::vector<uint8_t> m_assembly;                // a message in several frames
    bool m_assembling = false;
    uint8_t m_assemblyCommand = 0;
    bool m_lastWasRetry = false;
    bool m_remoteEnded = false;                     // the partner's END_STREAM processed
    uint64_t m_ackDue = 0;                          // a SACK is owed then (0: none)
    uint64_t m_lastReceive = 0;
    uint64_t m_keepAliveAt = 0;

    // closing
    uint64_t m_closeDeadline = 0;
    uint32_t m_hardSent = 0;
    uint64_t m_hardNext = 0;
    bool m_hardByUs = false;
    bool m_graceful = false;                        // how it ended (for the handler)
};

// What an Endpoint tells its owner. Called inside the Endpoint's calls (the owner's lock held).
class EndpointHandler {
public:
    virtual ~EndpointHandler() {}
    // A connection may be made from `from` (a listening endpoint): false refuses it (nothing is sent).
    virtual bool OnAccept(Endpoint &, const Address &) { return true; }
    // The connection is established (both sides' CONNECTED seen).
    virtual void OnEstablished(Endpoint &, Link &) {}
    // A message: `command` is its DFRAME's (or coalesced payload's) bCommand: RELIABLE, the USER bits.
    virtual void OnMessage(Endpoint &, Link &, const uint8_t *data, size_t size, uint8_t command) = 0;
    // The partner began a graceful disconnect (its END_STREAM).
    virtual void OnRemoteEnded(Endpoint &, Link &) {}
    // The connection is over (`graceful`: both END_STREAMs exchanged; else lost, refused or hard-disconnected). The
    // Link is destroyed after this returns.
    virtual void OnClosed(Endpoint &, Link &, bool graceful) = 0;
    // [MC-DPLHP]: an EnumQuery (`key` its EnumPayload, `data` its ApplicationPayload, `guid` its ApplicationGUID or
    // null) and an EnumResponse (the message from its ReplyOffset field on).
    virtual void OnEnumQuery(Endpoint &, const Address &, uint16_t, const uint8_t *, const uint8_t *, size_t) {}
    virtual void OnEnumResponse(Endpoint &, const Address &, uint16_t, const uint8_t *, size_t) {}
};

class Endpoint {
public:
    explicit Endpoint(EndpointHandler &handler) : m_handler(handler) {}
    ~Endpoint();

    // The UDP socket opened on `port` (0: any), `broadcast` allowed. False: it could not be.
    bool Open(uint16_t port, bool broadcast);
    bool IsOpen() const;
    // Every connection dropped (no notice to the handler), the socket closed.
    void Close();
    intptr_t Socket() const { return m_socket; }

    void SetTimings(const Timings &timings) { m_timings = timings; }
    void SetListening(bool listening) { m_listening = listening; }

    // A connection to `to` (CONNECT sent).
    Link *Connect(const Address &to);
    Link *Find(uint32_t id);
    // The connection with `peer` not yet closed, if any.
    Link *FindPeer(const Address &peer);
    const std::vector<std::unique_ptr<Link>> &Links() const { return m_links; }
    // A message to the partner (Established or Closing before our END_STREAM). `command`'s RELIABLE and USER bits.
    bool Send(Link &link, const void *data, size_t size, uint8_t command);
    // A graceful disconnect: END_STREAM after what is queued.
    void Disconnect(Link &link);
    // A hard disconnect ([MC-DPL8R] 3.1.4.5).
    void HardDisconnect(Link &link);
    // A datagram outside any connection (the enumeration's).
    void SendRaw(const Address &to, const void *data, size_t size);

    // The datagrams waiting on the socket handled.
    void ReceiveAll();
    // The timers due run; the links closed reported and removed.
    void Tick();
    // The next time Tick has something to do (0: nothing pending).
    uint64_t NextDeadline() const;

    // Every datagram sent and received written to the trace (net/transport_native.cpp's), if any.
    void SetTrace(void (*trace)(void *, bool, const Address &, const uint8_t *, size_t), void *context)
    {
        m_trace = trace;
        m_traceContext = context;
    }

private:
    void Datagram(const Address &from, const uint8_t *data, size_t size);
    void CommandFrame(const Address &from, const uint8_t *data, size_t size);
    void DataFrame(Link &link, const uint8_t *data, size_t size);
    void Acknowledged(Link &link, uint8_t nrcv, uint64_t sackMask, bool hasSack);
    void SendMaskReceived(Link &link, uint8_t base, uint64_t sendMask);
    void Deliver(Link &link);
    void Payload(Link &link, uint8_t command, uint8_t control, const uint8_t *data, size_t size);
    void Established(Link &link, uint64_t now);
    void SendCframe(Link &link, uint8_t command, uint8_t opcode, uint8_t msgId, uint8_t rspId);
    void SendSack(Link &link);
    void Transmit(Link &link, Link::Frame &frame, bool retry, bool poll);
    void Pump(Link &link);
    void QueueKeepAlive(Link &link);
    uint64_t SackMask(const Link &link) const;
    uint64_t SendMask(const Link &link, uint8_t base) const;
    uint32_t RetryTimeout(const Link &link, uint32_t retries) const;
    void Lost(Link &link);
    void Finish(Link &link, bool graceful);
    void Raw(const Address &to, const std::vector<uint8_t> &bytes);

    EndpointHandler &m_handler;
    intptr_t m_socket = -1;
    bool m_listening = false;
    Timings m_timings;
    std::vector<std::unique_ptr<Link>> m_links;
    uint32_t m_nextId = 1;
    void (*m_trace)(void *, bool, const Address &, const uint8_t *, size_t) = nullptr;
    void *m_traceContext = nullptr;
};

}  // namespace dp8
}  // namespace net
