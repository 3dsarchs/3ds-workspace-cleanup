"""Run only on a disposable Windows 10/11 x64 VM. No real project inputs."""
# SPDX-License-Identifier: MIT
from pathlib import Path
import hashlib
import os
import subprocess
import sys
import tempfile
import time
from build import APP, SETUP, SUMS, VERSION, require, verify_pe


def digest(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def execute(exe: Path, *args: str, code: int = 0) -> str:
    result = subprocess.run([exe, *args], capture_output=True, timeout=60)
    require(result.returncode == code, f"{exe.name} {args}: unexpected exit {result.returncode}")
    return result.stdout.decode("utf-8")


def smoke() -> None:
    require(sys.platform == "win32" and sys.argv[1:] == ["--disposable-vm"],
            "Use only on a fresh disposable Windows VM: python installer/smoke.py --disposable-vm")
    import winreg
    appdir = Path(os.environ["LOCALAPPDATA"]) / "Programs" / "3DS Workspace Cleanup"
    link = (Path(os.environ["APPDATA"]) / "Microsoft/Windows/Start Menu/Programs" /
            "3DS Workspace Cleanup.lnk")
    key = r"Software\Microsoft\Windows\CurrentVersion\Uninstall\3DSWorkspaceCleanup"

    def registry() -> dict[str, str]:
        try:
            with winreg.OpenKey(winreg.HKEY_CURRENT_USER, key, 0,
                                winreg.KEY_READ | winreg.KEY_WOW64_64KEY) as handle:
                return {k: winreg.QueryValueEx(handle, k)[0] for k in
                        ("DisplayVersion", "InstallLocation", "UninstallString")}
        except FileNotFoundError:
            return {}

    require(not appdir.exists() and not link.exists() and not registry(), "Clean profile required")
    for file in (APP, SETUP):
        verify_pe(file)
        require(f"{digest(file)}  {file.name}" in SUMS.read_text().splitlines(), "Bad SHA")
    execute(APP, "--self-test")
    execute(SETUP, "/S")
    installed = appdir / APP.name
    uninstaller = appdir / "Uninstall.exe"
    require(registry() == {"DisplayVersion": VERSION, "InstallLocation": str(appdir),
                           "UninstallString": f'"{uninstaller}"'}, "Registration mismatch")
    require(link.is_file() and uninstaller.is_file() and digest(installed) == digest(APP),
            "Expected identical installed app, Start shortcut and uninstaller")
    require({p.name for p in appdir.iterdir()} == {APP.name, uninstaller.name},
            "Unexpected installed files")
    execute(SETUP, "/S", code=2)  # No overwrite.
    execute(installed, "--self-test")
    execute(installed, "--report", appdir.anchor, code=1)
    execute(installed, "--not-a-command", code=2)
    with tempfile.TemporaryDirectory(prefix="3ds-qa ", dir=Path.home()) as tmp:
        root = Path(tmp)
        (root / "master").mkdir()
        (root / "backup").mkdir()
        original = root / "master" / "plano.txt"
        duplicate = root / "copia á.txt"
        ignored = root / "backup" / "respaldo.txt"
        different = root / "otra.txt"
        for p in (original, duplicate, ignored):
            p.write_bytes(b"plano")
        different.write_bytes(b"other")

        def snapshot() -> dict[Path, tuple[str, int]]:
            return {p: (digest(p), p.stat().st_mtime_ns) for p in root.rglob("*") if p.is_file()}

        before = snapshot()
        report = execute(installed, "--report", str(root))
        require(report == execute(APP, "--report", str(root)), "Portable and installed reports differ")
        rows = [row.split("\t") for row in report.splitlines() if row.startswith("review-duplicate\t")]
        require(len(rows) == 1 and rows[0][1] == "5" and rows[0][3] == digest(original)
                and rows[0][4:] == [r".\copia á.txt", r".\master\plano.txt"],
                "Expected one candidate and its exact protected survivor")
        require("respaldo.txt" not in report and snapshot() == before, "Scope or writes unexpected")
        sentinel = appdir / "my-own-report.tsv"
        with sentinel.open("xb") as out:
            out.write(report.encode("utf-8"))
        # NSIS copies itself to a temporary location before uninstalling.
        execute(uninstaller, "/S")
        for _ in range(100):
            if not registry() and not uninstaller.exists():
                break
            time.sleep(.1)
        require(not registry() and not installed.exists() and not link.exists()
                and not uninstaller.exists(), "Uninstall incomplete")
        require(sentinel.read_bytes() == report.encode("utf-8") and snapshot() == before,
                "Uninstall altered unrelated data")
        sentinel.unlink()  # Only our own synthetic file, after checking it.
        appdir.rmdir()
    print("PASS: self-test, install, refusal, read-only inventory, uninstall, data preservation")


if __name__ == "__main__":
    smoke()
