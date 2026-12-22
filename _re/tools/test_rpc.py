"""Tests the dedicated server's management protocol without the game: the JSON reader and writer (src/common/json.h),
the protocol's requests and answers over a server that is not the game (src/net/rpc_protocol.h) and its TCP side over
the loopback (src/net/rpc_listener.h). Builds test_rpc.cpp with those sources and runs it.

Usage: python test_rpc.py [--toolchain msvc|gcc|clang] [--arch x86|x64|...]

The default is MSVC x64. With gcc or clang (CXX, CXXFLAGS: on Windows a MinGW g++ with CXXFLAGS=-DLS3D_FORCE_POSIX) it
is the POSIX build's sockets. The work goes to %TEMP%\\test_rpc_<toolchain>_<arch>; the test listens on a free port of
127.0.0.1 for as long as it runs.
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

SOURCES = [os.path.join(HERE, "test_rpc.cpp")] + [os.path.join(ROOT, "src", *path.split("/")) for path in (
    "common/json.cpp", "net/rpc_protocol.cpp", "net/rpc_listener.cpp")]


def build(tc, work):
    exe = os.path.join(work, "test_rpc" + (".exe" if os.name == "nt" else ""))
    src = os.path.join(ROOT, "src")
    if tc.family == "msvc":
        flags = ('/nologo /std:c++17 /EHsc /W4 /WX /O2 /MT /DHD2_DEDICATED /DWIN32_LEAN_AND_MEAN /DNOMINMAX '
                 '/D_CRT_SECURE_NO_WARNINGS /I"%s"' % src)
        line = 'cl %s /Fe"%s" /Fo"%s\\\\" %s ws2_32.lib || exit /b 1' % (
            flags, exe, work, " ".join('"%s"' % source for source in SOURCES))
        r = tc.run_bat(os.path.join(work, "build.bat"), [line])
    else:
        cxx = os.environ.get("CXX") or tc.cxx
        cmd = [cxx, "-std=c++17", "-O2", "-Wall", "-Wextra", "-DHD2_DEDICATED", "-I", src, "-o", exe] + SOURCES
        cmd[1:1] = shlex.split(os.environ.get("CXXFLAGS", ""))
        if sys.platform == "win32":
            cmd += ["-static", "-lws2_32"]
        else:
            cmd.append("-pthread")
        r = subprocess.run(cmd, capture_output=True, text=True, errors="replace")
    if r.returncode != 0:
        print(r.stdout + r.stderr)
        sys.exit("test_rpc: the build failed (%s)" % tc.describe())
    return exe


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--toolchain", default="msvc")
    parser.add_argument("--arch", default="x64")
    args = parser.parse_args()
    tc = Toolchain.select(args.toolchain, args.arch).require()
    work = os.path.join(tempfile.gettempdir(), "test_rpc_%s_%s" % (args.toolchain, args.arch))
    os.makedirs(work, exist_ok=True)
    exe = build(tc, work)
    r = subprocess.run([exe, work], cwd=work, capture_output=True, text=True, errors="replace")
    print((r.stdout + r.stderr).strip())
    print("test_rpc (%s): %s" % (tc.describe(), "passed" if r.returncode == 0 else "FAILED"))
    return r.returncode


if __name__ == "__main__":
    sys.exit(main())
