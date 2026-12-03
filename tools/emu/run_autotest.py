"""run_autotest.py - run a Skytiller autotest build in Azahar on a HIDDEN desktop.

Usage:
  py -3 tools/emu/run_autotest.py <autotest.3dsx> <script.txt> [timeout_s=120] [out_dir=build/emu-out]

Steps: refuse (exit 3) if azahar.exe already runs; copy the script to Azahar's
sdmc as skytiller/autotest.txt; set the renderer (env SKYTILLER_GFX_API, default
0 = software, exact; 1 = OpenGL, 2 = Vulkan) and volume 0 in qt-config.ini,
restoring the original file afterwards; start Azahar with kernel32.CreateProcessW on desktop
"skytiller_test" (never subprocess.STARTUPINFO: it ignores lpDesktop); verify
its windows are on that desktop and none on the user's; wait for QUIT in
autotest.log or the timeout; terminate only our own PID; convert shots to PNG.
A frame over 50 ms in autotest.log fails the run (tools/emu/frame_gate.py).
Exit: 0 ok, 1 failed/timeout/slow frame, 2 bad args, 3 Azahar busy, 4 desktop check failed.
"""
import ctypes
import os
import shutil
import subprocess
import sys
import time
from ctypes import wintypes as wt
from pathlib import Path

from PIL import Image

# SKYTILLER_AZ = folder of a portable Azahar (its own user/ folder): runs side by side with the main one.
PORTABLE = os.environ.get("SKYTILLER_AZ", "")
AZAHAR = Path(PORTABLE).resolve() / "azahar.exe" if PORTABLE else Path("C:/Program Files/Azahar/azahar.exe")
AZ_ROOT = Path(PORTABLE).resolve() / "user" if PORTABLE else Path.home() / "AppData/Roaming/Azahar"
CONFIG = AZ_ROOT / "config/qt-config.ini"
DESKTOP = "skytiller_test" + (f"_{Path(PORTABLE).name}" if PORTABLE else "")

k32 = ctypes.WinDLL("kernel32", use_last_error=True)
u32 = ctypes.WinDLL("user32", use_last_error=True)


class STARTUPINFOW(ctypes.Structure):
    _fields_ = [("cb", wt.DWORD), ("lpReserved", wt.LPWSTR), ("lpDesktop", wt.LPWSTR),
                ("lpTitle", wt.LPWSTR), ("dwX", wt.DWORD), ("dwY", wt.DWORD),
                ("dwXSize", wt.DWORD), ("dwYSize", wt.DWORD), ("dwXCountChars", wt.DWORD),
                ("dwYCountChars", wt.DWORD), ("dwFillAttribute", wt.DWORD),
                ("dwFlags", wt.DWORD), ("wShowWindow", wt.WORD), ("cbReserved2", wt.WORD),
                ("lpReserved2", ctypes.c_void_p), ("hStdInput", wt.HANDLE),
                ("hStdOutput", wt.HANDLE), ("hStdError", wt.HANDLE)]


class PROCESS_INFORMATION(ctypes.Structure):
    _fields_ = [("hProcess", wt.HANDLE), ("hThread", wt.HANDLE),
                ("dwProcessId", wt.DWORD), ("dwThreadId", wt.DWORD)]


WNDENUMPROC = ctypes.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)
u32.CreateDesktopW.restype = wt.HANDLE
u32.CreateDesktopW.argtypes = [wt.LPCWSTR, wt.LPCWSTR, ctypes.c_void_p, wt.DWORD,
                               wt.DWORD, ctypes.c_void_p]
u32.CloseDesktop.argtypes = [wt.HANDLE]
u32.EnumDesktopWindows.argtypes = [wt.HANDLE, WNDENUMPROC, wt.LPARAM]
u32.EnumWindows.argtypes = [WNDENUMPROC, wt.LPARAM]
u32.GetWindowThreadProcessId.argtypes = [wt.HWND, ctypes.POINTER(wt.DWORD)]
u32.GetThreadDesktop.restype = wt.HANDLE
u32.GetThreadDesktop.argtypes = [wt.DWORD]
u32.GetUserObjectInformationW.argtypes = [wt.HANDLE, ctypes.c_int, ctypes.c_void_p,
                                          wt.DWORD, ctypes.POINTER(wt.DWORD)]
k32.CreateProcessW.argtypes = [wt.LPCWSTR, wt.LPWSTR, ctypes.c_void_p, ctypes.c_void_p,
                               wt.BOOL, wt.DWORD, ctypes.c_void_p, wt.LPCWSTR,
                               ctypes.POINTER(STARTUPINFOW),
                               ctypes.POINTER(PROCESS_INFORMATION)]
k32.TerminateProcess.argtypes = [wt.HANDLE, wt.UINT]
k32.WaitForSingleObject.argtypes = [wt.HANDLE, wt.DWORD]
k32.WaitForSingleObject.restype = wt.DWORD
k32.CloseHandle.argtypes = [wt.HANDLE]
k32.ResumeThread.argtypes = [wt.HANDLE]
k32.CreateJobObjectW.restype = wt.HANDLE
k32.CreateJobObjectW.argtypes = [ctypes.c_void_p, wt.LPCWSTR]
k32.SetInformationJobObject.argtypes = [wt.HANDLE, ctypes.c_int, ctypes.c_void_p, wt.DWORD]
k32.AssignProcessToJobObject.argtypes = [wt.HANDLE, wt.HANDLE]
k32.GetExitCodeProcess.argtypes = [wt.HANDLE, ctypes.POINTER(wt.DWORD)]

CREATE_SUSPENDED = 0x4
GENERIC_ALL = 0x10000000
UOI_NAME = 2
STILL_ACTIVE = 259


def azahar_cpu() -> dict:
    """{pid: CPU seconds used} of every azahar.exe but's own play copy (separate folder and settings)."""
    out = subprocess.run(["powershell", "-NoProfile", "-Command",
                          "Get-CimInstance Win32_Process -Filter \"Name='azahar.exe'\" | Where-Object { $_.ExecutablePath -notlike '*play-azahar*' } | ForEach-Object { "
                          "\"$($_.ProcessId) $([int64]$_.KernelModeTime + [int64]$_.UserModeTime)\" }"],
                         capture_output=True, text=True).stdout
    return {int(a): int(b) / 1e7 for a, b in (ln.split() for ln in out.splitlines() if len(ln.split()) == 2)}


def azahar_running() -> bool:
    # A stuck, unkillable zombie left by another session (2026-12-02: pid 14524) must not block every
    # run forever: it uses no processor time, a real run uses a lot. Its memory is no guide (it crept
    # from 0.4 MB to 170 MB over the day).
    a = azahar_cpu()
    if not a:
        return False
    time.sleep(3)
    b = azahar_cpu()
    return any(pid not in a or t - a[pid] > 0.1 for pid, t in b.items())


def sdmc_dir() -> Path:
    if PORTABLE:
        return AZ_ROOT / "sdmc"
    for line in CONFIG.read_text(encoding="utf-8", errors="replace").splitlines():
        if line.startswith("sdmc_directory="):
            raw = line.split("=", 1)[1].replace("\\\\", "/").replace("\\", "/")
            p = Path(raw)
            if p.is_dir():
                return p
            raise SystemExit(f"sdmc_directory {raw} from {CONFIG} does not exist")
    raise SystemExit(f"no sdmc_directory in {CONFIG}")


def set_ini(lines: list, section: str, key: str, value: str) -> list:
    """Set key=value and key\\default=false inside [section]."""
    out, in_sec, done = [], False, set()
    for line in lines:
        if line.startswith("["):
            if in_sec:
                for k, v in ((f"{key}\\default", "false"), (key, value)):
                    if k not in done:
                        out.append(f"{k}={v}")
            in_sec = line.strip() == f"[{section}]"
        elif in_sec:
            k = line.split("=", 1)[0]
            if k == f"{key}\\default":
                line, _ = f"{k}=false", done.add(k)
            elif k == key:
                line, _ = f"{k}={value}", done.add(k)
        out.append(line)
    return out


def windows_of(pid: int, desktop=None) -> list:
    found = []

    def cb(hwnd, _lp):
        wpid = wt.DWORD()
        u32.GetWindowThreadProcessId(hwnd, ctypes.byref(wpid))
        if wpid.value == pid:
            found.append(hwnd)
        return True

    proc = WNDENUMPROC(cb)
    if desktop:
        u32.EnumDesktopWindows(desktop, proc, 0)
    else:
        u32.EnumWindows(proc, 0)   # the caller's (user's) desktop
    return found


def thread_desktop_name(tid: int) -> str:
    h = u32.GetThreadDesktop(tid)
    if not h:
        return ""
    buf = ctypes.create_unicode_buffer(256)
    need = wt.DWORD()
    if not u32.GetUserObjectInformationW(h, UOI_NAME, buf, ctypes.sizeof(buf), ctypes.byref(need)):
        return ""
    return buf.value


def kill(pi) -> None:
    k32.TerminateProcess(pi.hProcess, 1)
    k32.WaitForSingleObject(pi.hProcess, 10000)


def launch(rom: Path):
    si = STARTUPINFOW()
    si.cb = ctypes.sizeof(si)
    si.lpDesktop = DESKTOP
    pi = PROCESS_INFORMATION()
    cmd = ctypes.create_unicode_buffer(f'"{AZAHAR}" "{rom}"')
    if not k32.CreateProcessW(str(AZAHAR), cmd, None, None, False, CREATE_SUSPENDED,
                              None, str(AZAHAR.parent), ctypes.byref(si), ctypes.byref(pi)):
        raise SystemExit(f"CreateProcessW failed: {ctypes.get_last_error()}")
    # Job object: Azahar dies with this script even if we crash.
    job = k32.CreateJobObjectW(None, None)
    info = (ctypes.c_byte * 144)()   # JOBOBJECT_EXTENDED_LIMIT_INFORMATION (x64)
    ctypes.c_uint32.from_buffer(info, 16).value = 0x2000   # KILL_ON_JOB_CLOSE
    k32.SetInformationJobObject(job, 9, info, ctypes.sizeof(info))
    k32.AssignProcessToJobObject(job, pi.hProcess)
    # A suspended thread may not be bound to a desktop yet ("" = unknown);
    # verify_hidden() checks the real windows after resume.
    name = thread_desktop_name(pi.dwThreadId)
    if name and name != DESKTOP:
        kill(pi)
        print(f"FAIL: azahar main thread is on desktop '{name}', not {DESKTOP} - killed")
        sys.exit(4)
    k32.ResumeThread(pi.hThread)
    return pi, job


def verify_hidden(pi, desk) -> None:
    deadline = time.time() + 30
    while time.time() < deadline:
        if windows_of(pi.dwProcessId):
            kill(pi)
            print("FAIL: an Azahar window appeared on the user's desktop - killed")
            sys.exit(4)
        if windows_of(pi.dwProcessId, desk):
            print(f"ok: Azahar pid {pi.dwProcessId} windows are on hidden desktop {DESKTOP}")
            return
        time.sleep(0.25)
    kill(pi)
    print("FAIL: no Azahar window on the hidden desktop within 30 s - killed")
    sys.exit(4)


def alive(pi) -> bool:
    code = wt.DWORD()
    k32.GetExitCodeProcess(pi.hProcess, ctypes.byref(code))
    return code.value == STILL_ACTIVE


def run() -> int:
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    rom = Path(sys.argv[1]).resolve()
    script = Path(sys.argv[2]).resolve()
    timeout = float(sys.argv[3]) if len(sys.argv) > 3 else 120.0
    out = Path(sys.argv[4] if len(sys.argv) > 4 else "build/emu-out").resolve()
    if not rom.is_file() or not script.is_file() or not AZAHAR.is_file():
        print(f"missing file: rom={rom.is_file()} script={script.is_file()} azahar={AZAHAR.is_file()}")
        return 2
    if not PORTABLE and azahar_running():
        print("BUSY: azahar.exe is already running (another project?) - not touching it")
        return 3

    sd = sdmc_dir() / "skytiller"
    (sd / "shots").mkdir(parents=True, exist_ok=True)
    for old in list((sd / "shots").glob("*.bmp")) + [sd / "autotest.log"]:
        old.unlink(missing_ok=True)
    shutil.copyfile(script, sd / "autotest.txt")
    out.mkdir(parents=True, exist_ok=True)
    # Every run starts from default settings and leaves none behind: a script that changed
    # fpsMode / invertRotate once left the emulator forced to 30 fps for every later run.
    settings = sd / "settings.txt"
    settings_orig = settings.read_bytes() if settings.is_file() else None
    settings.unlink(missing_ok=True)

    original = CONFIG.read_bytes()
    (out / "qt-config.ini.orig").write_bytes(original)   # extra safety copy
    lines = original.decode("utf-8").splitlines()
    # 0 = software (slow, exact, default), 1 = OpenGL, 2 = Vulkan (draws tints wrong on this PC).
    api = os.environ.get("SKYTILLER_GFX_API", "0")
    lines = set_ini(lines, "Renderer", "graphics_api", api)
    lines = set_ini(lines, "Audio", "volume", "0")            # no speaker audio
    desk = None
    pi = None
    job = None
    result = 1
    try:
        CONFIG.write_bytes(("\n".join(lines) + "\n").encode("utf-8"))
        desk = u32.CreateDesktopW(DESKTOP, None, None, 0, GENERIC_ALL, None)
        if not desk:
            print(f"CreateDesktopW failed: {ctypes.get_last_error()}")
            return 1
        t0 = time.time()
        pi, job = launch(rom)
        verify_hidden(pi, desk)
        log = sd / "autotest.log"
        quit_seen = False
        while time.time() - t0 < timeout:
            if log.is_file() and "QUIT" in log.read_text(errors="replace"):
                quit_seen = True
                break
            if not alive(pi):
                break
            time.sleep(0.5)
        elapsed = time.time() - t0
        print(f"{'QUIT seen' if quit_seen else 'NO QUIT (timeout or emulator exit)'} after {elapsed:.1f} s")
        result = 0 if quit_seen else 1
    finally:
        if pi is not None:
            if alive(pi):
                time.sleep(1.0)   # let the app finish its last file writes
                kill(pi)
            k32.CloseHandle(pi.hThread)
            k32.CloseHandle(pi.hProcess)
        if job:
            k32.CloseHandle(job)
        if desk:
            u32.CloseDesktop(desk)
        CONFIG.write_bytes(original)
        if settings_orig is None:
            settings.unlink(missing_ok=True)
        else:
            settings.write_bytes(settings_orig)
        print("qt-config.ini restored" if CONFIG.read_bytes() == original else
              "WARNING: qt-config.ini restore mismatch")

    log = sd / "autotest.log"
    if log.is_file():
        shutil.copyfile(log, out / "autotest.log")
    shots = sorted((sd / "shots").glob("*.bmp"))
    for bmp in shots:
        png = out / (bmp.stem + ".png")
        Image.open(bmp).convert("RGB").save(png)
        print("shot", png)
    print(f"{len(shots)} shot file(s); log: {out / 'autotest.log'}")
    if log.is_file():
        print("--- log tail ---")
        print("\n".join(log.read_text(errors="replace").splitlines()[-15:]))
    return result


# A portable emulator's lock lives beside it: every caller sees the same one, whatever its TEMP is.
LOCK = (Path(PORTABLE).parent / f"skytiller_emu_{Path(PORTABLE).name}.lock" if PORTABLE
        else Path(os.environ.get("TEMP", ".")) / "skytiller_emu.lock")


def main() -> int:
    """One emulator run at a time across all agents: O_EXCL lock file.
    A lock older than 20 minutes is treated as stale (crashed runner)."""
    try:
        fd = os.open(str(LOCK), os.O_CREAT | os.O_EXCL | os.O_WRONLY)
    except FileExistsError:
        age = time.time() - LOCK.stat().st_mtime
        if age < 1200:
            print(f"BUSY: another skytiller emulator run holds {LOCK} ({age:.0f} s old)")
            return 3
        LOCK.unlink(missing_ok=True)
        fd = os.open(str(LOCK), os.O_CREAT | os.O_EXCL | os.O_WRONLY)
    os.write(fd, str(os.getpid()).encode())
    os.close(fd)
    try:
        return run()
    finally:
        LOCK.unlink(missing_ok=True)


if __name__ == "__main__":
    sys.exit(main())
