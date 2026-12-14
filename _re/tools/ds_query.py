"""Sends GameSpy queries (the legacy \\status\\ kind and qr2 0xFE 0xFD) to a dedicated server's query port (its port + 3)
and prints each reply (repr). Phase 3 of the server review compares the original's and the port's output.

Usage: python ds_query.py HOST QUERYPORT
"""
import socket
import sys

host, port = sys.argv[1], int(sys.argv[2])
REQUESTS = [
    ("legacy status", b"\\status\\"),
    ("legacy basic", b"\\basic\\"),
    ("legacy info", b"\\info\\"),
    ("legacy rules", b"\\rules\\"),
    ("legacy players", b"\\players\\"),
    ("qr2 all", b"\xfe\xfd\x00" + b"\x01\x02\x03\x04" + b"\xff\xff\xff"),
    ("qr2 server keys", b"\xfe\xfd\x00" + b"\x01\x02\x03\x05" + b"\xff\x00\x00"),
    ("qr2 players", b"\xfe\xfd\x00" + b"\x01\x02\x03\x06" + b"\x00\xff\x00"),
    ("qr2 teams", b"\xfe\xfd\x00" + b"\x01\x02\x03\x07" + b"\x00\x00\xff"),
    ("qr2 challenge", b"\xfe\xfd\x09" + b"\x01\x02\x03\x08"),
    ("garbage", b"\x00\x01\x02"),
]
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.settimeout(1.5)
for name, data in REQUESTS:
    s.sendto(data, (host, port))
    replies = []
    try:
        while True:
            reply, _ = s.recvfrom(65536)
            replies.append(reply)
            s.settimeout(0.3)
    except socket.timeout:
        pass
    s.settimeout(1.5)
    print("== %s (%d replies)" % (name, len(replies)))
    for r in replies:
        print(repr(r))
