# Decodes the game transport's datagrams (port + 1) from ds_relay.py's logs (phase 3 of the server review): RUN is a
# folder holding relay.jsonl. Unseals them (3-byte checksum, then 32-bit words XORed with size * 0x800 + 0x1742BDCD),
# reads the message (type 8, connection 8; type 1: the reliable channels' acks 2 x 24 bits, a count 8 and the
# packets: channel 2, size 16, kind 6, sequence 23, session 1, the data) and counts the packets per (direction,
# channel, kind, data size). Fragments (unsealed byte 0: index | 0x80, then the message number, 32 bits, its top bit on
# the last; up to 500 bytes each) are joined per direction; the message shows at its last fragment ("frag" before).
# Usage: python ds_packets.py RUN...           counts side by side
#        python ds_packets.py --dump RUN DIR   every packet of one direction ("s>c"/"c>s"): time, channel, kind, data hex
import collections, json, sys

KEY = 0x1742BDCD


def unseal(raw):
    size = len(raw) - 3
    key = (size * 0x800 + KEY) & 0xFFFFFFFF
    b = bytearray(raw)
    for i in range(size >> 2):
        o = 3 + 4 * i
        w = int.from_bytes(b[o:o + 4], "little") ^ key
        b[o:o + 4] = w.to_bytes(4, "little")
    return bytes(b[3:])


class Bits:
    def __init__(self, data):
        self.v = int.from_bytes(data, "little")
        self.n = len(data) * 8
        self.pos = 0

    def take(self, n):
        r = (self.v >> self.pos) & ((1 << n) - 1)
        self.pos += n
        return r

    def raw(self, count):
        # WriteRawBytes: byte-aligned first.
        self.pos = (self.pos + 7) & ~7
        start = self.pos // 8
        self.pos += count * 8
        return self.v.to_bytes(self.n // 8, "little")[start:start + count]


FRAGMENTS = {}


def packets(raw, direction=""):
    data = unseal(raw)
    if data and data[0] & 0x80:
        number = int.from_bytes(data[1:5], "little")
        key = (direction, number & 0x7FFFFFFF)
        parts = FRAGMENTS.setdefault(key, {})
        parts[data[0] & 0x7F] = data[5:]
        if number & 0x80000000:
            parts["last"] = data[0] & 0x7F
        last = parts.get("last")
        if last is None or any(i not in parts for i in range(last + 1)):
            return [("frag", None, None, b"")]
        data = b"".join(parts[i] for i in range(last + 1))
        del FRAGMENTS[key]
    s = Bits(data)
    mtype, conn = s.take(8), s.take(8)
    if mtype != 1:
        return [("msg%d" % mtype, None, None, b"")]
    s.take(24)
    s.take(24)
    out = []
    for _ in range(s.take(8)):
        ch, size, kind, seq, sess = s.take(2), s.take(16), s.take(6), s.take(23), s.take(1)
        if size > 2000:
            out.append(("bad", ch, kind, b""))
            break
        out.append(("pk", ch, kind, s.raw(size)))
    return out


def load(run):
    return [x for x in map(json.loads, open(run + "/relay.jsonl")) if x["i"] == 1]


if sys.argv[1] == "--dump":
    run, d = sys.argv[2], sys.argv[3]
    rows = [x for x in load(run) if x["d"] == d]
    t0 = rows[0]["t"]
    for x in rows:
        for what, ch, kind, body in packets(bytes.fromhex(x["hex"]), d):
            print("%7.2f %s ch%s k%s %3d %s" % (x["t"] - t0, what, ch, kind, len(body), body.hex()))
    sys.exit()

runs = sys.argv[1:]
counts = {}
for r in runs:
    c = collections.Counter()
    for x in load(r):
        for what, ch, kind, body in packets(bytes.fromhex(x["hex"]), r + x["d"]):
            c[(x["d"][:3], what, ch, kind, len(body))] += 1
    counts[r] = c
keys = sorted(set().union(*counts.values()), key=str)
print("%-34s" % "dir what ch kind size", " ".join("%7s" % r for r in runs))
for k in keys:
    print("%-34s" % (k,), " ".join("%7d" % counts[r][k] for r in runs))
