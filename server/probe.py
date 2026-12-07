#!/usr/bin/env python3
"""probe.py - a tiny UDP client for the Skytiller server: HELLO -> WELCOME -> CLOCK.

  py -3 probe.py [--host 127.0.0.1] [--port 25580] [--code TEXT] [--name Probe] [--cid N]
                 [--hold SECONDS] [--bye]

The join code is read from the SKYTILLER_CODE environment variable when --code is not given, so
scripts need not put it on a command line (where `ps` shows it to every user on the machine).

Prints the WELCOME (player, world time) and the last CLOCK it saw. Exit 0 = got both, 1 = no answer.
Used to check an install from outside (install.sh / proxmox-install.sh) and in the server proof.
"""
import argparse
import os
import socket
import struct
import sys
import time

MAGIC, PROTO, GAME = 0x5354, 1, 4     # PROTO: net_proto.h NET_WIRE_VER; GAME: NET_PROTO_VER
NM_HELLO, NM_WELCOME, NM_REFUSE, NM_CLOCK, NM_BYE = 1, 2, 3, 7, 19


def s8(text):
    b = text.encode("ascii", "replace")[:11]
    return bytes([len(b)]) + b


def hello_datagram(name, code, cid):
    body = struct.pack("<H", GAME) + s8(name) + s8(code) + struct.pack("<IB", cid, 0)
    msg = bytes([NM_HELLO | 0x80]) + struct.pack("<H", 4 + len(body)) + struct.pack("<HBB", 0, 0, 1) + body
    return struct.pack("<HBBIHHI", MAGIC, PROTO, 0, 0, 1, 0, 0) + msg


def parse(data):
    """Yield (type, payload) of every message in one datagram."""
    if len(data) < 16:
        return
    magic, proto = struct.unpack_from("<HB", data, 0)
    if magic != MAGIC or proto != PROTO:
        return
    seq = struct.unpack_from("<H", data, 8)[0]
    pos, out = 16, []
    while pos + 3 <= len(data):
        t, ln = data[pos], struct.unpack_from("<H", data, pos + 1)[0]
        body = data[pos + 3:pos + 3 + ln]
        pos += 3 + ln
        if t & 0x80:
            body = body[4:]                      # rseq, frag, nfrag (probe only sees small whole messages)
        out.append((t & 0x7F, body))
    return seq, out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", default="127.0.0.1")
    ap.add_argument("--port", type=int, default=25580)
    ap.add_argument("--code", default=os.environ.get("SKYTILLER_CODE", ""))
    ap.add_argument("--name", default="Probe")
    ap.add_argument("--cid", type=int, default=0x50524F42)
    ap.add_argument("--hold", type=float, default=2.0)
    ap.add_argument("--bye", action="store_true")
    a = ap.parse_args()
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.settimeout(0.2)
    dest = (a.host, a.port)
    token, my_seq, last_in = 0, 2, 0
    welcome = clock = None
    t0 = time.time()
    last_hello = 0.0
    while time.time() - t0 < 5.0 + a.hold:
        now = time.time()
        if token == 0 and now - last_hello > 1.0:
            sock.sendto(hello_datagram(a.name, a.code, a.cid), dest)
            last_hello = now
        elif token and welcome is not None:                      # ack what we got, keep the link alive
            sock.sendto(struct.pack("<HBBIHHI", MAGIC, PROTO, 0, token, my_seq, last_in, 0), dest)
            my_seq = (my_seq + 1) & 0xFFFF or 1
        try:
            data, _ = sock.recvfrom(2048)
        except socket.timeout:
            data = None
        if data:
            p = parse(data)
            if p:
                last_in = p[0]
                for t, body in p[1]:
                    if t == NM_REFUSE:
                        print("REFUSED reason=%d" % body[0])
                        return 1
                    if t == NM_WELCOME and welcome is None:
                        tok, player, pad, wt, ms = struct.unpack("<IBBdI", body[:18])
                        token, welcome = tok, (player, wt)
                        print("WELCOME player=%d worldTime=%.3f" % (player, wt))
                    elif t == NM_CLOCK:
                        ms, wt, warp = struct.unpack("<IdB", body[:13])
                        clock = (wt, warp)
        if welcome and clock and time.time() - t0 > a.hold:
            break
    if a.bye and token:
        sock.sendto(struct.pack("<HBBIHHI", MAGIC, PROTO, 0, token, my_seq, last_in, 0) + bytes([NM_BYE]) + struct.pack("<H", 0), dest)
    if welcome and clock:
        print("CLOCK worldTime=%.3f warp=%d" % clock)
        return 0
    print("no answer" if not welcome else "welcome but no clock")
    return 1


if __name__ == "__main__":
    sys.exit(main())
