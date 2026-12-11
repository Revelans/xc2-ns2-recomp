#!/usr/bin/env python3
"""Host C++ build helpers shared by the xc2/tests/*.cpp suites.

These suites compile one small .cpp with whatever host compiler is on PATH.
On Windows that compiler is usually clang++ from LLVM, and clang++ needs the
MSVC headers and import libraries. A bare shell has neither, so the build dies
with:

    clang++: error: unable to find a Visual Studio installation
    .../cassert: file not found

That is not a code failure, but every suite reported one (and with it
"agent-brief.ps1 -VerifyCloseout" failed) unless the shell had already run a
maintainer-only env script. ensure_msvc_env() finds the toolset on its own and
copies INCLUDE / LIB / PATH into os.environ, so the suites work from any shell.

Lookup order:
  1. an already active environment (VSCMD_VER, or INCLUDE + LIB);
  2. XC2_MSVC_DIR / VCToolsInstallDir / VCINSTALLDIR, when a caller sets one;
  3. vswhere (normal Visual Studio / Build Tools installs);
  4. a shallow scan for <root>/.../VC/Tools/MSVC/<ver> next to the system and
     repository drives, for toolchains installed outside the installer
     (a portable Build Tools tree does not register with vswhere).
"""

from __future__ import annotations

import functools
import locale
import os
from pathlib import Path
import subprocess

_VC_REQUIRE = "Microsoft.VisualStudio.Component.VC.Tools.x86.x64"
_SCAN_DEPTH = 3


def _decode(raw: bytes) -> str:
    enc = os.device_encoding(1) or locale.getpreferredencoding(False) or "utf-8"
    try:
        return raw.decode(enc, errors="replace")
    except LookupError:
        return raw.decode("utf-8", errors="replace")


def _is_toolset(path: Path) -> bool:
    """A toolset root holds include/, lib/x64 and bin/Hostx64/x64."""
    return (path / "include").is_dir() and (path / "lib" / "x64").is_dir()


def _from_env() -> Path | None:
    for var in ("XC2_MSVC_DIR", "VCToolsInstallDir", "VCINSTALLDIR"):
        raw = os.environ.get(var)
        if not raw:
            continue
        path = Path(raw)
        for cand in (path, path / "Tools" / "MSVC", path / "VC" / "Tools" / "MSVC"):
            if _is_toolset(cand):
                return cand
            if cand.is_dir():
                for child in sorted(cand.iterdir(), reverse=True):
                    if _is_toolset(child):
                        return child
    return None


def _vswhere() -> Path | None:
    bases = (os.environ.get("ProgramFiles(x86)"), os.environ.get("ProgramFiles"))
    for base in bases:
        if not base:
            continue
        cand = Path(base) / "Microsoft Visual Studio" / "Installer" / "vswhere.exe"
        if cand.is_file():
            return cand
    return None


def _from_vswhere() -> Path | None:
    vswhere = _vswhere()
    if vswhere is None:
        return None
    for extra in (["-requires", _VC_REQUIRE], []):
        cmd = [str(vswhere), "-latest", "-products", "*", *extra, "-property", "installationPath"]
        try:
            res = subprocess.run(cmd, capture_output=True, timeout=120)
        except (OSError, subprocess.SubprocessError):
            continue
        if res.returncode != 0:
            continue
        for line in _decode(res.stdout).splitlines():
            line = line.strip()
            if not line or not Path(line).is_dir():
                continue
            msvc = Path(line) / "VC" / "Tools" / "MSVC"
            if not msvc.is_dir():
                continue
            for child in sorted(msvc.iterdir(), reverse=True):
                if _is_toolset(child):
                    return child
    return None


def _scan_roots() -> list[Path]:
    roots: list[Path] = []
    for base in (os.environ.get("ProgramFiles"), os.environ.get("ProgramFiles(x86)")):
        if base:
            roots.append(Path(base))
    drives = {os.environ.get("SystemDrive", "C:") + "\\", Path(__file__).resolve().anchor}
    for drive in drives:
        roots.append(Path(drive))
    return roots


def _from_scan() -> Path | None:
    for root in _scan_roots():
        if not root.is_dir():
            continue
        level = [root]
        for _ in range(_SCAN_DEPTH):
            nxt: list[Path] = []
            for parent in level:
                try:
                    children = [p for p in parent.iterdir() if p.is_dir()]
                except (OSError, PermissionError):
                    continue
                if parent.name == "MSVC":
                    for child in sorted(children, reverse=True):
                        if _is_toolset(child):
                            return child
                for child in children:
                    if (child / "VC" / "Tools").is_dir():
                        msvc = child / "VC" / "Tools" / "MSVC"
                        if msvc.is_dir():
                            for ver in sorted(msvc.iterdir(), reverse=True):
                                if _is_toolset(ver):
                                    return ver
                    nxt.append(child)
            level = nxt
    return None


def _windows_sdk() -> tuple[Path, str] | None:
    """Newest installed Windows 10/11 SDK (include + Lib/<ver>), as (root, version)."""
    bases = []
    for base in (os.environ.get("ProgramFiles(x86)"), os.environ.get("ProgramFiles")):
        if base:
            bases.append(Path(base) / "Windows Kits" / "10")
    for base in bases:
        inc = base / "Include"
        if not inc.is_dir():
            continue
        versions = sorted((p.name for p in inc.iterdir() if p.is_dir()), reverse=True)
        for ver in versions:
            if (inc / ver / "ucrt").is_dir() and (base / "Lib" / ver / "ucrt" / "x64").is_dir():
                return base, ver
    return None


def _apply(toolset: Path, origin: str) -> str:
    sdk = _windows_sdk()
    if sdk is None:
        return f"found the MSVC toolset at {toolset} but no Windows SDK"
    sdk_root, sdk_ver = sdk
    inc = [
        toolset / "include",
        sdk_root / "Include" / sdk_ver / "ucrt",
        sdk_root / "Include" / sdk_ver / "um",
        sdk_root / "Include" / sdk_ver / "shared",
        sdk_root / "Include" / sdk_ver / "winrt",
    ]
    lib = [
        toolset / "lib" / "x64",
        sdk_root / "Lib" / sdk_ver / "ucrt" / "x64",
        sdk_root / "Lib" / sdk_ver / "um" / "x64",
    ]
    os.environ["INCLUDE"] = ";".join(str(p) for p in inc)
    os.environ["LIB"] = ";".join(str(p) for p in lib)
    host_bin = toolset / "bin" / "Hostx64" / "x64"
    if host_bin.is_dir():
        os.environ["PATH"] = str(host_bin) + ";" + os.environ.get("PATH", "")
    return f"activated MSVC {toolset.name} ({origin}) + Windows SDK {sdk_ver}"


@functools.lru_cache(maxsize=1)
def ensure_msvc_env() -> str:
    """Make the MSVC toolset visible to the compiler. Returns a one-line status."""
    if os.name != "nt":
        return "not Windows: no MSVC needed"
    if os.environ.get("VSCMD_VER") or (os.environ.get("INCLUDE") and os.environ.get("LIB")):
        return "MSVC environment already active"

    toolset = _from_env()
    if toolset is not None:
        return _apply(toolset, "environment")
    toolset = _from_vswhere()
    if toolset is not None:
        return _apply(toolset, "vswhere")
    toolset = _from_scan()
    if toolset is not None:
        return _apply(toolset, "disk scan")
    return "no MSVC toolset found (looked at XC2_MSVC_DIR, vswhere and the disk)"


def compiler_hint(status: str) -> str:
    """Context for a failed compile: the environment and the usual cause."""
    if status.startswith("activated") or "already active" in status:
        return status
    return f"{status}; run a Visual Studio developer prompt if the compiler still cannot find its headers"
