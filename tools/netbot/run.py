"""run.py - netbot scenarios against the real server over real UDP. Each scenario prints PASS / FAIL with
numbers and appends to RESULTS.md. `--sab` runs the sabotaged variant, which must come out FAIL.
   py -3 run.py join see crash dock rejoin restart lossy hostile          (names; --sab for the negative run)
"""
import socket
import struct
import sys
import time

import nbrun as N

ports = iter(range(26100, 26900, 5))


def fresh(tag):
    return "%s-%d" % (tag, int(time.time()))


def join(sab):
    port = next(ports)
    N.server(port, fresh("join"), code="abc")
    hold = "waitjoin 10\nwait 12\nexit"
    a = N.bot(port, "ANN", hold, "join_ann", code="abc", cid=1)
    time.sleep(0.5)
    b = N.bot(port, "BOB", hold, "join_bob", pad=1, code="abc", cid=2)
    time.sleep(0.5)
    bad = N.bot(port, "EVE", "waitjoin 3\nexit", "join_bad", code="abc" if sab else "xyz", cid=3)
    c = N.bot(port, "CY", hold, "join_cy", pad=2, code="abc", cid=5)
    d4 = N.bot(port, "DEE", hold, "join_dee", pad=3, code="abc", cid=6)
    time.sleep(2 if not sab else 0)
    third = N.bot(port, "CAL", "waitjoin 3\nexit", "join_third", code="abc", cid=4)      # the fifth one
    # a HELLO that carries another protocol number in its body (header proto stays right)
    sys.path.insert(0, str(N.ROOT / "server"))
    import probe
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.settimeout(0.3)
    d = bytearray(probe.hello_datagram("ZED", "abc", 9))
    d[16 + 7:16 + 9] = struct.pack("<H", 2 if sab else 1)
    got = None
    for _ in range(6):
        s.sendto(bytes(d), ("127.0.0.1", port))
        try:
            data, _ = s.recvfrom(2000)
            r = probe.parse(data)
            if r:
                for t, body in r[1]:
                    if t == probe.NM_REFUSE:
                        got = body[0]
        except socket.timeout:
            pass
        if got:
            break
    N.wait_exit([bad, third], 15)
    N.wait_exit([a, b, c, d4], 20)
    ra, rb, rbad, rthird = a.returncode, b.returncode, bad.returncode, third.returncode
    srv = open(N.RUN / "srv.log").read() if (N.RUN / "srv.log").exists() else ""
    ok = (ra == 0 and rb == 0 and c.returncode == 0 and d4.returncode == 0 and rbad == 23 and rthird == 21 and got == 2)
    names = [x for x in open(N.RUN / "join_bob.log").read().splitlines() if x.startswith("N ")][-1]
    N.stop_all()
    return N.record("join/refuse" + (" [SABOTAGE]" if sab else ""), ok,
                    "ANN rc=%s BOB rc=%s | wrong code rc=%s (want 23) | fifth player rc=%s (want 21) | version-mismatch REFUSE code=%s (want 2)\nBOB last N line: %s"
                    % (ra, rb, rbad, rthird, got, names[:200]))


def see(sab, delay=0, jitter=0, loss=0, tol=30.0, label="lan", secs=40):
    port = next(ports)
    N.server(port, fresh("see"))
    cp = port
    if delay or loss:
        cp = next(ports)
        N.proxy(cp, port, delay=delay, jitter=jitter, loss=loss, tag="lossy_see")
    script = "waitjoin 30\nspawn rocket %s\nascend 80000\nwait %d\nexit"
    a = N.bot(cp, "ANN", script % ("R1", secs), "see_ann", pad=0, cid=1)
    b = N.bot(cp, "BOB", script % ("R2", secs), "see_bob", pad=1, cid=2)
    N.wait_exit([a, b], secs + 60)
    la, lb = N.parse("see_ann"), N.parse("see_bob")
    N.stop_all()
    e12 = N.see_error(la, lb, 1000001)      # ANN's craft as BOB sees it
    e21 = N.see_error(lb, la, 2000001)
    both = e12 + e21
    mx = max(both) if both else float("nan")
    tol = 0.01 if sab else tol
    ok = bool(both) and mx <= tol and a.returncode == 0 and b.returncode == 0
    # clock: world time of both at the same real moment
    cl = []
    for n1 in la["N"]:
        ms = int(n1["ms"])
        near = [n2 for n2 in lb["N"] if abs(int(n2["ms"]) - ms) < 60]
        if near:
            cl.append(abs(float(n1["t"]) - float(near[0]["t"])))
    alt = max((c["r"][1] for _, _, cr in la["S"] for u, c in cr.items() if u == 1000001), default=0)
    return N.record("two players see each other, %s%s" % (label, " [SABOTAGE tol 0.01 m]" if sab else ""), ok,
                    "samples=%d (ANN seen by BOB %d, BOB seen by ANN %d) | error max=%.2f m p95=%.2f m median=%.2f m (tol %.2f)\n"
                    "world clock difference at the same real moment: max=%.3f s (%d samples)\nrcs ANN=%s BOB=%s | ANN craft max |y|=%.0f m (did it fly?)"
                    % (len(both), len(e12), len(e21), mx, N.pct(both, 0.95), N.pct(both, 0.5), tol,
                       max(cl) if cl else float("nan"), len(cl), a.returncode, b.returncode, alt))


def hit_case(port, speed, dist, grounded, wait_after=16, sab=False):
    tm = int(min(dist, 2000) / max(speed, 1))
    ann = "waitjoin 30\nspawn rocket R1\n%swait %d\nexit" % ("" if grounded else "orbit 200000 10\n", tm + wait_after + 14)
    bob = ("waitjoin 30\nspawn rocket R2\nwaitcraft R1 40\nwait 8\nram R1 %s %s %s\nwait %d\nexit"
           % (speed, dist, "up" if grounded else "track", tm + wait_after))
    tag = "hit%d%s" % (speed, "g" if grounded else "o")
    N.server(port, fresh(tag))
    a = N.bot(port, "ANN", ann, tag + "_ann", pad=0, cid=1)
    b = N.bot(port, "BOB", bob, tag + "_bob", pad=1, cid=2)
    N.wait_exit([a, b], 200)
    la, lb = N.parse(tag + "_ann"), N.parse(tag + "_bob")
    N.stop_all()
    fa, fb = N.final(la), N.final(lb)
    res = []
    agree = set(fa) == set(fb)
    lost = False
    for uid in sorted(set(fa) | set(fb)):
        pa, pb = fa.get(uid), fb.get(uid)
        res.append("uid %d: ANN sees %s, BOB sees %s" % (uid, "%d parts %s" % (pa["parts"], pa["hash"]) if pa else "gone",
                                                          "%d parts %s" % (pb["parts"], pb["hash"]) if pb else "gone"))
        if (pa is None) != (pb is None) or (pa and pb and (pa["parts"], pa["hash"]) != (pb["parts"], pb["hash"])):
            agree = False
    for uid, n0 in ((1000001, 11), (2000001, 11)):
        for fl in (fa, fb):
            if uid not in fl or fl[uid]["parts"] < n0:
                lost = True
    ev = [x for x in lb["E"] + la["E"] if "EXPLODE" in x or "SHATTER" in x][:4]
    return agree, lost, res, ev, a.returncode, b.returncode


def crash(sab, speeds=(10, 50, 200), only=None):
    allok = True
    out = []
    cases = [(s, False) for s in speeds] + [(50, True)]
    if sab:
        cases = cases[:1] + cases[3:]
    for speed, grounded in cases:
        port = next(ports)
        dist = max(120, speed * 6)
        if sab:
            dist = 900000        # never arrives: no hit, so "parts gone" must read false
        agree, lost, res, ev, ra, rb = hit_case(port, speed, dist, grounded, sab=sab)
        ok = agree and lost and ra == 0 and rb == 0
        allok &= ok
        out.append("%s %d m/s: both sides agree=%s, parts lost=%s, rcs %s/%s\n  %s\n  events: %s" %
                   ("landed target," if grounded else "orbit,", speed, agree, lost, ra, rb, "\n  ".join(res), ev))
    return N.record("crash 10/50/200 m/s + landed target" + (" [SABOTAGE no approach]" if sab else ""), allok, "\n".join(out))


def dock(sab):
    port = next(ports)
    N.server(port, fresh("dock"))
    wait_dock = 30 if sab else 1500
    ann = "waitjoin 30\nspawn tugA A1\norbit 200000 20\nwarp 7\nwaitcraft B1 40\nwaitgone B1 %d\nwarp 0\nwait 120\nexit" % wait_dock
    bob = ("waitjoin 30\nspawn tugB B1\nwaitcraft A1 40\norbit 200000 19.7\ndock A1\nwaitdock %d\nprint\nwait 15\nundock\nwait 25\nprint\nexit"
           % wait_dock)
    a = N.bot(port, "ANN", ann, "dock_ann", pad=0, cid=1)
    b = N.bot(port, "BOB", bob, "dock_bob", pad=1, cid=2)
    N.wait_exit([b], wait_dock + 200)
    time.sleep(1)
    la, lb = N.parse("dock_ann"), N.parse("dock_bob")
    N.stop_all()
    ev = [x for x in lb["L"] + lb["E"] + la["E"] if "DOCK" in x.upper() or "dock" in x or "undock" in x]
    def sizes(log):
        return [(round(t, 1), sorted((u, c["owner"], c["parts"]) for u, c in cr.items())) for t, _, cr in log["S"]]
    def first_merge(log):
        base = None
        for t, _, cr in log["S"]:
            if len(cr) == 2 and base is None:
                base = sum(c["parts"] for c in cr.values())
            if base and len(cr) == 1 and sum(c["parts"] for c in cr.values()) == base:
                return t, cr
        return None
    ma, mb = first_merge(la), first_merge(lb)
    tu = None
    for x in lb["L"]:
        if "undock:" in x or "undock request" in x:   # the rider asks the owner (nb_script.c do_undock)
            tu = float(x.split()[0][2:])
    def at(log, t):
        return min(log["S"], key=lambda r: abs(r[0] - t))[2] if log["S"] else {}
    fa, fb = (at(la, tu + 15), at(lb, tu + 15)) if tu else ({}, {})
    ok = bool(ma and mb) and len(fa) == 2 and len(fb) == 2 and {u: (c["owner"], c["parts"]) for u, c in fa.items()} == {u: (c["owner"], c["parts"]) for u, c in fb.items()} and len({c["owner"] for c in fa.values()}) == 2
    return N.record("dock + undock" + (" [SABOTAGE 30 s limit]" if sab else ""), ok,
                    "merged craft seen: ANN %s, BOB %s | 15 s after undock: ANN %s, BOB %s\nevents: %s\nrcs ANN=%s BOB=%s"
                    % (ma and (ma[0], [(u, c["owner"], c["parts"]) for u, c in ma[1].items()]), mb and (mb[0], [(u, c["owner"], c["parts"]) for u, c in mb[1].items()]),
                       [(u, c["owner"], c["parts"]) for u, c in fa.items()], [(u, c["owner"], c["parts"]) for u, c in fb.items()], ev[:10], a.returncode, b.returncode))


def uids_named(log, name):
    return sorted({u for _, _, cr in log["S"] for u, c in cr.items() if c["name"] == name})


def owner_seq(log, name):
    seq = []
    for _, _, cr in log["S"]:
        for u, c in cr.items():
            if c["name"] == name and (not seq or seq[-1][1] != c["owner"]):
                seq.append((u, c["owner"]))
    return seq


def count_named(log, name):
    return max((sum(1 for c in cr.values() if c["name"] == name) for _, _, cr in log["S"]), default=0)


def rejoin(sab):
    """ANN launches R1; the ANN process is killed mid-flight (no BYE); BOB must keep a copy of R1 and take it over;
    ANN restarts with the same name and client id and must get R1 back, one copy only, nothing lost."""
    port = next(ports)
    N.server(port, fresh("rejoin"))
    ann = "waitjoin 30\nspawn rocket R1\norbit 200000 10\nwait 300\nexit"
    bob = "waitjoin 30\nspawn rocket R2\norbit 200000 40\nwaitcraft R1 40\nwait 80\nexit"
    a = N.bot(port, "ANN", ann, "rj_ann1", pad=0, cid=1)
    b = N.bot(port, "BOB", bob, "rj_bob", pad=1, cid=2)
    time.sleep(14)
    N.stop(a)                                   # the drop-out: the process dies, no BYE
    time.sleep(26 if not sab else 2)            # past the 10 s timeout (sabotage: back before it)
    a2 = N.bot(port, "ANN" if not sab else "ZED", "waitjoin 30\nwait 30\nexit", "rj_ann2", pad=0, cid=1 if not sab else 7)
    N.wait_exit([b, a2], 150)
    l1, l2, lb = N.parse("rj_ann1"), N.parse("rj_ann2"), N.parse("rj_bob")
    N.stop_all()
    seq = [o for _, o in owner_seq(lb, "R1")]
    dup = max(count_named(lb, "R1"), count_named(l2, "R1"))
    f2 = N.final(l2)
    r1_2 = [c for c in f2.values() if c["name"] == "R1"]
    # at the end of ANN2's run: R1 is back with ANN (the owner it had at the start)
    ok = len(seq) >= 3 and seq[0] == seq[2] and seq[1] != seq[0] and dup <= 1 and len(r1_2) == 1 and r1_2[0]["owner"] == seq[0]
    return N.record("player drops out and rejoins" + (" [SABOTAGE wrong cid/name]" if sab else ""), ok,
                    "owner of R1 as BOB sees it over time: %s (want A, B, A, then B again when ANN2 leaves) | most R1 copies at once: %d | ANN2 final: %s\nrcs BOB=%s ANN2=%s"
                    % (seq, dup, [(u, c["owner"], c["parts"], c["name"]) for u, c in f2.items()], b.returncode, a2.returncode))


def restart(sab):
    """A: server killed hard mid-game and started again: both running bots reconnect, every craft there once.
    B: then everything is stopped, the server killed again and started on its save; two NEW bots with no spawn
    must see both crafts (R1 and R2 come from the save file)."""
    port = next(ports)
    d = fresh("restart")
    s1 = N.server(port, d)
    ann = "waitjoin 30\nspawn rocket R1\norbit 200000 10\nwait 90\nexit"
    bob = "waitjoin 30\nspawn rocket R2\norbit 200000 40\nwaitcraft R1 40\nwait 90\nexit"
    a = N.bot(port, "ANN", ann, "rs_ann", pad=0, cid=1)
    b = N.bot(port, "BOB", bob, "rs_bob", pad=1, cid=2)
    time.sleep(25)
    N.stop(s1)                                  # hard kill, no clean save
    time.sleep(6)
    N.server(port, d, tag="srv2")
    N.wait_exit([a, b], 120)
    la, lb = N.parse("rs_ann"), N.parse("rs_bob")
    states = [x.split("net state ")[1] for x in la["L"] + lb["L"] if "net state" in x]
    fa, fb = N.final(la), N.final(lb)
    midA = all(count_named(l, n) == 1 for l in (la, lb) for n in ("R1", "R2")) and len(fa) == 2 and len(fb) == 2
    N.stop_all()
    time.sleep(1)
    N.server(port, d if not sab else d + "-empty", tag="srv3")
    c = N.bot(port, "CAL", "waitjoin 30\nwaitcraft R1 15\nwaitcraft R2 15\nwait 4\nexit", "rs_cal", pad=0, cid=11)
    e = N.bot(port, "DAN", "waitjoin 30\nwaitcraft R1 15\nwaitcraft R2 15\nwait 4\nexit", "rs_dan", pad=1, cid=12)
    N.wait_exit([c, e], 80)
    lc, le = N.parse("rs_cal"), N.parse("rs_dan")
    N.stop_all()
    fc, fe = N.final(lc), N.final(le)
    midB = c.returncode == 0 and e.returncode == 0 and {x["name"] for x in fc.values()} >= {"R1", "R2"} and {x["name"] for x in fe.values()} >= {"R1", "R2"}
    return N.record("server killed and restarted from its save" + (" [SABOTAGE empty data dir]" if sab else ""), midA and midB,
                    "A (running bots survive a hard server kill): ok=%s | net states seen: %s\n  ANN final %s | BOB final %s\nB (cold start from save, fresh bots): ok=%s | CAL sees %s (rc %s) | DAN sees %s (rc %s)\nserver 3 log: %s"
                    % (midA, states, [(c2["name"], c2["owner"], c2["parts"]) for c2 in fa.values()], [(c2["name"], c2["owner"], c2["parts"]) for c2 in fb.values()],
                       midB, [(c2["name"], c2["parts"]) for c2 in fc.values()], c.returncode, [(c2["name"], c2["parts"]) for c2 in fe.values()], e.returncode,
                       open(N.RUN / "srv3.log").read()[:300].replace("\n", " | ")))


SCN = {"rejoin": rejoin, "restart": restart, "dock": dock,"join": join, "see": lambda s: see(s), "crash": crash}

if __name__ == "__main__":
    sab = "--sab" in sys.argv
    names = [a for a in sys.argv[1:] if not a.startswith("--")] or list(SCN)
    try:
        for n in names:
            SCN[n](sab)
    finally:
        N.stop_all()
