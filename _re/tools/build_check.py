"""Compile-check the port with MSVC (x86, C++17): every .cpp under src/ -> .obj.

Usage: python build_check.py [file-or-dir ...] [--toolchain T] [--arch A]   (default: all of src/, MSVC x86)
Objects go to the session scratch dir; only diagnostics are printed.
Without MSVC (no vcvars32.bat) the files are syntax-checked with a 32-bit g++ instead.
--toolchain msvc|clang-cl|gcc|clang|apple-clang and --arch x86|x64|arm64 pick another compiler (tools/build/toolchain.py);
the gnu family only checks the syntax. The flags are the src_check target of tools/build/targets.json.
"""
import argparse
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools", "build"))
import toolchain                                                              # noqa: E402
from toolchain import Toolchain, VSWHERE                                      # noqa: E402,F401

SRC = os.path.join(ROOT, "src")
TARGET = toolchain.target("src_check")


def find_vcvars():
    """vcvars32.bat of the newest Visual Studio with the C++ tools (VS 2026 lives on T:)."""
    return toolchain.find_vcvars("x86")


def has_windows_sdk(vcvars):
    """The C runtime headers (stdio.h) and windows.h come from the Windows SDK, a separate
    Visual Studio component; without it every file fails on its first include."""
    r = subprocess.run(f'"{vcvars}" >nul 2>nul && set WindowsSdkDir', shell=True,
                       capture_output=True, text=True)
    return "WindowsSdkDir=" in r.stdout and r.stdout.split("WindowsSdkDir=", 1)[1].strip() != ""


VCVARS = find_vcvars()
FLAGS = Toolchain("msvc", "x86").compile_flags(TARGET)


def collect(args):
    """The .cpp files of `args` (files or directories; default all of src/), without tier1/ (built with g++)."""
    return toolchain.walk_sources(args or [SRC], TARGET["sources"]["exclude_dirs"])


GXX_FLAGS = Toolchain("gcc", "x86").compile_flags(TARGET)


def check_gxx(files, tc=None):
    """Syntax check with the gnu family: by default the fallback, a 32-bit g++."""
    import shutil
    if tc is None:
        tc = Toolchain("gcc", "x86")
        tc.cxx = shutil.which("g++")
        if not tc.cxx:
            sys.exit("neither MSVC nor g++ found")
    flags = tc.compile_flags(TARGET)
    failed, lines = tc.compile_gnu(None, files, flags, None, jobs=8)
    errors = [l for l in lines if ": error:" in l or "fatal error:" in l]
    warnings = [l for l in lines if ": warning:" in l]
    for l in lines:
        print(l.replace(ROOT + "\\", "").replace(ROOT + "/", ""))
    print(f"\n{len(files)} files ({tc.cxx} {tc.arch} syntax check), {len(errors)} errors, {len(warnings)} warnings")
    sys.exit(1 if errors or failed else 0)


def check_msvc(files, tc):
    out = tc.work_dir(TARGET)
    os.makedirs(out, exist_ok=True)
    r = tc.compile_rsp(out, files, tc.compile_flags(TARGET))
    # (vcvars32 calls vswhere, which is not on the PATH: its two-line complaint is dropped.)
    noise = ("Compiling...", "Generating Code...", "operable program or batch file.")
    lines = [l for l in (r.stdout + r.stderr).splitlines()
             if l.strip() and not l.strip().endswith(".cpp") and "vswhere" not in l
             and l.strip() not in noise]
    errors = [l for l in lines if ": error" in l or "fatal error" in l]
    warnings = [l for l in lines if ": warning" in l]
    for l in lines:
        print(l.replace(ROOT + "\\", ""))
    print(f"\n{len(files)} files{'' if tc.is_reference else ' (' + tc.describe() + ')'}, {len(errors)} errors, {len(warnings)} warnings")
    sys.exit(1 if errors else 0)


def main():
    ap = argparse.ArgumentParser(description="Compile-check src/.")
    ap.add_argument("paths", nargs="*")
    toolchain.add_options(ap)
    args = ap.parse_args()
    files = collect(args.paths)
    if not args.toolchain and not args.arch:
        # The reference: MSVC x86, else the 32-bit g++ syntax check.
        if not VCVARS:
            check_gxx(files)
        if not has_windows_sdk(VCVARS):
            print("MSVC found but no Windows SDK (add it in the Visual Studio Installer); using g++\n")
            check_gxx(files)
        tc = Toolchain("msvc", "x86")
        tc.vcvars = VCVARS
        check_msvc(files, tc)
    tc = Toolchain.select(args.toolchain, args.arch).require()
    if tc.family == "gnu":
        check_gxx(files, tc)
    check_msvc(files, tc)


if __name__ == "__main__":
    main()
