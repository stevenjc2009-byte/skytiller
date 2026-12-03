"""run3.py - four bots on one server. py -3 run3.py four race dockhand hostile4 soak4   (names; --sab for the negative run)
Own ports 27100 and up, 127.0.0.1 only."""
import sys
import time

import nbrun as N

ports = iter(range(27100, 27900, 5))
NAMES = ["ANN", "BOB", "CY", "DEE"]
_bot = N.bot


def one_by_one(*p, **k):
    """Started one after the other, so that the first in the list is player 1."""
    b = _bot(*p, **k)
    time.sleep(0.7)
    return b


N.bot = one_by_one


def fresh(tag):
    return "%s-%d" % (tag, int(time.time()))


def final_view(log):
    return {u: (c["owner"], c["parts"], c["name"]) for u, c in N.final(log).items()}


def last_n(log, key):
    return log["N"][-1].get(key) if log["N"] else None


def rate(log, key, skip=10):
    """bytes a second between the N lines (first value = datagrams, second = bytes with UDP/IP headers)"""
    n = log["N"][skip:]
    if len(n) < 2:
        return float("nan")
    a, b = n[0], n[-1]
    return (int(b[key].split("/")[1]) - int(a[key].split("/")[1])) * 1000.0 / (int(b["ms"]) - int(a["ms"]))


def at_ms(log, ms):
    return min(log["S"], key=lambda r: abs(r[1] - ms))[2] if log["S"] else {}


def four(sab):
    """Four join and launch from four pads. CY's process is killed, DEE leaves, ANN leaves and joins again, CY comes
    back. At the end everybody has the same four crafts, CY and ANN their own again."""
    port = next(ports)
    N.server(port, fresh("four"), code="abc", tag="srv_four")
    base = "waitjoin 30\nspawn rocket R%d\nwait 8\nascend 80000\n"
    ann = base % 1 + "wait 60\nrejoin\nwaitjoin 30\nwait 45\nprint\nexit"
    bob = base % 2 + "wait 110\nprint\nexit"
    cy = base % 3 + "wait 300\nexit"
    dee = base % 4 + "wait 38\nleave\nwait 2\nexit"
    a = N.bot(port, "ANN", ann, "f4_ann", pad=0, cid=1, code="abc")
    b = N.bot(port, "BOB", bob, "f4_bob", pad=0, cid=2, code="abc")      # all want the first pad
    c = N.bot(port, "CY", cy, "f4_cy", pad=0, cid=3, code="abc")
    d = N.bot(port, "DEE", dee, "f4_dee", pad=0, cid=4, code="abc")
    time.sleep(30)
    N.stop(c)
    time.sleep(40 if not sab else 2)
    c2 = N.bot(port, "CY", "waitjoin 30\nwait 9\nprint\nexit", "f4_cy2", pad=0, cid=3 if not sab else 33, code="abc")
    N.wait_exit([c2], 70)
    N.wait_exit([a, b, d], 120)
    la, lb, lc, l2, ld = (N.parse("f4_" + x) for x in ("ann", "bob", "cy", "cy2", "dee"))
    log = (N.RUN / "srv_four.log").read_text()
    N.stop_all()
    pads = sorted(int(next(x for x in l["N"] if x["st"] == "2")["pad"]) for l in (la, lb, lc, ld))
    ms = l2["S"][-1][1] - 3000
    views = [{u: (x["owner"], x["parts"], x["name"]) for u, x in at_ms(l, ms).items()} for l in (la, lb, l2)]
    own = {n: o for _, (o, _, n) in views[0].items()}
    ok = pads == [0, 1, 2, 3] and views[0] == views[1] == views[2] and sum(n != "DEBRIS" for _, _, n in views[0].values()) == 4 and own.get("R3") == 3 and own.get("R1") == 1
    ok = ok and a.returncode == 0 and b.returncode == 0 and c2.returncode == 0 and "overrun" not in log
    return N.record("four players: launch, crash, leave, rejoin" + (" [SABOTAGE CY comes back as somebody else]" if sab else ""), ok,
                    "pads %s | ANN sees %s | BOB same %s | CY again same %s | rcs %s %s %s" %
                    (pads, views[0], views[0] == views[1], views[0] == views[2], a.returncode, b.returncode, c2.returncode))


def soak4(sab):
    """Four rockets fly for 70 s on a bad line (60 ms, 30 ms jitter, 5 % lost); error of the copies and bytes a second."""
    port, cp = next(ports), next(ports)
    N.server(port, fresh("soak4"), tag="srv_soak")
    N.proxy(cp, port, delay=60, jitter=30, loss=5, tag="lossy_soak")
    bots = [N.bot(cp, n, "waitjoin 60\nspawn rocket R%d\nwait 10\nascend 80000\nwait 60\nexit" % (i + 1), "s4_" + n, pad=i, cid=i + 1)
            for i, n in enumerate(NAMES)]
    N.wait_exit(bots, 160)
    logs = [N.parse("s4_" + n) for n in NAMES]
    N.stop_all()
    errs = []
    for i in range(4):
        for j in range(4):
            if i != j:
                errs += N.see_error(logs[i], logs[j], (i + 1) * 1000000 + 1)
    up = [rate(l, "sent") for l in logs]
    dn = [rate(l, "got") for l in logs]
    tol = 0.01 if sab else 60.0
    mx = max(errs) if errs else float("nan")
    ok = len(errs) > 2000 and mx <= tol and all(b.returncode == 0 for b in bots)
    return N.record("four rockets on a bad line" + (" [SABOTAGE tol 0.01 m]" if sab else ""), ok,
                    "samples %d | error max %.1f m, p95 %.1f m, median %.1f m (tol %.2f) | bytes/s up %s, down %s | rcs %s" %
                    (len(errs), mx, N.pct(errs, 0.95), N.pct(errs, 0.5), tol, ["%.0f" % x for x in up], ["%.0f" % x for x in dn],
                     [b.returncode for b in bots]))


def race(sab):
    """ANN opens an orbit race, all join; BOB gets there first, DEE leaves, CY's process dies. Messages and warp too."""
    port = next(ports)
    N.server(port, fresh("race"), tag="srv_race")
    head = "waitjoin 30\nspawn rocket R%d\nwait 8\n"
    ann = head % 1 + "race 1 0\nwait 12\nsay 0\nsay 1\nwait 100\nprint\nexit"
    bob = head % 2 + "wait 2\nrace 2 0\nwait 14\n" + ("" if sab else "orbit 200000 10\n") + "wait 96\nprint\nexit"
    cy = head % 3 + "wait 2\nrace 2 0\nwait 120\nexit"
    dee = head % 4 + "wait 2\nrace 2 0\nwait 14\nrace 4 0\nwait 96\nprint\nexit"
    b4 = [N.bot(port, n, s, "ra_" + n, pad=i, cid=i + 1) for i, (n, s) in enumerate(zip(NAMES, (ann, bob, cy, dee)))]
    time.sleep(32)
    N.stop(b4[2])
    N.wait_exit([b4[0], b4[1], b4[3]], 140)
    logs = [N.parse("ra_" + n) for n in NAMES]
    log = (N.RUN / "srv_race.log").read_text()
    N.stop_all()
    seq = []
    for x in logs[0]["N"]:
        if not seq or seq[-1] != x["race"]:
            seq.append(x["race"])
    said = [x for x in logs[3]["L"] if "said by" in x]
    ok = seq[-1:] == ["3/2/12"] and [x["race"] for x in logs[3]["N"]][-1] == "3/2/12" and len(said) == 1
    return N.record("race with four, one leaves, one dies" + (" [SABOTAGE nobody flies]" if sab else ""), ok,
                    "state/winner/left as ANN sees it: %s | DEE heard: %s\nserver: %s" % (seq, said, [x for x in log.splitlines() if "race" in x]))


def dockhand(sab):
    """ANN and BOB dock (autopilot), CY and DEE watch. ANN hands over, BOB hands over and dies: ANN has the ship."""
    port = next(ports)
    N.server(port, fresh("dockh"), tag="srv_dockh")
    ann = "waitjoin 30\nspawn tugA A1\norbit 200000 20\nwaitcraft B1 40\nwaitgone B1 1500\nwait 6\n" + ("" if sab else "hand\n") + "wait 60\nprint\nexit"
    bob = "waitjoin 30\nspawn tugB B1\nwaitcraft A1 40\norbit 200000 19.9\ndock A1\nwaitdock 1500\nwait 300\nexit"
    look = "waitjoin 30\nwaitcraft A1 60\nwaitgone B1 1500\nwait 60\nexit"
    a = N.bot(port, "ANN", ann, "dh_ann", pad=0, cid=1)
    b = N.bot(port, "BOB", bob, "dh_bob", pad=1, cid=2)
    c = N.bot(port, "CY", look, "dh_cy", pad=2, cid=3)
    d = N.bot(port, "DEE", look, "dh_dee", pad=3, cid=4)
    t0 = time.time()
    while time.time() - t0 < 1500:                 # until the hand over was asked for, then BOB's process dies
        time.sleep(2)
        if a.poll() is not None or any("hand:" in x for x in (N.RUN / "dh_ann.log").read_text(errors="replace").splitlines()):
            break
    time.sleep(12 if not sab else 0)
    N.stop(b)
    N.wait_exit([a, c, d], 120)
    la, lc, ld = N.parse("dh_ann"), N.parse("dh_cy"), N.parse("dh_dee")
    N.stop_all()
    def seq(log):
        s = []
        for _, _, cr in log["S"]:
            for _, x in cr.items():
                if x["name"] == "A1" and (not s or s[-1] != x["owner"]):
                    s.append(x["owner"])
        return s
    ok = seq(la) == [1, 2, 1] and seq(lc)[-3:] == [1, 2, 1] and len(final_view(lc)) == 1 and final_view(lc) == final_view(ld)
    return N.record("hand over a docked ship, the new pilot dies" + (" [SABOTAGE never handed over]" if sab else ""), ok,
                    "owners of A1: ANN %s, CY %s, DEE %s | at the end CY sees %s\n%s" %
                    (seq(la), seq(lc), seq(ld), final_view(lc), [x for x in la["L"] if "hand" in x]))


def hostile4(sab):
    """Two good players fly while two others send altered datagrams and junk: server up, the good ones undisturbed."""
    port = next(ports)
    s = N.server(port, fresh("host4"), tag="srv_host")
    good = "waitjoin 60\nspawn rocket R%d\nwait 8\nascend 80000\nwait 70\nprint\nexit"
    evil = "waitjoin 60\nspawn rocket X%d\nwait 3\nmut %d 0\njunk 20\nrace 1 0\nsay 0\nwait 3\n" + "race 2 0\nsay 1\nhand\nrace 3 0\nrace 4 1\nsay 2\nwait 2\n" * 25 + "exit"
    a = N.bot(port, "ANN", good % 1, "h4_ann", pad=0, cid=1)
    b = N.bot(port, "BOB", good % 2, "h4_bob", pad=1, cid=2)
    c = N.bot(port, "CY", evil % (3, 500), "h4_cy", pad=2, cid=3, seed=5)
    d = N.bot(port, "DEE", evil % (4, 900), "h4_dee", pad=3, cid=4, seed=9)
    if sab:
        time.sleep(20)
        N.stop(s)
    N.wait_exit([a, b], 140)
    up = s.poll() is None
    la, lb = N.parse("h4_ann"), N.parse("h4_bob")
    N.stop_all()
    uid = {c['name']: u for l in (la, lb) for _, _, cr in l['S'] for u, c in cr.items()}      # who joined first has player 1
    errs = N.see_error(la, lb, uid['R1']) + N.see_error(lb, la, uid['R2'])
    mx = max(errs) if errs else float("nan")
    alone = [x["st"] for x in la["N"] + lb["N"]].count("2") / max(1, len(la["N"]) + len(lb["N"]))
    ok = up and a.returncode == 0 and b.returncode == 0 and mx < 30.0 and alone > 0.9
    return N.record("two hostile players of four" + (" [SABOTAGE the server is stopped]" if sab else ""), ok,
                    "server still up %s | rcs ANN %s BOB %s CY %s DEE %s | ANN and BOB see each other within %.1f m (%d samples), connected %.0f %% of the time" %
                    (up, a.returncode, b.returncode, c.returncode, d.returncode, mx, len(errs), 100 * alone))


SCN = {"four": four, "soak4": soak4, "race": race, "dockhand": dockhand, "hostile4": hostile4}

if __name__ == "__main__":
    sab = "--sab" in sys.argv
    names = [x for x in sys.argv[1:] if not x.startswith("--")] or list(SCN)
    res = []
    try:
        for n in names:
            res.append(SCN[n](sab))
    finally:
        N.stop_all()
    sys.exit(0 if all(res) else 1)
