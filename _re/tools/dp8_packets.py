"""Decodes DirectPlay 8's datagrams (the session's port; net/transport_native.h): the enumeration ([MC-DPLHP]), the
connections' frames ([MC-DPL8R]: CONNECT / CONNECTED / SACK / HARD_DISCONNECT, the data frames) and the session's
core messages in them ([MC-DPL8CS]: connect info, connect failed, terminate session), and DirectPlay Voice's first
byte ([MC-DPLVP]).

Reads either log:
  - the native transport's trace (HD2_NET_TRACE=<file>): {"t", "ep" (host / client), "d" (in / out), "peer", "hex"}
  - ds_relay.py's log: {"t", "d" (c>s / s>c), "i" (the port's index: 0 is DirectPlay's), "peer", "hex"}; only index 0

Usage: python dp8_packets.py LOG [--raw]
"""
import json
import struct
import sys

COMMAND = [(0x01, "DATA"), (0x02, "REL"), (0x04, "SEQ"), (0x08, "POLL"), (0x10, "NEW"), (0x20, "END"),
           (0x40, "USER1"), (0x80, "USER2")]
CONTROL = [(0x01, "RETRY"), (0x02, "KEEPALIVE"), (0x04, "COALESCE"), (0x08, "END_STREAM"), (0x10, "SACK1"),
           (0x20, "SACK2"), (0x40, "SEND1"), (0x80, "SEND2")]
CFRAMES = {1: "CONNECT", 2: "CONNECTED", 3: "CONNECTED_SIGNED", 4: "HARD_DISCONNECT", 6: "SACK"}
CORE = {0xC1: "PLAYER_CONNECT_INFO", 0xC2: "SEND_CONNECT_INFO", 0xC3: "ACK_CONNECT_INFO", 0xC5: "CONNECT_FAILED",
        0xD1: "DESTROY_PLAYER", 0xD6: "REQ_UPDATE_INFO", 0xDB: "UPDATE_INFO", 0xDF: "TERMINATE_SESSION",
        0xE0: "REQ_PROCESS_COMPLETION", 0xE1: "PROCESS_COMPLETION"}
VOICE = {0x51: "CONNECTREQUEST", 0x52: "CONNECTACCEPT", 0x53: "CONNECTREFUSE", 0x03: "SESSIONLOST"}


def flags(value, table):
    return "|".join(name for bit, name in table if value & bit) or "0"


def u32(b, at):
    return struct.unpack_from("<I", b, at)[0]


def utf16(b, offset, size, base):
    if not offset or not size:
        return ""
    return b[base + offset:base + offset + size].decode("utf-16-le", "replace").rstrip("\0")


def core(b):
    """A core message (a USER_1 payload): its type and fields."""
    if len(b) < 4:
        return "core ?"
    kind = u32(b, 0)
    name = CORE.get(kind, "0x%X" % kind)
    text = name
    body = 4
    if kind == 0xC1 and len(b) >= 4 + 48 + 32:
        f = struct.unpack_from("<12I", b, 4)
        text += " flags %X dnet %d name '%s' connectData %d bytes" % (f[0], f[1], utf16(b, f[2], f[3], body), f[9])
    elif kind == 0xC2 and len(b) >= 4 + 8 + 0x50 + 20:
        reply_off, reply_size = struct.unpack_from("<2I", b, 4)
        desc = struct.unpack_from("<12I", b, 12)
        dpnid, version, _, entries, _members = struct.unpack_from("<5I", b, 12 + 0x50)
        text += " flags %X players %d/%d session '%s' dpnid %08X ver %d entries %d" % (
            desc[1], desc[3], desc[2], utf16(b, desc[4], desc[5], body), dpnid, version, entries)
        at = 12 + 0x50 + 20
        for _ in range(min(entries, 16)):
            if at + 48 > len(b):
                break
            e = struct.unpack_from("<12I", b, at)
            text += "\n        entry %08X flags %X ver %d dnet %d name '%s'" % (e[0], e[2], e[3], e[5],
                                                                             utf16(b, e[6], e[7], body))
            at += 48
        if reply_off:
            text += "\n        reply " + b[body + reply_off:body + reply_off + reply_size].hex()
    elif kind == 0xC5 and len(b) >= 16:
        hr, off, size = struct.unpack_from("<3I", b, 4)
        text += " hr %08X reply %s" % (hr, b[body + off:body + off + size].hex() if off else "-")
    elif kind == 0xD1 and len(b) >= 20:
        text += " dpnid %08X reason %d" % (u32(b, 4), u32(b, 16))
    return text


def frame(b):
    if not b:
        return "empty"
    if b[0] == 0 and len(b) >= 4:
        key = struct.unpack_from("<H", b, 2)[0]
        if b[1] == 2:
            guid = b[5:21].hex() if len(b) > 4 and b[4] == 1 else "-"
            payload = b[21:] if len(b) > 4 and b[4] == 1 else b[5:]
            return "EnumQuery key %04X guid %s payload %s" % (key, guid, payload.hex())
        if b[1] == 3 and len(b) >= 4 + 8 + 0x50:
            _, reply_size = struct.unpack_from("<2I", b, 4)
            d = struct.unpack_from("<12I", b, 12)
            return "EnumResponse key %04X flags %X players %d/%d session '%s' reply %d bytes" % (
                key, d[1], d[3], d[2], utf16(b, d[4], d[5], 4), reply_size)
        return "enum ? %s" % b.hex()
    if len(b) >= 12 and b[0] in (0x80, 0x88):
        op = b[1]
        name = CFRAMES.get(op, "CFRAME 0x%X" % op)
        if op == 6:
            text = "SACK flags %X retry %d nseq %d nrcv %d" % (b[2], b[3], b[4], b[5])
            at = 12
            for bit, label in ((2, "sack1"), (4, "sack2"), (8, "send1"), (16, "send2")):
                if b[2] & bit and at + 4 <= len(b):
                    text += " %s %08X" % (label, u32(b, at))
                    at += 4
            return text
        if len(b) >= 16:
            return "%s%s msg %d rsp %d ver %08X sess %08X" % (name, " POLL" if b[0] & 8 else "", b[2], b[3],
                                                              u32(b, 4), u32(b, 8))
        return name
    if len(b) >= 4 and b[0] & 1:
        cmd, ctl, seq, nrcv = b[0], b[1], b[2], b[3]
        at = 4
        masks = []
        for bit, label in ((0x10, "sack1"), (0x20, "sack2"), (0x40, "send1"), (0x80, "send2")):
            if ctl & bit and at + 4 <= len(b):
                masks.append("%s %08X" % (label, u32(b, at)))
                at += 4
        payload = b[at:]
        text = "DFRAME seq %d nrcv %d [%s] [%s]" % (seq, nrcv, flags(cmd, COMMAND), flags(ctl, CONTROL))
        if masks:
            text += " " + " ".join(masks)
        if ctl & 0x02 and len(payload) == 4:
            text += " keep-alive sess %08X" % u32(payload, 0)
        elif cmd & 0x40 and not ctl & 0x04 and cmd & 0x10:
            text += "\n      " + core(payload)
        elif cmd & 0x80 and payload:
            text += "\n      voice %s %s" % (VOICE.get(payload[0], "0x%X" % payload[0]), payload[1:].hex())
        elif payload:
            text += "\n      %d bytes %s" % (len(payload), payload[:32].hex())
        return text
    return "? %s" % b.hex()


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 1
    raw = "--raw" in sys.argv
    for line in open(sys.argv[1], encoding="utf-8"):
        line = line.strip()
        if not line:
            continue
        j = json.loads(line)
        if "i" in j and j["i"] != 0:
            continue
        b = bytes.fromhex(j["hex"])
        side = j.get("ep", "")
        direction = j["d"]
        print("%9.3f %-6s %-3s %-21s %s" % (float(j["t"]), side, direction, j.get("peer", ""), frame(b)))
        if raw:
            print("          " + b.hex())
    return 0


if __name__ == "__main__":
    sys.exit(main())
