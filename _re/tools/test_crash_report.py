"""Tests the crash report off Windows (src/game/crash_report.cpp's signal handler): builds test_crash_report.cpp with
the reporter and runs it. It crashes a child of itself three ways and checks the report the child appended to
<exe>.RPT (see the .cpp).

Usage: python test_crash_report.py [--toolchain gcc|clang|apple-clang] [--arch x64|arm64]

A POSIX system's build (CXX, CXXFLAGS, LDFLAGS are added). On Windows a MinGW g++ with CXXFLAGS=-DLS3D_FORCE_POSIX only
checks that it compiles: that build has no signal handler. The work goes to %TEMP%\\test_crash_report_<toolchain>_<arch>.
"""
import argparse
import os
import shlex
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "tools", "build"))
from toolchain import Toolchain                     # noqa: E402

SOURCES = [os.path.join(HERE, "test_crash_report.cpp"), os.path.join(ROOT, "src", "game", "crash_report.cpp")]


def build(tc, work):
    exe = os.path.join(work, "test_crash_report")   # (no extension, as the game's off Windows)
    if sys.platform == "win32":
        exe += ".exe"
    cxx = os.environ.get("CXX") or tc.cxx
    # -g: frame information for the unwinder; -rdynamic: the test's functions named in the call stack.
    cmd = [cxx, "-std=c++17", "-O1", "-g", "-Wall", "-I", os.path.join(ROOT, "src"),
           *shlex.split(os.environ.get("CXXFLAGS", "")), "-o", exe, *SOURCES]
    if sys.platform != "win32":
        cmd.append("-rdynamic")
    if sys.platform.startswith("linux"):
        cmd.append("-ldl")
    cmd += shlex.split(os.environ.get("LDFLAGS", ""))
    r = subprocess.run(cmd, capture_output=True, text=True, errors="replace")
    if r.returncode != 0:
        print(r.stdout + r.stderr)
        sys.exit("test_crash_report: the build failed (%s)" % tc.describe())
    return exe


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--toolchain", default=None)
    parser.add_argument("--arch", default=None)
    args = parser.parse_args()
    tc = Toolchain.select(args.toolchain, args.arch).require()
    if tc.family != "gnu":
        sys.exit("test_crash_report: a GCC or Clang build (the Windows builds' report is dbghelp's: "
                 "_re/harness/script_module/crash_test.cpp)")
    work = os.path.join(tempfile.gettempdir(), "test_crash_report_%s_%s" % (tc.name, tc.arch))
    os.makedirs(work, exist_ok=True)
    exe = build(tc, work)
    r = subprocess.run([exe], cwd=work, capture_output=True, text=True, errors="replace")
    print((r.stdout + r.stderr).strip())
    print("test_crash_report (%s): %s" % (tc.describe(), "passed" if r.returncode == 0 else "FAILED"))
    return r.returncode


if __name__ == "__main__":
    sys.exit(main())
