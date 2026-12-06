"""men_run.py ROM SCRIPT TIMEOUT OUT: run_autotest with the demo saves in the emulator's save folder.
The folder's own saves are put back afterwards; photos the run made are moved into OUT/photos."""
import os
import shutil
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import run_autotest as ra  # noqa: E402

DEMO = Path(os.environ.get("MEN_SAVES") or Path(__file__).resolve().parents[2] / "build" / "men" / "saves")
NAMES = ["slot0.sav", "slot1.sav", "auto.sav", "quick.sav"]   # slot 3 stays empty on purpose
if os.environ.get("MEN_SAVES"):
    NAMES = [p.name for p in DEMO.glob("*.sav")]
plain_run = ra.run


def run() -> int:
    sd = ra.sdmc_dir() / "skytiller"
    saves, photos = sd / "saves", sd / "photos"
    saves.mkdir(parents=True, exist_ok=True)
    kept = {p.name: p.read_bytes() for p in saves.iterdir() if p.is_file()}
    old = {p.name for p in photos.glob("*.bmp")} if photos.is_dir() else set()
    try:
        for name in kept:
            (saves / name).unlink()
        for name in NAMES:
            shutil.copyfile(DEMO / name, saves / name)
        return plain_run()
    finally:
        out = Path(sys.argv[4]).resolve() / "photos"
        out.mkdir(parents=True, exist_ok=True)
        for p in saves.iterdir():
            if p.is_file():
                shutil.copyfile(p, out.parent / ("after_" + p.name))
                p.unlink()
        for name, data in kept.items():
            (saves / name).write_bytes(data)
        if photos.is_dir():
            for p in photos.glob("*.bmp"):
                if p.name not in old:
                    shutil.move(str(p), str(out / p.name))
        print("saves folder restored")


ra.run = run
sys.exit(ra.main())
