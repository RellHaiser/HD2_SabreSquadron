"""Build rw_data.dll and its import library from the rw_data/ subtree (RellHaiser/rw_data has no build script).

Output: rw_data/build/msvc/rw_data.dll, .lib, .pdb (ignored by git); objects in %TEMP%\\rw_data_build. The flags are the game's
release ones (/O2 /MT, x87 floats); rw_data.def pins the original's 26 exports and ordinals. The subtree itself is not edited.
The sources and flags are the "rw_data" target of tools/build/targets.json.

Usage: python build_rw_data.py [--toolchain T] [--arch A]
    Any toolchain but MSVC x86 (the default) only compiles, into %TEMP%\\rw_data_build_<toolchain>_<arch>: rw_data still
    uses Win32 files and locks, so it builds on Windows only until it is ported.
"""
import argparse
import glob
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from build_check import VCVARS, ROOT                                          # noqa: E402,F401
import toolchain                                                              # noqa: E402
from toolchain import Toolchain                                               # noqa: E402

TARGET = toolchain.target("rw_data")
RW = os.path.join(ROOT, "rw_data")
OUT = os.path.join(ROOT, *TARGET["outputs"]["dir"].split("/"))
REFERENCE = Toolchain("msvc", "x86")
OBJ = REFERENCE.work_dir(TARGET)
CL = REFERENCE.compile_flags(TARGET) + ['/Fo"%s\\\\"' % OBJ]
LINK = REFERENCE.link_flags(TARGET)
LIBS = TARGET["msvc"]["libs"]


def noise(s):
    # (dta_internal.h defines the macros the command line also sets: C4005 and its note are dropped; vcvars' vswhere complaint too.)
    return not s or s.endswith(".cpp") or "C4005" in s or "previously declared" in s or "vswhere" in s or "operable program" in s \
        or "Creating library" in s or s == "Generating Code..."


def compile_only(tc):
    obj = tc.work_dir(TARGET)
    os.makedirs(obj, exist_ok=True)
    srcs = toolchain.sources(TARGET)
    for o in glob.glob(os.path.join(obj, "*" + tc.obj_ext())):
        os.remove(o)
    flags = tc.compile_flags(TARGET)
    if tc.family == "msvc":
        r = tc.run_bat(os.path.join(obj, "build.bat"), ['%s %s /Fo"%s\\\\" %s' % (tc.cl, " ".join(flags), obj, " ".join('"%s"' % s for s in srcs))])
        rc, lines = r.returncode, (r.stdout + r.stderr).splitlines()
    else:
        objname = lambda f: os.path.join(obj, os.path.splitext(os.path.basename(f))[0] + ".o")
        rc, lines = tc.compile_gnu(obj, srcs, flags, objname)
    for l in lines:
        if not noise(l.strip()):
            print(l.strip()[:220])
    print("rw_data (%s, compile only):" % tc.describe(), "ok ->" if rc == 0 else "failed", obj)
    return 1 if rc else 0


def main():
    ap = argparse.ArgumentParser()
    toolchain.add_options(ap)
    args = ap.parse_args()
    tc = Toolchain.select(args.toolchain, args.arch)
    if not tc.is_reference:
        return compile_only(tc.require())
    if not VCVARS:
        sys.exit("Visual Studio with the C++ x86 tools not found")
    os.makedirs(OUT, exist_ok=True)
    os.makedirs(OBJ, exist_ok=True)
    srcs = toolchain.sources(TARGET)
    for o in glob.glob(os.path.join(OBJ, "*.obj")):
        os.remove(o)
    dll = os.path.join(OUT, TARGET["outputs"]["binary"])
    bat = os.path.join(OBJ, "build.bat")
    with open(bat, "w") as fh:
        fh.write("@echo off\n")
        fh.write('call "%s" >nul\n' % VCVARS)
        fh.write("cl %s %s || exit /b 1\n" % (" ".join(CL), " ".join('"%s"' % s for s in srcs)))
        fh.write('link %s /OUT:"%s" "%s\\*.obj" %s\n' % (" ".join(LINK), dll, OBJ, " ".join(LIBS)))
    r = subprocess.run([bat], capture_output=True, text=True, errors="replace")
    for l in (r.stdout + r.stderr).splitlines():
        s = l.strip()
        if not noise(s):
            print(s[:220])
    print("rw_data:", "ok ->" if r.returncode == 0 else "failed", dll)
    return r.returncode


if __name__ == "__main__":
    sys.exit(main())
