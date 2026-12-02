"""check_cia.py - sanity check a CIA without ctrtool.

Checks: header size 0x2020, section sizes add up to the file size (64-byte
aligned sections), TMD title id matches the expected one, content count >= 1.
Usage: py -3 tools/emu/check_cia.py build-out/skytiller.cia [title_id_hex]
Exit 0 = ok, 1 = problem.
"""
import struct
import sys
from pathlib import Path

SIG_SIZES = {0x10003: 0x200 + 0x3C, 0x10004: 0x100 + 0x3C, 0x10005: 0x3C + 0x40}


def align64(n: int) -> int:
    return (n + 63) & ~63


def main() -> int:
    if len(sys.argv) < 2:
        print(__doc__)
        return 1
    path = Path(sys.argv[1])
    want = int(sys.argv[2], 16) if len(sys.argv) > 2 else 0x000400000F5C7100
    data = path.read_bytes()
    hdr, typ, ver, cert, tik, tmd, meta, content = struct.unpack_from("<IHHIIIIQ", data, 0)
    problems = []
    if hdr != 0x2020:
        problems.append(f"header size 0x{hdr:X} != 0x2020")
    tmd_off = align64(hdr) + align64(cert) + align64(tik)
    total = tmd_off + align64(tmd) + align64(content) + (align64(meta) if meta else 0)
    if total != len(data):
        problems.append(f"sections add to {total} bytes, file is {len(data)}")
    sig = struct.unpack_from(">I", data, tmd_off)[0]
    body = tmd_off + 4 + SIG_SIZES.get(sig, 0x100 + 0x3C)
    title_id = struct.unpack_from(">Q", data, body + 0x4C)[0]
    count = struct.unpack_from(">H", data, body + 0x9E)[0]
    if title_id != want:
        problems.append(f"title id {title_id:016X} != {want:016X}")
    if count < 1:
        problems.append("no contents in TMD")
    print(f"{path.name}: {len(data)} bytes, cert {cert} tik {tik} tmd {tmd} meta {meta} "
          f"content {content}, title id {title_id:016X}, {count} content(s)")
    for p in problems:
        print("PROBLEM:", p)
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
