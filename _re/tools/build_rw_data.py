"""Build rw_data.dll and its import library from the rw_data/ subtree (RellHaiser/rw_data has no build script).

Output: rw_data/build/msvc/rw_data.dll, .lib, .pdb (ignored by git); objects in %TEMP%\\rw_data_build. The flags are the game's
release ones (/O2 /MT, x87 floats); rw_data.def pins the original's 26 exports and ordinals (and the port's 27th, dtaModsMounted).
The sources and flags are the "rw_data" target of tools/build/targets.json.

Usage: python build_rw_data.py [--toolchain T] [--arch A] [--test]
    MSVC x64 compiles into %TEMP%\\rw_data_build_<toolchain>_<arch> and link rw_data/build/msvc_<arch>/rw_data.dll
    (its exports by the .def's names, undecorated as that arch has them, and ordinals); clang-cl only compiles. GCC, Clang and Apple Clang build
    the POSIX side (dta_posix.cpp in place of Win32's files and locks) into librw_data.so / .dylib there. On Windows,
    CXXFLAGS=-DLS3D_FORCE_POSIX with MinGW's g++ builds that POSIX side too (rw_data.dll), to check it here.
    --test then builds and runs rw_data/tests: test_ci_path (the case-insensitive path layer), test_dta (the library
    on an archive packed by tools/dta_pack.py, writing a log) and test_mods (the port's Mods folder and LZ4 blocks). test_dta's log must equal rw_data/tests/test_dta.expected,
    which the original rw_data.dll wrote; with MSVC x86 the test also runs the original DLL when RW_DATA_ORIGINAL names
    it or a rw_data.dll is on PATH (H:\\HD2_Unmodified), and compares the logs.
"""
import argparse
import difflib
import glob
import os
import random
import re
import shlex
import shutil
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


def gnu_library_name():
    if os.name == "nt":
        return "rw_data.dll"                  # (MinGW: the LS3D_FORCE_POSIX check)
    return "librw_data.dylib" if sys.platform == "darwin" else "librw_data.so"


def gnu_link_flags():
    flags = shlex.split(os.environ.get("LDFLAGS", ""))
    if os.name != "nt" and sys.platform != "darwin":
        flags.append("-pthread")
    return flags


def link_msvc_other(tc, obj):
    """MSVC's DLL for an arch other than x86, in rw_data/build/msvc_<arch>: the .def's exports with their ordinals, by the
    undecorated names that arch's __stdcall has (_dtaOpen@8 is dtaOpen). Returns (return code, output lines, DLL)."""
    out = os.path.join(RW, "build", "msvc_" + tc.arch)
    os.makedirs(out, exist_ok=True)
    def_file = os.path.join(obj, "rw_data_%s.def" % tc.arch)
    text = open(os.path.join(ROOT, *TARGET["def_file"].split("/"))).read()
    open(def_file, "w").write(re.sub(r"\b_(\w+)@\d+\b", r"\1", text))
    dll = os.path.join(out, TARGET["outputs"]["binary"])
    link = tc.expand(TARGET["msvc"]["link"], TARGET, values={"def_file": def_file})
    r = tc.run_bat(os.path.join(obj, "link.bat"), ['link %s /OUT:"%s" "%s\\*.obj" %s' % (" ".join(link), dll, obj, " ".join(LIBS))])
    return r.returncode, (r.stdout + r.stderr).splitlines(), dll


def build_other(tc):
    """Every toolchain but the reference: MSVC x64 and clang-cl compile; GCC and Clang also link the shared library."""
    obj = tc.work_dir(TARGET)
    os.makedirs(obj, exist_ok=True)
    srcs = toolchain.sources(TARGET)
    for o in glob.glob(os.path.join(obj, "*" + tc.obj_ext())):
        os.remove(o)
    flags = tc.compile_flags(TARGET)
    if tc.family == "msvc":
        r = tc.run_bat(os.path.join(obj, "build.bat"), ['%s %s /Fo"%s\\\\" %s' % (tc.cl, " ".join(flags), obj, " ".join('"%s"' % s for s in srcs))])
        rc, lines = r.returncode, (r.stdout + r.stderr).splitlines()
        if rc == 0 and tc.name == "msvc":
            rc, link_lines, obj = link_msvc_other(tc, obj)
            lines += link_lines
    else:
        objname = lambda f: os.path.join(obj, os.path.splitext(os.path.basename(f))[0] + ".o")
        rc, lines = tc.compile_gnu(obj, srcs, flags, objname)
        if rc == 0:
            lib = os.path.join(obj, gnu_library_name())
            # (Its own name recorded in it, so that what links it needs the bare name: SONAME, Mach-O's install name.)
            own = ["-Wl,-install_name,@rpath/" + os.path.basename(lib)] if sys.platform == "darwin" else \
                ["-Wl,-soname," + os.path.basename(lib)] if not lib.endswith(".dll") else []
            r = subprocess.run([tc.cxx, *tc.arch_flags(), "-shared", "-o", lib, *[objname(f) for f in srcs], *own, *gnu_link_flags()],
                               capture_output=True, text=True, errors="replace")
            rc = r.returncode
            lines += (r.stdout + r.stderr).splitlines()
            if rc == 0:
                obj = lib
    for l in lines:
        if not noise(l.strip()):
            print(l.strip()[:220])
    what = ("linked" if tc.name == "msvc" else "compile only") if tc.family == "msvc" else "POSIX"
    print("rw_data (%s, %s):" % (tc.describe(), what), "ok ->" if rc == 0 else "failed", obj)
    return 1 if rc else 0


# ------------------------------------------------------------------ tests (--test)

TESTS = os.path.join(RW, "tests")
TEST_KEY = "12345678:9ABCDEF0"          # test_dta.cpp's KEY_LOW, KEY_HIGH
EXPECTED_LOG = os.path.join(TESTS, "test_dta.expected")


def make_fixture(work):
    """test_dta's folder: pack/ packed into Test.dta, the same files under disk/, and an empty Out/."""
    fixture = os.path.join(work, "fixture")
    shutil.rmtree(fixture, ignore_errors=True)
    rnd = random.Random(1)
    files = {
        "Tables/Items.txt": b"".join(b"item %d, weight %d\r\n" % (i, rnd.randrange(1000)) for i in range(800)),
        # LZSS-friendly runs, over several 32 KB blocks, with a short last block.
        "Data/Big.bin": bytes((i // 7 + (i >> 11) * 13) & 0xFF for i in range(5 * 0x8000 + 1234)),
        "Data/Noise.bin": bytes(rnd.randrange(256) for _ in range(70001)),   # stored blocks
        "Data/Empty.bin": b"",
    }
    for top in ("pack", "disk"):
        for name, data in files.items():
            path = os.path.join(fixture, top, *name.split("/"))
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, "wb") as f:
                f.write(data)
            os.utime(path, (1064966400, 1064966400))   # (fixed times: they are in the archive and the FQL file)
    os.makedirs(os.path.join(fixture, "Out"))
    r = subprocess.run([sys.executable, os.path.join(RW, "tools", "dta_pack.py"), os.path.join(fixture, "pack"),
                        os.path.join(fixture, "Test.dta"), "--key", TEST_KEY, "--workers", "1"],
                       capture_output=True, text=True, errors="replace")
    if r.returncode != 0:
        sys.exit("dta_pack.py failed:\n" + r.stdout + r.stderr)
    return fixture


def mods_pattern(k):
    """lz4.bin / lz4hc.bin of the mods fixture (test_mods.cpp's Pattern)."""
    size = 3 * 0x8000 + 777
    return bytes((i // 7 + (i >> 11) * k + (i // 251 if i % 251 == 0 else 0)) & 0xFF for i in range(size))


def make_mods_fixture(work):
    """test_mods' folder: the game's Game.dta, a loose file and a Mods folder (see test_mods.cpp)."""
    fixture = os.path.join(work, "mods_fixture")
    shutil.rmtree(fixture, ignore_errors=True)
    loose = "Loose/loose.txt"

    def pack(archive, key, files, *options):
        src = os.path.join(fixture, "src", os.path.splitext(os.path.basename(archive))[0])
        for name, data in files.items():
            path = os.path.join(src, *name.split("/"))
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, "wb") as f:
                f.write(data)
        os.makedirs(os.path.dirname(archive), exist_ok=True)
        r = subprocess.run([sys.executable, os.path.join(RW, "tools", "dta_pack.py"), src, archive, "--key", key,
                            "--workers", "1", *options], capture_output=True, text=True, errors="replace")
        if r.returncode != 0:
            sys.exit("dta_pack.py failed:\n" + r.stdout + r.stderr)

    mods = os.path.join(fixture, "Mods")
    pack(os.path.join(fixture, "Game.dta"), TEST_KEY, {"readme.txt": b"game", "game_only.txt": b"game only", loose: b"game"})
    pack(os.path.join(mods, "a_mod.dta"), "blank", {"readme.txt": b"mod a", "a.txt": b"a", "lz4.bin": mods_pattern(13)},
         "--compression", "lz4")
    pack(os.path.join(mods, "B_Mod.DTA"), "blank", {"readme.txt": b"mod b", "b.txt": b"b", loose: b"mod b",
                                                    "lz4hc.bin": mods_pattern(29)}, "--compression", "lz4hc")
    pack(os.path.join(mods, "Keyed.dta"), TEST_KEY, {"keyed.txt": b"k"})
    pack(os.path.join(mods, "Off.dta"), "blank", {"off.txt": b"off"})
    with open(os.path.join(mods, "NotAnArchive.dta"), "wb") as f:
        f.write(b"nope")
    os.makedirs(os.path.join(fixture, "Loose"))
    with open(os.path.join(fixture, *loose.split("/")), "wb") as f:
        f.write(b"disk")
    return fixture


def run_mods_test(cmd, env=None):
    """test_mods on a fresh fixture; True when it passed."""
    rc, text = run_test(cmd, env)
    print("test_mods:", "passed" if rc == 0 else "FAILED")
    if rc != 0:
        print(text)
    return rc == 0


def run_test(cmd, env=None):
    r = subprocess.run(cmd, capture_output=True, text=True, errors="replace", env=env)
    return r.returncode, r.stdout + r.stderr


def compare_logs(name, got, expected):
    diff = list(difflib.unified_diff(expected.splitlines(), got.splitlines(), "expected", name, lineterm="", n=1))
    for l in diff[:60]:
        print("  " + l)
    return not diff


def find_original():
    path = os.environ.get("RW_DATA_ORIGINAL")
    if path:
        return path if os.path.isfile(path) else None
    for d in os.environ.get("PATH", "").split(os.pathsep):
        cand = os.path.join(d, "rw_data.dll")
        if d and os.path.isfile(cand) and os.path.normcase(os.path.abspath(d)) != os.path.normcase(OUT):
            return cand
    return None


def tests_msvc(tc, dll):
    work = tc.work_dir(TARGET, "_test")
    os.makedirs(work, exist_ok=True)
    common = "/nologo /std:c++17 /EHsc /W3 /O2 /MT /D_CRT_SECURE_NO_WARNINGS"
    lines = ['cl %s /I"%s" /Fe"%s" /Fo"%s\\\\" "%s" || exit /b 1' % (common, os.path.join(RW, "src"), os.path.join(work, "test_ci_path.exe"),
                                                        work, os.path.join(TESTS, "test_ci_path.cpp")),
             'cl %s /I"%s" /Fe"%s" /Fo"%s\\\\" "%s" || exit /b 1' % (common, os.path.join(RW, "include"), os.path.join(work, "test_dta.exe"),
                                                        work, os.path.join(TESTS, "test_dta.cpp")),
             'cl %s /I"%s" /Fe"%s" /Fo"%s\\\\" "%s" || exit /b 1' % (common, os.path.join(RW, "include"), os.path.join(work, "test_mods.exe"),
                                                        work, os.path.join(TESTS, "test_mods.cpp"))]
    r = tc.run_bat(os.path.join(work, "tests.bat"), lines)
    if r.returncode != 0:
        print(r.stdout + r.stderr)
        return False
    rc, text = run_test([os.path.join(work, "test_ci_path.exe")])
    print(text.strip())
    ok = rc == 0
    rc, port_log = run_test([os.path.join(work, "test_dta.exe"), make_fixture(work), dll])
    ok &= rc == 0
    print("test_dta (port):", "passed" if rc == 0 else "FAILED")
    if rc != 0:
        print(port_log)
    original = find_original() if tc.arch == "x86" else None   # (the original is a 32-bit DLL)
    if original:
        rc, original_log = run_test([os.path.join(work, "test_dta.exe"), make_fixture(work), original])
        print("test_dta (original %s):" % original, "passed" if rc == 0 else "FAILED")
        same = compare_logs("port", port_log, original_log)
        print("test_dta: the port's log %s the original's" % ("equals" if same else "DIFFERS from"))
        ok &= same and rc == 0
    elif tc.arch == "x86":
        print("test_dta: the original rw_data.dll not found (RW_DATA_ORIGINAL or PATH): not compared with it")
    same = compare_logs("port", port_log, open(EXPECTED_LOG).read())
    print("test_dta: the log %s %s" % ("equals" if same else "DIFFERS from", os.path.relpath(EXPECTED_LOG, ROOT)))
    ok &= run_mods_test([os.path.join(work, "test_mods.exe"), make_mods_fixture(work), dll])
    return ok and same


def tests_gnu(tc):
    work = tc.work_dir(TARGET, "_test")
    os.makedirs(work, exist_ok=True)
    exe = ".exe" if os.name == "nt" else ""
    data = toolchain.data()["families"]["gnu"]
    base = [tc.cxx, "-std=c++17", "-O1", "-g", *tc.arch_flags(), *data["common"], "-Wall",
            *shlex.split(os.environ.get("CXXFLAGS", ""))]
    obj = tc.work_dir(TARGET)
    objects = [os.path.join(obj, os.path.splitext(os.path.basename(f))[0] + ".o") for f in toolchain.sources(TARGET)]
    builds = [
        [*base, "-I" + os.path.join(RW, "src"), os.path.join(TESTS, "test_ci_path.cpp"), "-o", os.path.join(work, "test_ci_path" + exe)],
        # rw_data's objects linked in, so the test calls them directly (no import declarations).
        [*base, "-DRW_DATA_API=", "-I" + os.path.join(RW, "include"), "-I" + os.path.join(RW, "src"), os.path.join(TESTS, "test_dta.cpp"), *objects,
         "-o", os.path.join(work, "test_dta" + exe), *gnu_link_flags()],
        [*base, "-DRW_DATA_API=", "-I" + os.path.join(RW, "include"), "-I" + os.path.join(RW, "src"), os.path.join(TESTS, "test_mods.cpp"), *objects,
         "-o", os.path.join(work, "test_mods" + exe), *gnu_link_flags()],
    ]
    for cmd in builds:
        rc, text = run_test(cmd)
        if rc != 0:
            print(text)
            return False
    env = dict(os.environ)
    if os.name == "nt":                     # (MinGW's runtime DLLs)
        env["PATH"] = os.path.dirname(shutil.which(tc.cxx)) + os.pathsep + env["PATH"]
    rc, text = run_test([os.path.join(work, "test_ci_path" + exe)], env)
    print(text.strip())
    ok = rc == 0
    rc, log = run_test([os.path.join(work, "test_dta" + exe), make_fixture(work)], env)
    print("test_dta (%s):" % tc.describe(), "passed" if rc == 0 else "FAILED")
    if rc != 0:
        print(log)
    same = compare_logs(tc.describe(), log, open(EXPECTED_LOG).read())
    print("test_dta: the log %s %s" % ("equals" if same else "DIFFERS from", os.path.relpath(EXPECTED_LOG, ROOT)))
    mods_ok = run_mods_test([os.path.join(work, "test_mods" + exe), make_mods_fixture(work)], env)
    return ok and rc == 0 and same and mods_ok


def main():
    ap = argparse.ArgumentParser()
    toolchain.add_options(ap)
    ap.add_argument("--test", action="store_true", help="build and run rw_data/tests after the library")
    args = ap.parse_args()
    tc = Toolchain.select(args.toolchain, args.arch)
    if not tc.is_reference:
        rc = build_other(tc.require())
        if rc == 0 and args.test:
            if tc.name != "msvc" and tc.family == "msvc":
                sys.exit("--test: clang-cl only compiles")
            rc = 0 if (tests_msvc(tc, os.path.join(RW, "build", "msvc_" + tc.arch, TARGET["outputs"]["binary"]))
                       if tc.family == "msvc" else tests_gnu(tc)) else 1
        return rc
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
    if r.returncode == 0 and args.test:
        return 0 if tests_msvc(REFERENCE.require(), dll) else 1
    return r.returncode


if __name__ == "__main__":
    sys.exit(main())
