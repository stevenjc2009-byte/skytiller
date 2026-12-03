"""An astronaut gets out on the pad and plants a flag; the other player must see both."""
import nbrun as N, time
port = 27150
N.server(port, "walk-%d" % int(time.time()), tag="wk_srv")
ann = "waitjoin 30\nspawn rocket R1\nwait 8\neva\nwait 4\nflag\nwait 12\nprint\nwait 2\nexit"
bob = "waitjoin 30\nspawn rocket R2\nwaitcraft R1 40\nwait 26\nprint\nwait 1\nexit"
a = N.bot(port, "ANN", ann, "wk_ann", pad=0, cid=1)
b = N.bot(port, "BOB", bob, "wk_bob", pad=1, cid=2)
N.wait_exit([a, b], 120)
for t in ("wk_ann", "wk_bob"):
    l = N.parse(t)
    print(t, [(u, c["owner"], c["parts"], c["name"]) for u, c in N.final(l).items()])
    print([x for x in l["L"] if "eva" in x or "flag" in x])
    print(open(N.RUN / (t + ".log")).read().count("bad"), [x for x in l.get("E", [])][-8:])
print(a.returncode, b.returncode)
N.stop_all()
