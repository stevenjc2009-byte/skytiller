"""fix_check.py - seed the emulator SD card, run fix_saves.txt / fix_builder.txt and
check the log. The emulator lock (run_autotest.LOCK) is taken first; only then are the
SD card's skytiller/saves and skytiller/crafts backed up, seeded, and put back afterwards.

    py -3 tools/emu/fix_check.py <autotest.3dsx> saves|builder <outdir>

Exit 0 = every check passed, 1 = a check failed or the run failed,
3 = emulator busy (lock held by another run): the SD card was not touched, retry later.
"""
import os
import re
import shutil
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import run_autotest  # noqa: E402  (sdmc_dir only)


def checks_saves(log: str, sd: Path) -> list:
    saved = re.findall(r"worldsave: save slot (\d) ok", log)
    return [
        ("slot 1 reported damaged", "worldsave: slot 0 damaged" in log),
        ("new flight saved to slot 2 (index 1)", saved == ["1"]),
        ("damaged slot 1 never saved over", "worldsave: save slot 0" not in log),
        ("DELETE removed the damaged file", not (sd / "saves" / "slot0.sav").exists()),
        ("the new save is still there", (sd / "saves" / "slot1.sav").exists()),
    ]


def part_flips(block: str) -> dict:
    out = {}
    for m in re.finditer(r"bp_part \d+ \S+ par=-?\d+ att=\d+ x=(-?[\d.]+) y=(-?[\d.]+) st=-?\d+ fl=(\d)", block):
        out[(m.group(1), m.group(2))] = int(m.group(3))
    return out


def checks_builder(log: str, sd: Path) -> list:
    def between(a, b):
        i, j = log.find(a), log.find(b)
        return log[i:j] if 0 <= i < j else ""
    before = part_flips(between("before-flip", "after-flip"))
    after = part_flips(between("after-flip", "after-no"))
    tank_r, tank_l = ("1.90", "-10.80"), ("-1.90", "-10.80")
    pre_no = between("after-flip", "after-no")
    no_to_yes = between("after-no", "after-yes")
    yes_to_end = between("after-yes", "damaged-load")
    dmg_load = between("damaged-load", "damaged-ask")
    dmg_yes = between("damaged-ask", "QUIT")
    return [
        ("both side tanks found", tank_r in before and tank_l in before),
        ("selected tank flipped", before.get(tank_r) is not None and after.get(tank_r) != before.get(tank_r)),
        ("twin tank flipped too", before.get(tank_l) is not None and after.get(tank_l) != before.get(tank_l)),
        ("tap on used slot 1 did not save (asked)", "builder: save slot" not in pre_no),
        ("YES saved slot 1 once", no_to_yes.count("builder: save slot 1 ") == 1),
        ("empty slot 2 saved at once", yes_to_end.count("builder: save slot 2 ") == 1),
        ("slot 2 file written", (sd / "crafts" / "slot2.txt").exists()),
        ("junk slot 3 seen as damaged", "builder: slot 3 damaged" in log),
        ("damaged slot 3 not loaded or saved unasked",
         "builder: load slot 3" not in dmg_load and "builder: save slot 3" not in dmg_load),
        ("YES replaced damaged slot 3", dmg_yes.count("builder: save slot 3 ") == 1),
    ]


def take_lock() -> bool:
    """The emulator lock of run_autotest.main (same file, same O_EXCL rule, same 20-minute
    stale age). Taken BEFORE the shared SD card is touched, so a BUSY retry changes nothing."""
    lock = run_autotest.LOCK
    try:
        fd = os.open(str(lock), os.O_CREAT | os.O_EXCL | os.O_WRONLY)
    except FileExistsError:
        try:
            age = time.time() - lock.stat().st_mtime
        except FileNotFoundError:
            age = 0.0   # released just now: report BUSY, the caller retries
        if age < 1200:
            print(f"BUSY: another skytiller emulator run holds {lock} ({age:.0f} s old)")
            return False
        lock.unlink(missing_ok=True)
        try:
            fd = os.open(str(lock), os.O_CREAT | os.O_EXCL | os.O_WRONLY)
        except FileExistsError:
            print(f"BUSY: another skytiller emulator run holds {lock}")
            return False
    os.write(fd, str(os.getpid()).encode())
    os.close(fd)
    return True


def main() -> int:
    if len(sys.argv) < 4 or sys.argv[2] not in ("saves", "builder"):
        print(__doc__)
        return 2
    if not take_lock():
        return 3   # nothing on the SD card was touched
    try:
        return locked_main()
    finally:
        run_autotest.LOCK.unlink(missing_ok=True)


def locked_main() -> int:
    rom, which, out = sys.argv[1], sys.argv[2], Path(sys.argv[3]).resolve()
    sd = run_autotest.sdmc_dir() / "skytiller"
    out.mkdir(parents=True, exist_ok=True)
    backup = out / "sd-backup"
    if backup.exists():
        shutil.rmtree(backup)
    for d in ("saves", "crafts"):
        (sd / d).mkdir(parents=True, exist_ok=True)
        shutil.copytree(sd / d, backup / d)
    try:
        if which == "saves":
            for f in (sd / "saves").glob("slot*"):
                f.unlink()
            (sd / "saves" / "slot0.sav").write_bytes(b"SKYW" + bytes(range(256)) * 4)
        else:
            if not (sd / "crafts" / "slot1.txt").exists():
                print("needs crafts/slot1.txt on the SD card (run builder_launch.txt once)")
                return 1
            for f in list((sd / "crafts").glob("slot2.txt*")) + list((sd / "crafts").glob("slot3.txt*")):
                f.unlink()
            (sd / "crafts" / "slot3.txt").write_text("not a design")
        script = HERE / f"fix_{which}.txt"
        # In this process: run_autotest.main() would try to take the lock we already hold.
        argv = sys.argv
        sys.argv = [str(HERE / "run_autotest.py"), rom, str(script), "600", str(out)]
        try:
            rc = run_autotest.run()
        except SystemExit as e:   # launch / desktop checks exit(4)
            rc = e.code if isinstance(e.code, int) else 1
        finally:
            sys.argv = argv
        if rc == 3:
            print("emulator busy (azahar.exe already running) - SD card put back, retry later")
            return 3
        log = (out / "autotest.log").read_text(errors="replace") if (out / "autotest.log").exists() else ""
        if not log:
            log = (sd / "autotest.log").read_text(errors="replace") if (sd / "autotest.log").exists() else ""
        results = (checks_saves if which == "saves" else checks_builder)(log, sd)
        bad = 0
        for name, ok in results:
            print(("PASS " if ok else "FAIL ") + name)
            bad += not ok
        print(f"run rc={rc}, {len(results) - bad}/{len(results)} checks passed")
        return 0 if rc == 0 and bad == 0 else 1
    finally:
        for d in ("saves", "crafts"):
            shutil.rmtree(sd / d)
            shutil.copytree(backup / d, sd / d)


if __name__ == "__main__":
    sys.exit(main())
