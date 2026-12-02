"""frame_gate.py - fail an emulator run when autotest.log shows a long frame.

Each log line ends "| fps N cpu Xms max Yms ...". "max" is a rolling value that stays
on later lines, so each change over LIMIT_MS is reported once, at its first line.

Usage: py -3 tools/emu/frame_gate.py <autotest.log> <script name or path>
Exit 0 = clean, 1 = a hitch over the limit not covered by ALLOW.
"""
import re
import sys
from pathlib import Path

LIMIT_MS = 50.0

# Known, accepted hitches. (script stem, first frame, last frame, command text or None, why)
# Match = line's script stem, frame in range, and (if given) command text contained in the line.
# Keep this EMPTY unless the hitch is an inherent SD action; real hitches must be fixed.
ALLOW = [
    # ("builder_launch", 80, 90, "wait", "example: SD save on launch"),
]

LINE = re.compile(r"^f=(\d+) (.*?)\| fps [\d.]+ cpu [\d.]+ms max ([\d.]+)ms")


def check(log_text: str, script: str):
    """Return the list of (frame, text, max_ms) hitches not allowlisted."""
    stem = Path(script).stem
    bad, last = [], 0.0
    for line in log_text.splitlines():
        m = LINE.match(line.lstrip("- ").strip())
        if not m:
            continue
        frame, text, mx = int(m.group(1)), m.group(2).strip(), float(m.group(3))
        prev, last = last, mx
        if mx <= LIMIT_MS or abs(mx - prev) < 1.0:   # same hitch, value drifting
            continue
        if any(s == stem and lo <= frame <= hi and (cmd is None or cmd in text)
               for s, lo, hi, cmd, _why in ALLOW):
            continue
        bad.append((frame, text, mx))
    return bad


def report(log_path: Path, script: str) -> int:
    if not log_path.is_file():
        print(f"FRAME GATE: no log at {log_path}")
        return 1
    bad = check(log_path.read_text(errors="replace"), script)
    for frame, text, mx in bad:
        print(f"FRAME GATE FAIL: {mx:.2f} ms frame (limit {LIMIT_MS:.0f}) first seen f={frame} '{text}'")
    if not bad:
        print(f"FRAME GATE ok: no frame over {LIMIT_MS:.0f} ms")
    return 1 if bad else 0


if __name__ == "__main__":
    if len(sys.argv) < 3:
        print(__doc__)
        sys.exit(2)
    sys.exit(report(Path(sys.argv[1]), sys.argv[2]))
