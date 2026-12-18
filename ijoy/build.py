"""Builds IJoy.dll (x86) with MSVC.

Usage: python build.py [dll] [compare] [--debug]   (default: dll)
Output: build/IJoy.dll (+ .lib, .pdb), build/compare.exe

Only MSVC: the interfaces are MSVC vtables (one virtual-destructor slot); a g++ build would put
two destructor slots there and not be a drop-in replacement. For the same reason there is no --arch: IJoy
is x86 only until the game's 64-bit build needs it. The sources and flags are the "ijoy" and "ijoy_compare"
targets of tools/build/targets.json.
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.path.dirname(ROOT), "tools", "build"))
import toolchain                                                              # noqa: E402

DLL = toolchain.target("ijoy")
COMPARE = toolchain.target("ijoy_compare")
REFERENCE = toolchain.Toolchain("msvc", "x86")
SOURCES = toolchain.sources(DLL)
# Objects, PDB and import libraries go to %TEMP%: a cloud-synced project folder (Google Drive here)
# locks freshly written files while it uploads them, which breaks cl/link.
WORK = os.path.join(tempfile.gettempdir(), "ijoy_build")


def find_vcvars():
    return toolchain.find_vcvars("x86")


def find_dlltool():
    for name in ("i686-w64-mingw32-dlltool", "dlltool"):
        path = shutil.which(name)
        if path:
            return path
    path = r"C:\nim-2.2.6\dist\mingw32\bin\dlltool.exe"
    return path if os.path.exists(path) else None


def dinput_import_lib():
    """DINPUT.dll's import library (DirectInputCreateEx): not in today's Windows SDK."""
    dlltool = find_dlltool()
    if not dlltool:
        print("dinput.lib: MinGW dlltool not found")
        return None
    os.makedirs(WORK, exist_ok=True)
    lib = os.path.join(WORK, "dinput.lib")
    r = subprocess.run([dlltool, "--kill-at", "-m", "i386", "-d", os.path.join(ROOT, "lib", "dinput.def"),
                        "-l", lib], capture_output=True, text=True)
    if r.returncode != 0:
        print((r.stdout + r.stderr).strip())
        return None
    return lib


def run_cl(vcvars, args):
    r = subprocess.run(f'"{vcvars}" >nul 2>nul && cl {args}', shell=True, capture_output=True, text=True)
    lines = [l for l in (r.stdout + r.stderr).splitlines()
             if l.strip() and not re.match(r"^\w+\.cpp$", l.strip()) and "Creating library" not in l
             and l.strip() != "Generating Code..."]
    if lines:
        print("\n".join(lines))
    return r.returncode == 0


def build_dll(vcvars, debug):
    dinput = dinput_import_lib()
    if not dinput:
        return False
    work = REFERENCE.work_dir(DLL)
    os.makedirs(work, exist_ok=True)
    dll = os.path.join(work, "IJoy.dll")
    flags = REFERENCE.compile_flags(DLL, "debug" if debug else "release") + [f'/Fo"{work}\\\\"', f'/Fd"{work}\\\\"', f'/Fe"{dll}"']
    srcs = " ".join(f'"{s}"' for s in SOURCES)
    link = "/link %s %s" % (" ".join(REFERENCE.link_flags(DLL)), " ".join([f'"{dinput}"'] + DLL["msvc"]["libs"]))
    ok = run_cl(vcvars, f'{" ".join(flags)} {srcs} {link}')
    if ok:
        out = os.path.join(ROOT, "build")
        os.makedirs(out, exist_ok=True)
        for name in ("IJoy.dll", "IJoy.lib", "IJoy.pdb"):
            shutil.copyfile(os.path.join(work, name), os.path.join(out, name))
    print("dll:", "ok" if ok else "FAILED")
    return ok


def build_compare(vcvars):
    """tests/compare.cpp: the differential test against the original DLL."""
    work = REFERENCE.work_dir(COMPARE)
    os.makedirs(work, exist_ok=True)
    exe = os.path.join(work, "compare.exe")
    srcs = " ".join(f'"{s}"' for s in toolchain.sources(COMPARE))
    args = (f'{" ".join(REFERENCE.compile_flags(COMPARE))} '
            f'{srcs} /Fo"{work}\\\\" /Fe"{exe}" /link {" ".join(COMPARE["msvc"]["libs"])}')
    ok = run_cl(vcvars, args)
    if ok:
        shutil.copyfile(exe, os.path.join(ROOT, "build", "compare.exe"))
    print("compare:", "ok" if ok else "FAILED")
    return ok


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    debug = "--debug" in sys.argv
    targets = args or ["dll"]
    vcvars = find_vcvars()
    if not vcvars:
        print("Visual Studio with the C++ x86 tools not found")
        sys.exit(1)
    ok = True
    if "dll" in targets:
        ok &= build_dll(vcvars, debug)
    if "compare" in targets:
        ok &= build_compare(vcvars)
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
