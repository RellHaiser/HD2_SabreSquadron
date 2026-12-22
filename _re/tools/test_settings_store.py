"""Tests the settings store (src/common/settings_store.h), the registry calls over it (common/registry.h) and the user
data directory (common/user_data.h): builds test_settings_store.cpp and runs it.

Usage: python test_settings_store.py [--toolchain msvc|gcc|clang] [--arch x64|...]

The store is the portable builds' (64-bit Windows, POSIX), so the default is MSVC x64: the INI file, the game's registry
calls over it, and the import of a test key made under HKCU\\Software\\HD2SettingsStoreTest (deleted again; it reads
HKLM\\Software\\Illusion Softworks\\Hidden & Dangerous 2 too, and writes nothing there). With gcc or clang (CXX, CXXFLAGS:
on Windows a MinGW g++ with CXXFLAGS=-DLS3D_FORCE_POSIX) it is the POSIX build: no registry. The work goes to
%TEMP%\\test_settings_store_<toolchain>_<arch>; the test runs there, its settings.ini beside it.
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

SOURCE = os.path.join(HERE, "test_settings_store.cpp")


def build(tc, work):
    exe = os.path.join(work, "test_settings_store" + (".exe" if os.name == "nt" else ""))
    src = os.path.join(ROOT, "src")
    if tc.family == "msvc":
        flags = '/nologo /std:c++17 /EHsc /W4 /WX /O2 /MT /D_CRT_SECURE_NO_WARNINGS /I"%s"' % src
        line = 'cl %s /Fe"%s" /Fo"%s\\\\" "%s" advapi32.lib || exit /b 1' % (flags, exe, work, SOURCE)
        r = tc.run_bat(os.path.join(work, "build.bat"), [line])
    else:
        cxx = os.environ.get("CXX") or tc.cxx
        cmd = [cxx, "-std=c++17", "-O2", "-Wall", "-Wextra", "-I", src, "-o", exe, SOURCE]
        cmd[1:1] = shlex.split(os.environ.get("CXXFLAGS", ""))
        if sys.platform != "win32":
            cmd.append("-pthread")
        r = subprocess.run(cmd, capture_output=True, text=True, errors="replace")
    if r.returncode != 0:
        print(r.stdout + r.stderr)
        sys.exit("test_settings_store: the build failed (%s)" % tc.describe())
    return exe


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--toolchain", default="msvc")
    parser.add_argument("--arch", default="x64")
    args = parser.parse_args()
    if args.toolchain in ("msvc", "clang-cl") and args.arch == "x86":
        sys.exit("test_settings_store: the 32-bit Windows build calls the registry itself (no store); use x64")
    tc = Toolchain.select(args.toolchain, args.arch).require()
    work = os.path.join(tempfile.gettempdir(), "test_settings_store_%s_%s" % (args.toolchain, args.arch))
    os.makedirs(work, exist_ok=True)
    exe = build(tc, work)
    r = subprocess.run([exe, work], cwd=work, capture_output=True, text=True, errors="replace")
    print((r.stdout + r.stderr).strip())
    print("test_settings_store (%s): %s" % (tc.describe(), "passed" if r.returncode == 0 else "FAILED"))
    return r.returncode


if __name__ == "__main__":
    sys.exit(main())
