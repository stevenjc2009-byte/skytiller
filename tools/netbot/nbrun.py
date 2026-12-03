"""nbrun.py - helpers for the netbot scenario runner: start the server and bots with Popen, end them
with terminate(), parse the bot logs, write RESULTS.md. Used by run.py."""
import math
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
B = ROOT / "build" / "n6"
RUN = B / "run"
BOT = B / "netbot.exe"
SRV = B / "skytiller-server.exe"
LOSSY = Path(__file__).resolve().parent / "lossy.py"
RESULTS = ROOT / "RESULTS.md"
NOWIN = getattr(subprocess, "CREATE_NO_WINDOW", 0)
_procs = []


def start(args, logname):
    RUN.mkdir(parents=True, exist_ok=True)
    f = open(RUN / logname, "w")
    p = subprocess.Popen([str(a) for a in args], stdout=f, stderr=subprocess.STDOUT, creationflags=NOWIN)
    p.nb_file = f
    _procs.append(p)
    return p


def stop(p):
    if p.poll() is None:
        p.terminate()
        try:
            p.wait(5)
        except subprocess.TimeoutExpired:
            p.kill()
    p.nb_file.close()


def stop_all():
    for p in _procs:
        stop(p)
    _procs.clear()


def server(port, datadir, code="", tag="srv"):
    d = RUN / datadir
    d.mkdir(parents=True, exist_ok=True)
    args = [SRV, "--bind", "127.0.0.1", "--port", port, "--data", d]
    if code:
        args += ["--code", code]
    p = start(args, tag + ".log")
    time.sleep(0.6)
    return p


def proxy(listen, port, tag="lossy", **kw):
    args = ["py", "-3", LOSSY, "--listen", listen, "--server", "127.0.0.1:%d" % port]
    for k, v in kw.items():
        args += ["--" + k.replace("_", "-"), v]
    p = start(args, tag + ".log")
    time.sleep(0.6)
    return p


def bot(port, name, script, tag, pad=0, extra=(), cid=None, code="", hz=10, seed=1):
    RUN.mkdir(parents=True, exist_ok=True)
    sp = RUN / (tag + ".txt")
    sp.write_text(script.strip() + "\n")
    args = [BOT, "127.0.0.1:%d" % port, "--name", name, "--pad", pad, "--script", sp, "--log", RUN / (tag + ".log"),
            "--log-hz", hz, "--cid", cid or (1000 + sum(map(ord, name))), "--seed", seed, "--exit-on-refuse"]
    if code:
        args += ["--code", code]
    return start(list(args) + list(extra), tag + ".out")


def wait_exit(procs, timeout):
    t0 = time.time()
    while time.time() - t0 < timeout:
        if all(p.poll() is not None for p in procs):
            return True
        time.sleep(0.25)
    return False


def parse(tag):
    """-> dict S (list of (t, ms, {uid: craft})), L, E, N lists of raw tuples"""
    S, L, E, N = [], [], [], []
    for line in (RUN / (tag + ".log")).read_text(errors="replace").splitlines():
        if line.startswith("S "):
            f = line.split()
            kv = dict(x.split("=", 1) for x in f[1:4] if "=" in x)
            cr = {}
            for x in f:
                if x.startswith("c="):
                    p = x[2:].split(",")
                    cr[int(p[0])] = dict(owner=int(p[1]), soi=int(p[2]), r=(float(p[3]), float(p[4])), v=(float(p[5]), float(p[6])),
                                         parts=int(p[7]), fuel=float(p[8]), hash=p[9], flags=p[10], name=p[11])
            S.append((float(kv["t"]), int(kv["ms"]), cr))
        elif line.startswith("L "):
            L.append(line[2:])
        elif line.startswith("E "):
            E.append(line[2:])
        elif line.startswith("N "):
            N.append(dict(x.split("=", 1) for x in line.split()[1:] if "=" in x))
    return dict(S=S, L=L, E=E, N=N)


def lines(log, word):
    return [x for x in log["L"] + log["E"] if word in x]


def pos_at(trace, ms):
    """trace = [(ms, soi, x, y)] sorted; linear interpolation, None outside / across an SOI change."""
    lo, hi = 0, len(trace) - 1
    if hi < 0 or ms < trace[0][0] or ms > trace[-1][0]:
        return None
    while hi - lo > 1:
        mid = (lo + hi) // 2
        if trace[mid][0] <= ms:
            lo = mid
        else:
            hi = mid
    a, b = trace[lo], trace[hi]
    if a[1] != b[1] or b[0] == a[0]:
        return None
    k = (ms - a[0]) / (b[0] - a[0])
    return (a[2] + (b[2] - a[2]) * k, a[3] + (b[3] - a[3]) * k)


def trace_of(log, uid, owner_view):
    """uid's trace in a log, (ms, soi, x, y). owner_view True keeps only samples where it is the log's own craft."""
    out = []
    for t, ms, cr in log["S"]:
        c = cr.get(uid)
        if c:
            out.append((ms, c["soi"], c["r"][0], c["r"][1]))
    return out


def see_error(owner, viewer, uid, skip_ms=4000):
    """Distances (m) between the viewer's copy and the owner's craft at the same real moment."""
    ot = trace_of(owner, uid, True)
    errs = []
    first = None
    for t, ms, cr in viewer["S"]:
        c = cr.get(uid)
        if not c:
            continue
        first = first or ms
        if ms - first < skip_ms:
            continue
        p = pos_at(ot, ms)
        if p:
            errs.append(math.hypot(p[0] - c["r"][0], p[1] - c["r"][1]))
    return errs


def pct(v, q):
    v = sorted(v)
    return v[min(len(v) - 1, int(len(v) * q))] if v else float("nan")


def final(log):
    return log["S"][-1][2] if log["S"] else {}


def record(name, ok, text):
    line = "%s  %s\n%s\n" % ("PASS" if ok else "FAIL", name, text)
    print(line, flush=True)
    with open(RESULTS, "a") as f:
        f.write("### %s %s\n\n%s\n\n" % ("PASS" if ok else "FAIL", name, text.replace("\n", "  \n")))
    return ok
