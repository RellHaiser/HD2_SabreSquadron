#include "net/bitstream.h"

#include <cmath>
#include <cstring>
#include <cstddef>
#include <cstdint>
#include <cstdlib>

#include "ls3d/math.h"

namespace {

// Low-bit masks: kBitMask[n] has the n lowest bits set.  0x00816388
constexpr uint32_t BitMask(int n)
{
    return n >= 32 ? 0xFFFFFFFFu : ((1u << n) - 1u);
}

} // namespace

void C_BitStream::WriteBits(uint32_t value, int bitCount)
{
    Reserve(bitCount);

    // `value` is not masked (as in the original): callers pass in-range values.
    uint32_t &word = m_data[m_wordIndex];
    word = (word & ~(BitMask(bitCount) << m_bitIndex)) | (value << m_bitIndex);

    const uint32_t end = m_bitIndex + bitCount;
    if (end < 32) {
        m_bitIndex = end;
        return;
    }
    ++m_wordIndex;
    m_bitIndex = end & 31;
    if (m_bitIndex != 0) {
        // The bits that did not fit go to the low end of the next word.
        const int spilled = bitCount - static_cast<int>(m_bitIndex);
        uint32_t &next = m_data[m_wordIndex];
        next = (next & ~(BitMask(bitCount) >> spilled)) | (value >> spilled);
    }
}

// Fix (1.12-improved): reads are bounded by the stream's capacity. The original never checked how much data was
// received, so a count or index from the other side could read past the packet. Past the end a read gives 0 and
// still moves the position, so IsValid() turns false and the callers' loops end; the last partial word is read a
// byte at a time, so nothing past the capacity's bytes is touched. The bits read inside the capacity are the
// original's.
uint32_t C_BitStream::LoadWord(uint32_t index) const
{
    const uint32_t bytes = (m_capacityBits + 7) >> 3;
    const uint32_t first = index * 4;
    if (first + 4 <= bytes)
        return m_data[index];
    uint32_t word = 0;
    if (first < bytes)
        std::memcpy(&word, reinterpret_cast<const uint8_t *>(m_data) + first, bytes - first);
    return word;
}

uint32_t C_BitStream::ReadBits(int bitCount)
{
    if (bitCount <= 0)
        return 0;
    if (!m_data || BitPosition() + static_cast<uint32_t>(bitCount) > m_capacityBits) {
        // Past the end: nothing read; the position moves on (and stays past the end).
        SetBitPosition(m_capacityBits + 1 > BitPosition() + static_cast<uint32_t>(bitCount) ?
                           m_capacityBits + 1 : BitPosition() + static_cast<uint32_t>(bitCount));
        return 0;
    }

    uint32_t result = (LoadWord(m_wordIndex) >> m_bitIndex) & BitMask(bitCount);

    const uint32_t end = m_bitIndex + bitCount;
    if (end < 32) {
        m_bitIndex = end;
        return result;
    }
    ++m_wordIndex;
    m_bitIndex = end & 31;
    if (m_bitIndex != 0) {
        const int alreadyRead = bitCount - static_cast<int>(m_bitIndex);
        result |= (LoadWord(m_wordIndex) << alreadyRead) & BitMask(bitCount);
    }
    return result;
}

void C_BitStream::WriteString(const char *text)
{
    // Characters including the terminating zero, 8 bits each.
    char ch;
    do {
        ch = *text++;
        WriteBits(static_cast<uint8_t>(ch), 8);
    } while (ch != '\0');
}

void C_BitStream::ReadString(char *buffer, int bufferSize)
{
    for (int i = 0; i < bufferSize; ++i) {
        buffer[i] = static_cast<char>(ReadBits(8));
        if (buffer[i] == '\0')
            break;
    }
    buffer[bufferSize - 1] = '\0';
}

void C_BitStream::WriteRawBytes(const void *bytes, uint32_t count)
{
    Reserve(count * 8);
    std::memcpy(reinterpret_cast<uint8_t *>(m_data) + m_wordIndex * 4 + (m_bitIndex >> 3), bytes, count);
    const uint32_t bit = m_bitIndex + (count & 3) * 8;
    m_bitIndex = bit & 0x1F;
    m_wordIndex += (bit >> 5) + (count >> 2);
}

void C_BitStream::ReadRawBytes(void *bytes, uint32_t count)
{
    const uint32_t at = m_wordIndex * 4 + (m_bitIndex >> 3);
    // Fix (1.12-improved): a count past the data (or a negative size made large) copies nothing; the destination is
    // zeroed and the stream marked as read past its end. The original copied whatever followed.
    if (!m_data || static_cast<uint64_t>(at) + count > static_cast<uint64_t>(m_capacityBits >> 3)) {
        if (bytes && count)
            std::memset(bytes, 0, count);
        SetBitPosition(m_capacityBits + 1);
        return;
    }
    std::memcpy(bytes, reinterpret_cast<const uint8_t *>(m_data) + at, count);
    const uint32_t bit = m_bitIndex + (count & 3) * 8;
    m_bitIndex = bit & 0x1F;
    m_wordIndex += (bit >> 5) + (count >> 2);
}

C_GrowingBitStream::~C_GrowingBitStream()
{
    if (m_data && m_ownsBuffer)
        std::free(m_data);
}

bool C_GrowingBitStream::Reserve(uint32_t bits)
{
    if (BitPosition() + bits < m_capacityBits)
        return true;

    if (!m_data) {
        // 800 bits, or the request and a word when it is more (as the original: a request of 769 to 800 bits gets 800).
        m_capacityBits = bits > 800 ? bits + 32 : 800;
        // The original always allocates 100 bytes here even when the requested
        // capacity is larger; the buffer is sized to the capacity instead.
        m_data = static_cast<uint32_t *>(std::malloc((m_capacityBits + 31) / 32 * 4));
        m_ownsBuffer = true;
        return true;
    }

    // Grow by the current capacity (doubling), or by the request when larger.
    const uint32_t growth = m_capacityBits < bits ? bits + 32 : m_capacityBits;
    m_capacityBits += growth;
    m_data = static_cast<uint32_t *>(std::realloc(m_data, m_capacityBits >> 3));
    return true;
}

C_NetMessage::C_NetMessage() = default;

S_NetPlayer *GetNetPlayer(int index)
{
    if (index < 0 || index >= g_netPlayerCount)
        return nullptr;
    return reinterpret_cast<S_NetPlayer *>(reinterpret_cast<uint8_t *>(g_netPlayerTable) + index * 0x80);
}

S_NetPlayer *C_NetMessage::GetSender(int playerIndex) const
{
    if (S_NetPlayer *player = GetNetPlayer(playerIndex))
        return player;
    if (m_sender)
        return m_sender;
    return GetNetPlayer(m_senderIndex);
}

S_NetPlayer *C_NetMessage::GetRecipient(int playerIndex) const
{
    if (S_NetPlayer *player = GetNetPlayer(playerIndex))
        return player;
    if (m_recipient)
        return m_recipient;
    return GetNetPlayer(m_recipientIndex);
}

// ---- quantised floats (0x0073d810..0x0073dbb0) -----------------------------------

namespace {

static_assert(offsetof(S_NetQuantization, bits) == 0x50, "S_NetQuantization layout");
static_assert(offsetof(S_NetQuantization, scale) == 0x60, "S_NetQuantization layout");

// __ftol: the 64-bit conversion's low word (NaN, infinities: 0; out of the int's range: wrapped).
uint32_t Quantize(const S_NetQuantization &q, int i, float value)
{
    return static_cast<uint32_t>(static_cast<int64_t>((value - q.offset[i]) * q.scale[i]));
}

// The original loads the read bits as an int (FILD: exact) and divides in the game's single precision: one rounding
// (a float conversion first would round twice past 24 bits).
float Dequantize(const S_NetQuantization &q, int i, uint32_t raw)
{
    return static_cast<float>(static_cast<double>(static_cast<int>(raw)) / q.scale[i]) + q.offset[i];
}

} // namespace

bool C_NetMessage::WriteQuantized(const float *values, const S_NetQuantization *quantization, uint8_t mask)
{
    const S_NetQuantization &q = *quantization;
    if (mask & 1)
        WriteBits(Quantize(q, 0, values[0]), q.bits[0]);
    if (mask & 2) {
        // y carries a presence bit: values in its dead zone are not sent (as the original's x87 compares: a NaN y is
        // kept, then not sent)
        const float y = values[1] < q.min[1] ? q.min[1] : values[1];
        if (!(q.deadZone[1] < std::fabs(y))) {
            WriteBits(0, 1);
        } else {
            WriteBits(1, 1);
            WriteBits(Quantize(q, 1, y), q.bits[1]);
        }
    }
    if (mask & 4)
        WriteBits(Quantize(q, 2, values[2]), q.bits[2]);
    // Whether any component lies outside its dead zone (all three read, whatever the mask: the
    // callers pass three).
    return std::fabs(values[0]) > q.deadZone[0] || std::fabs(values[1]) > q.deadZone[1] ||
           std::fabs(values[2]) > q.deadZone[2];
}

void C_NetMessage::ReadQuantized(float *values, const S_NetQuantization *quantization, uint32_t mask)
{
    const S_NetQuantization &q = *quantization;
    values[0] = (mask & 1) ? Dequantize(q, 0, ReadBits(q.bits[0])) : 0.0f;
    values[1] = (mask & 2) && ReadBits(1) ? Dequantize(q, 1, ReadBits(q.bits[1])) : 0.0f;
    values[2] = (mask & 4) ? Dequantize(q, 2, ReadBits(q.bits[2])) : 0.0f;
    for (int i = 0; i < 3; ++i) {
        if (std::fabs(values[i]) < q.deadZone[i])
            values[i] = 0.0f;
    }
}

void S_NetQuantization::Setup(const S_vector4 &span, const S_vector4 &from, const S_vector4 &step,
                              int unknown)              // 0x0073dbb0 (__fastcall: this, span)
{
    const float froms[4] = {from.x, from.y, from.z, from.w};
    const float spans[4] = {span.x, span.y, span.z, span.w};
    const float steps[4] = {step.x, step.y, step.z, step.w};
    for (int i = 0; i < 4; ++i) {
        offset[i] = froms[i];
        min[i] = froms[i];
        range40[i] = spans[i];
        range[i] = spans[i];
        deadZone[i] = steps[i];
    }
    unknown70 = unknown;
    // The original works the logarithms out with FYL2X, which the game's single precision does not round (ln 2 kept as
    // a double), then divides in single precision: an exact power of two gives its exponent (8192: 14 bits). The
    // quotient rounded to float as the division does, floor and + 1 in double, __ftol.
    const double ln2 = std::log(2.0);
    for (int i = 0; i < 3; ++i) {
        const float ratio = spans[i] / steps[i];
        const float log2 = static_cast<float>(std::log(static_cast<double>(ratio)) / ln2);
        bits[i] = static_cast<int>(static_cast<int64_t>(std::floor(static_cast<double>(log2)) + 1.0));
    }
    for (int i = 0; i < 3; ++i)
        scale[i] = static_cast<float>(static_cast<double>(bits[i] > 0 ? BitMask(bits[i]) : 0u) / spans[i]);
}

bool S_NetQuantization::Contains(const float *v) const
{
    // As the original's x87 compares: each test fails only on "below" / "above", so a NaN x or y passes; z's last test
    // fails on a NaN too.
    return !(v[0] < offset[0]) && !(range40[0] + offset[0] < v[0]) && !(v[1] < offset[1]) &&
           !(range40[1] + offset[1] < v[1]) && !(v[2] < offset[2]) && v[2] <= range40[2] + offset[2];
}

bool S_NetQuantization::WithinSteps(const float *v) const
{
    return std::fabs(v[0]) < deadZone[0] && std::fabs(v[1]) < deadZone[1] && std::fabs(v[2]) < deadZone[2];
}

void C_NetMessage::WritePosition(const S_vector &pos)
{
    WriteQuantized(&pos.x, GetSender(-1), 7);
}

void C_NetMessage::ReadPosition(S_vector &pos)
{
    float v[3];
    ReadQuantized(v, GetSender(-1), 7);
    pos = S_vector(v[0], v[1], v[2]);
}

// The original's FPATAN, FSIN, FCOS and asin keep more than a float's bits until stored: each angle and sine is its
// double rounded to float, and the products (cos x cos) round once, as the x87 multiplies them.
namespace {

float Heading(const S_vector &v) { return static_cast<float>(std::atan2(static_cast<double>(v.z), static_cast<double>(v.x))); }
float Pitch(const S_vector &v) { return GameAsin(v.y); }
float Cos(float a) { return static_cast<float>(std::cos(static_cast<double>(a))); }
float Sin(float a) { return static_cast<float>(std::sin(static_cast<double>(a))); }
// (heading, pitch) back to a unit vector.
S_vector FromAngles(float heading, float pitch)
{
    const double cosPitch = std::cos(static_cast<double>(pitch));
    return S_vector(static_cast<float>(std::cos(static_cast<double>(heading)) * cosPitch), Sin(pitch),
                    static_cast<float>(std::sin(static_cast<double>(heading)) * cosPitch));
}

} // namespace

void C_NetMessage::WriteDirection(const S_vector &dir, int playerIndex)
{
    const float heading[3] = {Heading(dir), 0.0f, 0.0f};   // (the result reads all three)
    WriteQuantized(heading, GetRecipient(playerIndex), 1);
}

void C_NetMessage::ReadDirection(S_vector &dir, int playerIndex)
{
    float v[3];
    ReadQuantized(v, GetRecipient(playerIndex), 1);
    dir = S_vector(Cos(v[0]), 0.0f, Sin(v[0]));
}

void C_NetMessage::WriteDirection3D(const S_vector &dir, int playerIndex)
{
    const float angles[3] = {Heading(dir), Pitch(dir), 0.0f};   // heading, pitch
    WriteQuantized(angles, GetRecipient(playerIndex), 3);
}

void C_NetMessage::ReadDirection3D(S_vector &dir, int playerIndex)
{
    float v[3];
    ReadQuantized(v, GetRecipient(playerIndex), 3);
    dir = FromAngles(v[0], v[1]);
}

void C_NetMessage::WriteAxisAngle(const S_vector &axis, float angle, int playerIndex)
{
    const float v[3] = {Heading(axis), Pitch(axis), angle};   // heading, pitch, angle
    WriteQuantized(v, GetRecipient(playerIndex), 7);
}

void C_NetMessage::ReadAxisAngle(S_vector &axis, float &angle, int playerIndex)
{
    float v[3];
    ReadQuantized(v, GetRecipient(playerIndex), 7);
    axis = FromAngles(v[0], v[1]);
    angle = v[2];
}
