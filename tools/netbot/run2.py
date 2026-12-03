"""run2.py - the lossy and hostile scenarios (run.py has the others).
   py -3 run2.py lossy hostile [--sab]"""
import os
import random
import socket
import struct
import sys
import time

import nbrun as N
import run as R
R.ports = iter(range(26500, 26900, 5))


def lossy(sab):
    # 100 ms round trip (50 each way), 10 ms jitter, 5 percent loss, 1 percent duplicates not used
    return R.see(sab, delay=50, jitter=10, loss=5, tol=200.0, label="lossy 5%% loss, 100 ms RTT", secs=40)


def raw_junk(port, secs, seed=5):
    """Random datagrams straight at the server: noise, truncated headers, right magic with random bodies, 1400 byte blobs."""
    rnd = random.Random(seed)
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    n = 0
    t0 = time.time()
    while time.time() - t0 < secs:
        k = rnd.randrange(5)
        if k == 0:
            d = os.urandom(rnd.randrange(0, 1400))
        elif k == 1:
            d = struct.pack("<HB", 0x5354, 1) + os.urandom(rnd.randrange(0, 12))
        elif k == 2:
            d = struct.pack("<HBBIHHI", 0x5354, 1, 0, 0, 1, 0, 0) + os.urandom(rnd.randrange(0, 600))
        elif k == 3:
            d = b"\xff" * 1400
        else:
            d = b""
        s.sendto(d, ("127.0.0.1", port))
        n += 1
        time.sleep(0.005)
    return n


def hostile(sab):
    port = next(R.ports)
    srv = N.server(port, R.fresh("hostile"), tag="srv_h")
    script = "waitjoin 30\nspawn rocket %s\nascend 60000\nwait %d\nexit"
    a = N.bot(port, "ANN", script % ("R1", 40), "hs_ann", pad=0, cid=1)
    b = N.bot(port, "BOB", script % ("R2", 40), "hs_bob", pad=1, cid=2,
              extra=["--mut-out", 300, "--mut-in", 300, "--junk", 50, "--seed", 9])
    time.sleep(8)
    if sab:
        N.stop(srv)                      # sabotage: the server dies, "server alive" must go red
    sent = raw_junk(port, 25)
    N.wait_exit([a, b], 60)
    alive = srv.poll() is None
    la, lb = N.parse("hs_ann"), N.parse("hs_bob")
    # the server must still serve a fresh player after all that
    c = N.bot(port, "CAL", "waitjoin 10\nwaitcraft R1 10\nwait 3\nexit", "hs_cal", pad=0, cid=3)
    N.wait_exit([c], 40)
    lc = N.parse("hs_cal")
    N.stop_all()
    fa = {x["name"]: x for x in N.final(la).values()}
    fc = {x["name"] for x in N.final(lc).values()}
    ok = alive and a.returncode == 0 and "R1" in fa and fa["R1"]["parts"] > 0 and c.returncode == 0 and "R1" in fc
    log = open(N.RUN / "srv_h.log", errors="replace").read()
    tail = " | ".join(log.strip().splitlines()[-3:])[:300]
    return N.record("hostile packets, server survives" + (" [SABOTAGE server killed]" if sab else ""), ok,
                    "raw junk datagrams sent=%d | hostile bot (mut-out 30%%, mut-in 30%%, junk 50/s) rc=%s\n"
                    "server alive after=%s | clean ANN rc=%s R1 intact=%s | fresh player CAL rc=%s sees R1=%s\nserver log tail: %s"
                    % (sent, b.returncode, alive, a.returncode, fa.get("R1", {}).get("parts"), c.returncode, "R1" in fc, tail))


def soak(sab, secs=600):
    port = next(R.ports)
    srv = N.server(port, R.fresh("soak"), tag="srv_s")
    script = "waitjoin 30" + chr(10) + "spawn rocket %s" + chr(10) + "orbit 200000 10" + chr(10) + "wait %d" + chr(10) + "exit"
    a = N.bot(port, "ANN", script % ("R1", secs), "sk_ann", pad=0, cid=1, hz=1)
    b = N.bot(port, "BOB", script % ("R2", secs), "sk_bob", pad=1, cid=2, hz=1)
    N.wait_exit([a, b], secs + 90)
    alive = srv.poll() is None
    la, lb = N.parse("sk_ann"), N.parse("sk_bob")
    N.stop_all()
    def rss(l):
        v = [int(x["rss"]) for x in l["N"] if "rss" in x]
        return (v[len(v) // 10], v[-1]) if len(v) > 20 else (0, 0)
    ra, rb = rss(la), rss(lb)
    states = {x["st"] for l in (la, lb) for x in l["N"] if "st" in x}
    ok = alive and a.returncode == 0 and b.returncode == 0 and ra[1] - ra[0] < 4096 and rb[1] - rb[0] < 4096 and len(N.final(la)) == 2
    return N.record("soak %d s, two bots" % secs, ok,
                    "server alive=%s rcs=%s/%s | bot rss KB at 10%%->end: ANN %s BOB %s (limit +4096) | net states seen %s | crafts at end ANN=%d BOB=%d"
                    % (alive, a.returncode, b.returncode, ra, rb, sorted(states), len(N.final(la)), len(N.final(lb))))


SCN = {"lossy": lossy, "hostile": hostile, "soak": soak}

if __name__ == "__main__":
    sab = "--sab" in sys.argv
    try:
        for n in [a for a in sys.argv[1:] if not a.startswith("--")] or list(SCN):
            SCN[n](sab)
    finally:
        N.stop_all()
