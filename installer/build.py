"""Build the read-only Windows x64 release. No downloads, signing or publishing."""
# SPDX-License-Identifier: MIT
from __future__ import annotations
import hashlib
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
DIST = ROOT / "dist"
APP = DIST / "3DS-Workspace-Cleanup-x64.exe"
SETUP = DIST / "3DS-Workspace-Cleanup-Setup-x64.exe"
SUMS = DIST / "SHA256SUMS.txt"
VERSION = "0.2.0-alpha.1"


def require(test: bool, reason: str) -> None:
    if not test:
        raise SystemExit(reason)


def tool(*names: str) -> str:
    for name in names:
        path = shutil.which(name)
        if path:
            return path
    raise SystemExit("Missing tool: " + " / ".join(names))


def run(*args: str | Path) -> None:
    subprocess.run(args, cwd=ROOT, check=True)


def verify_pe(file: Path) -> None:
    raw = file.read_bytes()
    off = struct.unpack_from("<I", raw, 0x3C)[0]
    require(raw[:2] == b"MZ" and raw[off:off+6] == b"PE\0\0\x64\x86",
            f"{file.name}: expected AMD64 PE")
    opt = off + 24
    require(struct.unpack_from("<H", raw, opt)[0] == 0x20B and
            struct.unpack_from("<H", raw, opt+68)[0] == 2, "Expected PE32+ GUI")
    require(b"asInvoker" in raw and b"requireAdministrator" not in raw,
            f"{file.name}: incorrect privileges")
    require(VERSION.encode("utf-16-le") in raw, "Missing release version")
    if file == APP:
        flags = struct.unpack_from("<H", raw, opt+70)[0]
        require(flags & 0x160 == 0x160, "Missing ASLR / high entropy / DEP")
        require(b"Microsoft.Windows.Common-Controls" in raw, "Missing v6 manifest")
        require((ROOT / "LICENSE").read_bytes() in raw, "Missing license")
        require(all(dll not in raw.lower() for dll in
                    (b"libgcc_", b"libwinpthread-", b"libstdc++-", b"cygwin1.dll")),
                "Unexpected non-system runtime dependency")


def build() -> None:
    prefix = "x86_64-w64-mingw32-"
    cc = tool(prefix+"gcc", "gcc")
    rc = tool(prefix+"windres", "windres")
    nsis = tool("makensis")
    target = subprocess.check_output([cc, "-dumpmachine"], text=True).strip()
    require(target == "x86_64-w64-mingw32", "Use the MinGW-w64 x64 (MSVCRT) toolchain")
    os.environ["SOURCE_DATE_EPOCH"] = "1797206400"
    DIST.mkdir(exist_ok=True)
    require(not DIST.is_symlink() and DIST.resolve().parent == ROOT, "Unsafe dist path")
    for output in (APP, SETUP, SUMS):
        require(not output.is_symlink() and (not output.exists() or
                (output.is_file() and output.stat().st_nlink == 1)), "Unsafe build output")
    with tempfile.TemporaryDirectory() as temp:
        resources = Path(temp) / "app.o"
        run(rc, "-I.", "installer/app.rc", "-O", "coff", "-o", resources)
        run(cc, "-std=c11", "-Iinclude", "-municode", "-mwindows", "-DUNICODE",
            "-D_UNICODE", "-D_WIN32_WINNT=0x0A00", "-DWC_ENABLE_RECYCLE=0",
            "-finput-charset=UTF-8", "-O2", "-Wall", "-Wextra", "-static", "-s",
            "-Wl,--no-insert-timestamp,--dynamicbase,--high-entropy-va,--nxcompat",
            *sorted(p.relative_to(ROOT) for p in (ROOT / "src").glob("*.c")), resources,
            "-lbcrypt", "-lcomctl32", "-lcomdlg32", "-lole32", "-lshell32",
            "-luuid", "-lgdi32", "-luser32", "-ladvapi32", "-o", APP)
    verify_pe(APP)
    flag = "/" if os.name == "nt" else "-"
    # NSIS File on Windows cannot reliably split forward-slash paths.
    # Supply native absolute paths, each as a single argument (including spaces).
    run(nsis, flag+"V2", flag+"WX", flag+"INPUTCHARSET", "UTF8", flag+"NOCD",
        flag+f"DWC_PAYLOAD={APP}", flag+f"DWC_SETUP={SETUP}",
        ROOT / "installer" / "setup.nsi")
    verify_pe(SETUP)
    checks = "".join(f"{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.name}\n"
                     for p in (APP, SETUP))
    SUMS.write_text(checks, encoding="ascii", newline="\n")
    print(checks, end="")


if __name__ == "__main__":
    build()
