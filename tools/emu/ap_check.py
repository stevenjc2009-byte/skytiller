"""ap_check.py - pass/fail for an emulator autopilot flight (autopilot_moon / autopilot_mars).

Passes only when autotest.log shows the debug autopilot really flew there:
  - an "ap: start target=BODY" line (FLY HERE AUTOMATICALLY was used),
  - an "ap: DONE 'IN ORBIT AROUND BODY'" line, no "ap: ABORT" / "stopped by the player" line,
  - the last "apstate:" line: phase=DONE, soi=BODY, a closed orbit (pe > 0 and ap > 0).
Prints the ap: phase lines and the last apstate so the run report can quote them.

Usage: py -3 tools/emu/ap_check.py <autotest.log> <Body>
Exit 0 = arrived, 1 = not.
"""
import re
import sys
from pathlib import Path

STATE = re.compile(r"apstate: phase=(\w+) status='([^']*)' target=(\S+) soi=(\S+) "
                   r"pe=(-?\d+) ap=(-?\d+)")   # the log cuts long lines: warp= may be gone


def check(text: str, body: str) -> list[str]:
    """Return the list of failures (empty = the flight arrived)."""
    bad = []
    lines = [ln for ln in text.splitlines() if "ap: " in ln or "apstate:" in ln]
    for ln in lines:
        if "ap: " in ln and "apstate" not in ln:
            print(ln.strip())
    if not any(f"ap: start target={body}" in ln for ln in lines):
        bad.append(f"no 'ap: start target={body}' line (FLY HERE never started it)")
    if not any(f"ap: DONE 'IN ORBIT AROUND {body.upper()}'" in ln for ln in lines):
        bad.append(f"no 'ap: DONE ... IN ORBIT AROUND {body.upper()}' line")
    for word in ("ap: ABORT", "ap: stopped by the player"):
        if any(word in ln for ln in lines):
            bad.append(f"log has '{word}'")
    states = [m for m in (STATE.search(ln) for ln in lines) if m]
    if not states:
        bad.append("no apstate line")
        return bad
    last = states[-1]
    print("last", last.group(0))
    phase, soi, pe, ap = last.group(1), last.group(4), int(last.group(5)), int(last.group(6))
    if phase != "DONE":
        bad.append(f"last apstate phase={phase}, want DONE")
    if soi != body:
        bad.append(f"last apstate soi={soi}, want {body}")
    if pe <= 0 or ap <= 0:
        bad.append(f"last apstate pe={pe} ap={ap}: not a closed orbit above the ground")
    return bad


def main() -> int:
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    text = Path(sys.argv[1]).read_text(errors="replace")
    bad = check(text, sys.argv[2])
    for b in bad:
        print("FAIL:", b)
    print("AP_CHECK", "PASS" if not bad else "FAIL")
    return 0 if not bad else 1


if __name__ == "__main__":
    sys.exit(main())
