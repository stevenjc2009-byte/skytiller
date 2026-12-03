#!/usr/bin/env python3
"""lossy.py - a UDP proxy between the game / netbot and the server with settable delay, jitter, loss,
duplicates and reordering. Both directions get the same treatment (each one-way: --delay is one way).

  py -3 lossy.py --listen 26000 --server 127.0.0.1:25580 --delay 40 --jitter 10 --loss 2 --dup 1 --reorder 5
  options: --seed N   --stats FILE (counters rewritten every second)   --cut-at SECONDS --cut-for SECONDS
           (a total blackout, both directions, starting SECONDS after start)
"""
import argparse
import heapq
import json
import random
import select
import socket
import sys
import time


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--listen", type=int, required=True)
    ap.add_argument("--server", required=True, help="HOST:PORT")
    ap.add_argument("--bind", default="127.0.0.1")
    ap.add_argument("--delay", type=float, default=0.0, help="ms, each way")
    ap.add_argument("--jitter", type=float, default=0.0, help="ms, uniform 0..jitter added per datagram")
    ap.add_argument("--loss", type=float, default=0.0, help="percent")
    ap.add_argument("--dup", type=float, default=0.0, help="percent of datagrams sent twice")
    ap.add_argument("--reorder", type=float, default=0.0, help="percent held back an extra 20..80 ms")
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--stats", default="")
    ap.add_argument("--cut-at", type=float, default=-1.0)
    ap.add_argument("--cut-for", type=float, default=0.0)
    a = ap.parse_args()
    rng = random.Random(a.seed)
    host, _, port = a.server.rpartition(":")
    srv = (host, int(port))
    front = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    front.bind((a.bind, a.listen))
    ups = {}                       # client addr -> upstream socket
    back = {}                      # upstream socket -> client addr
    q = []                         # (due, n, sock, dest, data)
    n = 0
    st = {"in": 0, "dropped": 0, "dup": 0, "reordered": 0, "sent": 0, "cut": 0}
    t0 = time.time()
    last_stats = 0.0
    print("lossy: %s:%d -> %s  delay=%g jitter=%g loss=%g dup=%g reorder=%g" %
          (a.bind, a.listen, a.server, a.delay, a.jitter, a.loss, a.dup, a.reorder), flush=True)

    def push(sock, dest, data):
        nonlocal n
        st["in"] += 1
        now = time.time()
        if a.cut_at >= 0 and a.cut_at <= now - t0 < a.cut_at + a.cut_for:
            st["cut"] += 1
            return
        if rng.random() * 100.0 < a.loss:
            st["dropped"] += 1
            return
        copies = 1
        if rng.random() * 100.0 < a.dup:
            copies = 2
            st["dup"] += 1
        for _ in range(copies):
            d = a.delay + (rng.random() * a.jitter if a.jitter > 0 else 0.0)
            if a.reorder > 0 and rng.random() * 100.0 < a.reorder:
                d += 20.0 + rng.random() * 60.0
                st["reordered"] += 1
            n += 1
            heapq.heappush(q, (now + d / 1000.0, n, sock, dest, data))

    while True:
        timeout = 0.05
        if q:
            timeout = max(0.0, min(timeout, q[0][0] - time.time()))
        rl, _, _ = select.select([front] + list(ups.values()), [], [], timeout)
        for s in rl:
            try:
                data, addr = s.recvfrom(4096)
            except (ConnectionResetError, OSError):
                continue
            if s is front:
                if addr not in ups:
                    u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
                    u.bind(("0.0.0.0", 0))
                    ups[addr] = u
                    back[u] = addr
                push(ups[addr], srv, data)
            else:
                push(front, back[s], data)
        now = time.time()
        while q and q[0][0] <= now:
            _, _, sock, dest, data = heapq.heappop(q)
            try:
                sock.sendto(data, dest)
                st["sent"] += 1
            except OSError:
                pass
        if a.stats and now - last_stats >= 1.0:
            last_stats = now
            try:
                with open(a.stats, "w") as f:
                    json.dump(st, f)
            except OSError:
                pass


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        sys.exit(0)
