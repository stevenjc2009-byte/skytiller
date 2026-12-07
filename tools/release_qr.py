"""release_qr.py - the install QR code of a release: FBI (Remote Install > Scan QR) downloads the
public CIA from the GitHub release v<VERSION>.

    py -3 tools/release_qr.py            version from source/core/version.h (GAME_VERSION)
    py -3 tools/release_qr.py 0.3.0      a named version (e.g. one already released)

Writes build-out/qr/skytiller-v<VERSION>-qr.png (QR + a caption with the version and URL) and
checks that the URL answers (HTTP, redirects followed) and that the picture decodes back to it.
Exit code: 0 all checks passed, 1 picture not made / not decodable, 3 only the URL does not answer.
Run by tools/release.sh, so every release gets one. The server join code is never in this file.
"""
import re
import sys
import urllib.request
from pathlib import Path

import qrcode
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parent.parent
REPO = "stevenjc2009-byte/skytiller"


def game_version() -> str:
    m = re.search(r'GAME_VERSION\s+"([0-9.]+)"', (ROOT / "source/core/version.h").read_text(encoding="utf-8"))
    if not m:
        raise SystemExit("GAME_VERSION not found in source/core/version.h")
    return m.group(1)


def cia_url(version: str) -> str:
    return f"https://github.com/{REPO}/releases/download/v{version}/skytiller.cia"


def url_answers(url: str) -> int:
    req = urllib.request.Request(url, method="HEAD")
    with urllib.request.urlopen(req, timeout=30) as r:
        return r.status


def make(version: str) -> Path:
    url = cia_url(version)
    qr = qrcode.QRCode(error_correction=qrcode.constants.ERROR_CORRECT_M, box_size=10, border=4)
    qr.add_data(url)
    qr.make(fit=True)
    code = qr.make_image(fill_color="black", back_color="white").convert("RGB")
    cap = [f"Skytiller v{version}", "FBI > Remote Install > Scan QR", url]
    font = ImageFont.load_default()
    pad = 8
    h = len(cap) * 14 + pad * 2
    img = Image.new("RGB", (max(code.width, 440), code.height + h), "white")
    img.paste(code, ((img.width - code.width) // 2, 0))
    d = ImageDraw.Draw(img)
    for i, line in enumerate(cap):
        w = d.textlength(line, font=font)
        d.text(((img.width - w) // 2, code.height + pad + i * 14), line, fill="black", font=font)
    out = ROOT / "build-out" / "qr" / f"skytiller-v{version}-qr.png"
    out.parent.mkdir(parents=True, exist_ok=True)
    img.save(out)
    return out


def decode(path: Path) -> str:
    import cv2
    got, _, _ = cv2.QRCodeDetector().detectAndDecode(cv2.imread(str(path)))
    return got


def main() -> int:
    """0 = every check passed; 1 = the picture was not made or does not decode back to the URL;
    3 = only the URL does not answer (the GitHub release is not published yet - release.sh treats that
    as a note before publishing and as a failure after, RELEASE_PUBLISHED=1)."""
    ver = sys.argv[1] if len(sys.argv) > 1 else game_version()
    out = make(ver)
    print(out)
    bad = 0
    try:
        back = decode(out)
    except ImportError:
        print("decode check FAILED: opencv (cv2) is not installed, so the picture was not read back")
        bad = 1
    else:
        ok = back == cia_url(ver)
        print("decodes to the url:", ok, back)
        if not ok:
            bad = 1
    if bad:
        return 1
    try:
        status = url_answers(cia_url(ver))
        print("url answers:", status)
        if status != 200:
            print("url check FAILED: HTTP", status)
            return 3
    except Exception as e:  # not published yet / offline: the picture is still made
        print("url check FAILED:", e)
        return 3
    return 0


if __name__ == "__main__":
    sys.exit(main())
