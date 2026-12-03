"""net_echo.py - UDP echo server for the Skytiller network probe (tools/emu/net_probe.txt).

Usage: py -3 tools/emu/net_echo.py [--port 25581] [--duration 120] [--loss 0] [--delay-ms 0]
Binds 0.0.0.0, sends every datagram straight back to its sender, prints a count line every
second and a TOTAL line at the end (Ctrl-C or --duration seconds). --loss drops that percent of
datagrams, --delay-ms holds each echo that long (poor-link rehearsal).
"""
import argparse
import random
import socket
import threading
import time


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=25581)
    ap.add_argument("--duration", type=float, default=0.0, help="seconds to run, 0 = until Ctrl-C")
    ap.add_argument("--loss", type=float, default=0.0, help="percent of datagrams dropped")
    ap.add_argument("--delay-ms", type=float, default=0.0)
    a = ap.parse_args()
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind(("0.0.0.0", a.port))
    s.settimeout(0.2)
    n = nb = dropped = 0
    peers = set()
    t0 = last = time.time()
    print(f"echo on 0.0.0.0:{a.port} loss {a.loss}% delay {a.delay_ms} ms", flush=True)
    try:
        while a.duration <= 0 or time.time() - t0 < a.duration:
            try:
                data, addr = s.recvfrom(65535)
            except socket.timeout:
                data = None
            if data is not None:
                n += 1
                nb += len(data)
                peers.add(addr)
                if random.random() * 100.0 < a.loss:
                    dropped += 1
                elif a.delay_ms > 0:
                    threading.Timer(a.delay_ms / 1000.0, s.sendto, (data, addr)).start()
                else:
                    s.sendto(data, addr)
            if time.time() - last >= 1.0:
                last = time.time()
                print(f"t={last - t0:5.1f}s datagrams={n} bytes={nb} dropped={dropped} peers={len(peers)}", flush=True)
    except KeyboardInterrupt:
        pass
    print(f"TOTAL datagrams={n} bytes={nb} dropped={dropped} peers={sorted(peers)}", flush=True)


if __name__ == "__main__":
    main()
