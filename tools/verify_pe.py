#!/usr/bin/env python3
"""
Audit Release Majestic_Codex.exe for:
  1. 8/8 MSVC PE Hardening flags (/DYNAMICBASE, /HIGHENTROPYVA, /NXCOMPAT, /GUARD:CF,
     /CETCOMPAT, /DEPENDENTLOADFLAG:0x800, /BREPRO, /MT static CRT).
  2. Clean Windows-only DLL import table (zero VCRUNTIME/MSVCP dynamic runtime deps,
     zero game-process inspection or input-interception APIs).
  3. Embedded application manifest (asInvoker, PerMonitorV2, UTF-8 activeCodePage).
  4. Strict YARA / VirusTotal string hygiene in binary string literals.

Usage:
    python tools/verify_pe.py build/Release/Majestic_Codex.exe
"""

from __future__ import annotations

import argparse
import re
import shutil
import subprocess
import sys
from pathlib import Path


DEFAULT_EXE = Path(__file__).resolve().parent.parent / "build" / "Release" / "Majestic_Codex.exe"

FORBIDDEN_APIS = (
    "OpenProcess",
    "ReadProcessMemory",
    "WriteProcessMemory",
    "VirtualAllocEx",
    "CreateRemoteThread",
    "SetWindowsHookEx",
    "SendInput",
    "NtReadVirtualMemory",
    "NtWriteVirtualMemory",
    "RegOpenKeyExW",
    "RegSetValueExW",
    "RegDeleteValueW",
)

FORBIDDEN_YARA_STRINGS = (
    b"inject",
    b"injection",
    b"dllinject",
    b"keylog",
    b"wh_keyboard_ll",
    b"bypass",
    b"readprocessmemory",
    b"writeprocessmemory",
)


def find_dumpbin() -> str:
    on_path = shutil.which("dumpbin")
    if on_path:
        return on_path

    # Probe standard Visual Studio BuildTools / Community / Enterprise locations via vswhere
    vswhere = Path(r"C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe")
    if vswhere.is_file():
        res = subprocess.run(
            [
                str(vswhere),
                "-latest",
                "-products",
                "*",
                "-requires",
                "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
                "-property",
                "installationPath",
            ],
            capture_output=True,
            text=True,
            check=False,
        )
        install_root = res.stdout.strip()
        if install_root:
            candidates = sorted(
                Path(install_root).glob("VC/Tools/MSVC/*/bin/Hostx64/x64/dumpbin.exe"),
                reverse=True,
            )
            if candidates:
                return str(candidates[0])

    # Fallback glob across VS editions
    for base in (Path(r"C:\Program Files\Microsoft Visual Studio"), Path(r"C:\Program Files (x86)\Microsoft Visual Studio")):
        if base.is_dir():
            candidates = sorted(
                base.glob("*/*/VC/Tools/MSVC/*/bin/Hostx64/x64/dumpbin.exe"),
                reverse=True,
            )
            if candidates:
                return str(candidates[0])

    raise FileNotFoundError("dumpbin.exe not found on PATH or in Visual Studio installations.")


def run_dumpbin(dumpbin: str, flag: str, exe_path: Path) -> str:
    res = subprocess.run(
        [dumpbin, flag, str(exe_path)],
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        check=True,
    )
    return res.stdout


def audit_binary(exe_path: Path) -> int:
    if not exe_path.is_file():
        print(f"[FAIL] Binary not found: {exe_path}", file=sys.stderr)
        return 1

    dumpbin = find_dumpbin()
    print(f"=== PE Hardening & Hygiene Audit: {exe_path.name} ({exe_path.stat().st_size:,} bytes) ===")
    print(f"Tool: {dumpbin}")

    headers = run_dumpbin(dumpbin, "/HEADERS", exe_path)
    loadcfg = run_dumpbin(dumpbin, "/LOADCONFIG", exe_path)
    imports = run_dumpbin(dumpbin, "/IMPORTS", exe_path)
    dependents = run_dumpbin(dumpbin, "/DEPENDENTS", exe_path)
    raw_bytes = exe_path.read_bytes()

    failures: list[str] = []

    def check(name: str, ok: bool, detail: str = "") -> None:
        status = "OK" if ok else "FAIL"
        suffix = f" ({detail})" if detail else ""
        print(f"  [{status}] {name}{suffix}")
        if not ok:
            failures.append(f"{name}{suffix}")

    # 1. PE Hardening flags (8/8)
    print("\n1. PE Hardening:")
    check("Dynamic base (ASLR /DYNAMICBASE)", "dynamic base" in headers.lower())
    check("High Entropy VA (/HIGHENTROPYVA)", "high entropy virtual addresses" in headers.lower())
    check("NX compatible (DEP /NXCOMPAT)", "nx compatible" in headers.lower())
    check(
        "Control Flow Guard (/GUARD:CF)",
        "control flow guard" in headers.lower() and "cf instrumented" in loadcfg.lower(),
    )
    check(
        "Shadow Stack (/CETCOMPAT)",
        "cet compatible" in headers.lower() or "cet shadow stack" in loadcfg.lower(),
    )
    check(
        "Safe DLL search (/DEPENDENTLOADFLAG:0x800)",
        bool(re.search(r"\b0*800\s+dependent load flag\b", loadcfg, re.IGNORECASE)),
    )
    check(
        "Reproducible build (/BREPRO)",
        bool(re.search(r"\brepro\b", headers, re.IGNORECASE)),
    )

    dlls = sorted(
        {m.group(1) for m in re.finditer(r"^\s+([A-Za-z0-9_.\-]+\.dll)\s*$", dependents, re.MULTILINE)}
    )
    has_dynamic_crt = any(
        d.lower().startswith(("vcruntime", "msvcp", "ucrtbase", "api-ms-win-crt")) for d in dlls
    )
    check("Static CRT (/MT — zero VCRUNTIME/MSVCP DLLs)", not has_dynamic_crt, f"{len(dlls)} system DLLs")

    # 2. Import table cleanliness
    print("\n2. Imports & Process Isolation:")
    print("  DLLs:", ", ".join(dlls))
    bad_apis = [api for api in FORBIDDEN_APIS if api in imports]
    check("Zero forbidden process/input APIs", not bad_apis, f"found={bad_apis}" if bad_apis else "clean")

    # 3. Embedded Manifest
    print("\n3. Embedded Manifest:")
    check('UAC level="asInvoker"', b'level="asInvoker"' in raw_bytes)
    check("PerMonitorV2 DPI Awareness", b"PerMonitorV2" in raw_bytes)
    check("UTF-8 activeCodePage", b"UTF-8" in raw_bytes)

    # 4. YARA string hygiene
    print("\n4. YARA String Hygiene:")
    low = raw_bytes.lower()
    # Note: FreeType or third-party libs must not leak forbidden terms either; check case-insensitively
    found_yara = [tok.decode("ascii") for tok in FORBIDDEN_YARA_STRINGS if tok in low]
    check("Zero trigger strings in binary", not found_yara, f"found={found_yara}" if found_yara else "clean")

    if failures:
        print(f"\n[FAILED] {len(failures)} audit check(s) failed:", file=sys.stderr)
        for f in failures:
            print(f"  - {f}", file=sys.stderr)
        return 1

    print("\n[ALL PASSED] 8/8 PE Hardening, clean system imports, valid manifest, clean YARA hygiene.")
    return 0


def main() -> int:
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    parser = argparse.ArgumentParser(description="Verify PE Hardening, imports, manifest, and string hygiene.")
    parser.add_argument("exe", nargs="?", type=Path, default=DEFAULT_EXE, help="Path to Majestic_Codex.exe")
    args = parser.parse_args()
    return audit_binary(args.exe)


if __name__ == "__main__":
    raise SystemExit(main())
