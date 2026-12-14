"""A recording UDP relay between one game client and a dedicated server on the same machine (phase 3 of the server
review). It listens on LISTEN_IP:PORT .. PORT+3 (the server's DirectPlay port, the game's transport, the CD-key
socket, GameSpy's queries) and forwards to SERVER_IP at the same ports; the client joins LISTEN_IP. Every datagram
is logged as a JSON line: time (s), direction ("c>s" / "s>c"), the port's index (0..3), the peer, the client a
server datagram went to ("to"), the bytes (hex). Each client gets its own upstream socket, so several can join.

The relay listens on another of the machine's addresses than the server's (the server binds DirectPlay to the
LAN address). Through 127.0.0.1 the client's DirectPlay
connect never arrived (the transport and CD-key ports did) and it waited at "Connecting to server ..."; through a
virtual adapter's address (VMnet1's 192.168.58.1 here) the join works: pass that as --listen and join it.
_re/tools/ds_packets.py decodes the logged transport datagrams.

Clients on other machines: host the server on another port (--server-port 11011) and listen on 0.0.0.0, so the
relay takes --port on every address and both local (VMnet1) and LAN clients go through it.

Usage: python ds_relay.py --log FILE [--listen 127.0.0.1] [--server 192.168.1.29] [--port 11001]
                          [--server-port 11011] [--seconds N]
"""
import argparse
import json
import select
import socket
import time


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--log", required=True)
    ap.add_argument("--listen", default="127.0.0.1")
    ap.add_argument("--server", default="192.168.1.29")
    ap.add_argument("--port", type=int, default=11001)
    ap.add_argument("--server-port", type=int, default=0)   # the server's, when not --port (0.0.0.0 listening)
    ap.add_argument("--seconds", type=float, default=600)
    args = ap.parse_args()
    server_port = args.server_port or args.port
    listeners = []
    for i in range(4):
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.bind((args.listen, args.port + i))
        listeners.append(s)
    upstream = {}                                         # (index, client address) -> socket
    owner = {}                                            # upstream socket -> (index, client address)
    log = open(args.log, "w")
    start = time.time()
    end = start + args.seconds

    def record(direction, index, peer, data, to=None):
        row = {"t": round(time.time() - start, 4), "d": direction, "i": index, "peer": "%s:%d" % peer}
        if to:
            row["to"] = "%s:%d" % to                      # the client a server datagram went to
        row["hex"] = data.hex()
        log.write(json.dumps(row) + "\n")
        log.flush()

    while time.time() < end:
        sockets = listeners + list(owner)
        ready, _, _ = select.select(sockets, [], [], 0.5)
        for s in ready:
            try:
                data, peer = s.recvfrom(65536)
            except OSError:                               # a reset from an earlier send
                continue
            if s in listeners:
                index = listeners.index(s)
                key = (index, peer)
                if key not in upstream:
                    u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
                    u.bind((args.server, 0))
                    upstream[key] = u
                    owner[u] = key
                record("c>s", index, peer, data)
                upstream[key].sendto(data, (args.server, server_port + index))
            else:
                index, client = owner[s]
                if peer != (args.server, server_port + index):
                    record("s>c?", index, peer, data, client)     # from another server port than the one relayed
                else:
                    record("s>c", index, peer, data, client)
                listeners[index].sendto(data, client)
    log.close()


if __name__ == "__main__":
    main()
