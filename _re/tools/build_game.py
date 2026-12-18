"""Build the game for running: every .cpp of the hand port with x87 floats and symbols, linked to an executable with a PDB and a map.

Unlike build_check.py (default SSE2, only diagnostics) this is the build that is run. Objects and outputs are in %TEMP%\\hd2_game[_checked]
(G: is synced; see the Google Drive build locks). Only sources newer than their object, or all after a header change (--all), are compiled.
The sources, flags and libraries are the "game" target of tools/build/targets.json; tools/build/toolchain.py runs the compiler.

Usage: python build_game.py [--checked] [--coverage] [--asan] [--all] [--link-only] [--compile-only] [--no-laa] [--copy DIR] [--toolchain T] [--arch A]
    --no-laa    links without large address awareness (2 GB, as the original).
    --checked   /Od /MTd /RTC1: slower, finds more (a call with the wrong arguments shows as a stack check, memory is filled, the heap is checked).
    --asan      MSVC's AddressSanitizer (/fsanitize=address): a write past an allocation stops there, with both stacks.
                Its own folder (%TEMP%\\hd2_game_asan); run it with clang_rt.asan_dynamic-<arch>.dll on the PATH (MSVC's bin
                folder) and ASAN_OPTIONS=windows_hook_rtl_allocators=true to see the engine's allocations too.
    --coverage  function-entry coverage: every source with /Gh, linked with _re/coverage/penter.cpp (built without it), which
                records each function entered in HD2_Port.cov beside the exe (_re/tools/client_coverage.py reads it). Its own
                folder (%TEMP%\\hd2_game_cov[_checked]); the code is the same build's but for the _penter call in each prologue.
    --copy DIR  copies the exe and the PDB to DIR when the link worked.
    --compile-only  compiles, does not link.
    --toolchain msvc|clang-cl|gcc|clang|apple-clang, --arch x86|x64|arm64: another compiler, in a folder of its own
                (%TEMP%\\hd2_game_<toolchain>_<arch>). MSVC x86 (the default) is the reference; MSVC x64 links against
                ls3df/build/msvc_x64 and rw_data/build/msvc_x64 (ls3df/build.py --arch x64, build_rw_data.py --arch x64);
                GCC and Clang link against the engine's and rw_data's shared libraries from their own gnu builds
                (ls3df/build.py gcc, build_rw_data.py --toolchain gcc; targets.json's gnu_lib, or LS3DF_LIB and
                RW_DATA_LIB): HD2_Port off Windows; with MinGW, HD2_Port.exe built with CXXFLAGS=-DLS3D_FORCE_POSIX
                (the POSIX code run on Windows, beside the copies of SDL3, OpenAL Soft and FFmpeg under their Linux
                names that LS3DF loads). clang-cl only compiles.
"""
import argparse
import glob
import os
import re
import shutil
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from build_check import VCVARS, ROOT, SRC, collect                            # noqa: E402,F401
import toolchain                                                              # noqa: E402  (build_check put tools/build on the path)
from toolchain import Toolchain                                               # noqa: E402

UP = os.path.dirname(ROOT)
TARGET = toolchain.target("game")
REFERENCE = Toolchain("msvc", "x86")
REFERENCE.vcvars = VCVARS


def dll_lib(subtree, sibling, name):
    """The import library of a DLL built in this repository (ls3df/build.py, build_rw_data.py), else in a sibling clone of its repository."""
    for base in (os.path.join(ROOT, subtree), os.path.join(UP, sibling)):
        lib = os.path.join(base, "build", "msvc", name)
        if os.path.exists(lib):
            return lib
    return os.path.join(ROOT, subtree, "build", "msvc", name)


LIBS = [toolchain.import_lib(d) for d in TARGET["deps"]] + TARGET["msvc"]["libs"]


def libs_for(tc, target=TARGET):
    """The libraries `tc` links `target` with: the dependencies' import libraries for its arch, then the system's."""
    return [toolchain.import_lib(d, arch=tc.arch) for d in target["deps"]] + target["msvc"]["libs"]
COMMON = REFERENCE.compile_flags(TARGET)
RELEASE = TARGET["msvc"]["configs"]["release"]["config"]
CHECKED = TARGET["msvc"]["configs"]["checked"]["config"]     # (The checked iterators change sizes, which the layout assertions see.)
LINK = REFERENCE.link_flags(TARGET)
# Large address aware (up to 4 GB on 64-bit Windows; the original is not): the same flag as the community LAA patchers set on the exe.
# --no-laa links without it, the original's 2 GB, to tell a crash from it apart.
LAA = TARGET["msvc"]["link_laa"]
NO_LAA = TARGET["msvc"]["link_no_laa"]


def is_large_address_aware(exe):
    """IMAGE_FILE_LARGE_ADDRESS_AWARE (0x20) in the PE file header's Characteristics."""
    with open(exe, "rb") as fh:
        data = fh.read(4096)
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    return bool(struct.unpack_from("<H", data, pe + 4 + 18)[0] & 0x20)


# The exe's title (string 3, SetWindowTitle) and icon. The icon is the game's: taken from the installed copy at build time, never kept in the repository.
ICON_SOURCE = r"H:\HD2_Unmodified\HD2_SabreSquadron.exe"
TITLE = "HIDDEN & DANGEROUS II"


def extract_icon(exe, out):
    """Icon 1 of the (packed) original, whose .rsrc still holds the icon and its group, as an .ico. False if there is none to read."""
    if not os.path.exists(exe):
        return False
    d = open(exe, "rb").read()
    pe = struct.unpack_from("<I", d, 0x3c)[0]
    count = struct.unpack_from("<H", d, pe + 6)[0]
    size = struct.unpack_from("<H", d, pe + 20)[0]
    va = raw = None
    for i in range(count):
        sec = pe + 24 + size + 40 * i
        if d[sec:sec + 8].rstrip(b"\0") == b".rsrc":
            va, _, raw = struct.unpack_from("<III", d, sec + 12)
    if va is None:
        return False

    def entries(off):
        named, ids = struct.unpack_from("<HH", d, raw + off + 12)
        return [struct.unpack_from("<II", d, raw + off + 16 + 8 * i) for i in range(named + ids)]

    def leaf(kind):
        for typ, t in entries(0):
            if typ == kind:
                for _, b in entries(t & 0x7fffffff):
                    for _, l in entries(b & 0x7fffffff):
                        rva, n = struct.unpack_from("<II", d, raw + l)
                        return d[raw + rva - va:raw + rva - va + n]
        return None

    image, group = leaf(3), leaf(14)
    if not image or not group or len(group) != 20:
        return False
    # (One image: the group's 14-byte entry ends with its id; the file's ends with its offset.)
    with open(out, "wb") as fh:
        fh.write(group[:6] + group[6:18] + struct.pack("<I", 22) + image)
    return True


def build_resources(out):
    """The .res: the title, and the game's icon when there is an installed copy to take it from (the CI has none:
    its exe has the title only). None if rc failed (the exe then has neither, and still works)."""
    ico = os.path.join(out, "hd2.ico")
    icon = extract_icon(ICON_SOURCE, ico)
    if not icon:
        print("no icon from", ICON_SOURCE, ": the exe has the title only")
    rc = os.path.join(out, "hd2.rc")
    with open(rc, "w") as fh:
        if icon:
            fh.write('1 ICON "%s"\n' % ico.replace("\\", "\\\\"))
        fh.write('STRINGTABLE\nBEGIN\n    3 "%s"\nEND\n' % TITLE)
    res = os.path.join(out, "hd2.res")
    r = run_bat(os.path.join(out, "rc.bat"), ['rc /nologo /fo "%s" "%s"' % (res, rc)])
    if r.returncode:
        print("rc failed:", (r.stdout + r.stderr)[-300:])
        return None
    return res


def run_bat(path, lines):
    """A batch file that calls vcvars32 first (the reference toolchain's), run."""
    return REFERENCE.run_bat(path, lines)


def links(tc):
    """Whether `tc` links the game: MSVC, x86 (the reference) and x64 (only the portable backends: LS3DF's and
    rw_data's x64 DLLs, from ls3df/build.py --arch x64 and build_rw_data.py --arch x64), and the gnu family
    (link_gnu). Not clang-cl."""
    return tc.name == "msvc" or tc.family == "gnu"


def link_gnu(tc, out, objs, target, config="release", copy=None, unresolved=None):
    """The gnu family's link of `target` (the game or the server) from `objs` into `out`; 0 when it worked.
    `unresolved`: a file for the undefined symbols, one per line."""
    missing = tc.missing_gnu_libs(target)
    for name, path, build in missing:
        print("%s: %s not found (%s)" % (name, path, build))
    if missing:
        return 1
    exe = os.path.join(out, tc.binary_name(target))
    r = tc.link_gnu(exe, objs, target, config)
    text = [l for l in (r.stdout + r.stderr).splitlines() if l.strip()]
    undefined = sorted({m.group(1) for l in text for m in [re.search(r"undefined reference to [`'](.+?)'", l)] if m})
    for l in [l for l in text if "undefined reference" not in l][:40]:
        print(l.replace(out + os.sep, "")[:220])
    for name in undefined[:20]:
        print("undefined:", name)
    print("unresolved symbols", len(undefined))
    if unresolved:
        with open(unresolved, "w") as fh:
            fh.write("\n".join(undefined) + "\n")
    print("link return code", r.returncode, exe)
    if r.returncode:
        return 1
    if copy:
        shutil.copy2(exe, copy)
        print("copied to", copy)
    return 0


def report(tc, r_or_lines, count):
    """Prints the compiler's errors and warnings; returns how many."""
    text = (r_or_lines.stdout + r_or_lines.stderr).splitlines() if hasattr(r_or_lines, "stdout") else r_or_lines
    lines = [l for l in text if ": error" in l or "fatal error" in l or ": warning" in l]
    # (The errors first: a toolchain's many warnings can push them past the 60 shown.)
    shown = [l for l in lines if "error" in l.split(": warning")[0]] + [l for l in lines if ": warning" in l]
    for l in shown[:60]:
        print(l.replace(ROOT + "\\", "").replace(ROOT + "/", ""))
    print("%d compiled, %d messages" % (count, len(lines)))
    return len(lines)


def compile_files(tc, out, files, flags, objname):
    """Compiles `files` into `out`; True when it worked."""
    if tc.family == "msvc":
        r = tc.compile_rsp(out, files, flags)
        report(tc, r, len(files))
        return r.returncode == 0
    failed, lines = tc.compile_gnu(out, files, flags, objname)
    report(tc, lines, len(files))
    if failed:
        print("%d of %d files failed (%s)" % (failed, len(files), tc.describe()))
    return failed == 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--checked", action="store_true")
    ap.add_argument("--all", action="store_true")
    ap.add_argument("--link-only", action="store_true")
    ap.add_argument("--compile-only", action="store_true")
    ap.add_argument("--copy")
    ap.add_argument("--stack", default=TARGET["outputs"]["stack"])
    ap.add_argument("--no-laa", action="store_true")
    ap.add_argument("--coverage", action="store_true")
    ap.add_argument("--asan", action="store_true")
    toolchain.add_options(ap)
    args = ap.parse_args()

    tc = Toolchain.select(args.toolchain, args.arch)
    if tc.is_reference:
        tc = REFERENCE
        if not tc.vcvars:
            sys.exit("Visual Studio with the C++ x86 tools not found")
    else:
        tc.require()
        if not links(tc):
            if not args.compile_only:
                print("%s: compile only (clang-cl does not link)" % tc.describe())
                args.compile_only = True
            if args.link_only:
                sys.exit("--link-only: clang-cl does not link")
    config = "checked" if args.checked else "release"
    if args.asan and tc.family != "msvc":
        sys.exit("--asan: MSVC only")
    out = tc.work_dir(TARGET, ("_cov" if args.coverage else "") + ("_asan" if args.asan else "") +
                      ("_checked" if args.checked else ""))
    os.makedirs(out, exist_ok=True)
    files = collect([])
    objname = lambda f: os.path.join(out, os.path.splitext(os.path.basename(f))[0] + tc.obj_ext())
    penter = os.path.join(ROOT, *TARGET["options"]["coverage"]["extra_sources"][0].split("/"))
    if args.coverage and not args.link_only:
        flags = tc.compile_flags(TARGET, config)
        if tc.family == "msvc":
            r = tc.run_bat(os.path.join(out, "penter.bat"), ['%s %s /Fo"%s" "%s"' % (tc.cl, " ".join(flags), objname(penter), penter)])
            ok, text = r.returncode == 0, (r.stdout + r.stderr)[-3000:]
        else:
            failed, lines = tc.compile_gnu(out, [penter], flags, objname)
            ok, text = not failed, "\n".join(lines)[-3000:]
        if not ok:
            print(text)
            print("compile failed (penter.cpp)")
            return 1
    if not args.link_only:
        stale = [f for f in files if args.all or not os.path.exists(objname(f)) or os.path.getmtime(f) > os.path.getmtime(objname(f))]
        if stale:
            flags = tc.compile_flags(TARGET, config, ["coverage"] if args.coverage else []) + (
                ["/fsanitize=address"] if args.asan else [])
            if not compile_files(tc, out, stale, flags, objname):
                print("compile failed")
                return 1
    known = {objname(f) for f in files + ([penter] if args.coverage else [])}
    for stale_obj in glob.glob(os.path.join(out, "*" + tc.obj_ext())):
        if stale_obj not in known:
            os.remove(stale_obj)
    if args.compile_only:
        print("compiled (%s), not linked: %s" % (tc.describe(), out))
        return 0
    if tc.family == "gnu":
        return link_gnu(tc, out, sorted(known), TARGET, config, args.copy)
    exe = os.path.join(out, TARGET["outputs"]["binary"])
    rsp = os.path.join(out, "link.rsp")
    res = build_resources(out)
    with open(rsp, "w") as fh:
        fh.write("\n".join('"%s"' % o for o in sorted(known)) + "\n")
        if res:
            fh.write('"%s"\n' % res)
        fh.write("\n".join('"%s"' % l if "\\" in l else l for l in libs_for(tc)) + "\n")
    r = tc.run_bat(os.path.join(out, "link.bat"), ['link %s %s /STACK:%s /OUT:"%s" /MAP:"%s" @"%s"' % (" ".join(tc.link_flags(TARGET)), NO_LAA if args.no_laa else LAA, args.stack, exe, exe[:-4] + ".map", rsp)])
    for l in (r.stdout + r.stderr).splitlines():
        if "LNK" in l and "LNK4099" not in l:
            print(l[:220])
    print("link return code", r.returncode, exe)
    if r.returncode:
        return 1
    print("large address aware:", "yes" if is_large_address_aware(exe) else "no")
    if args.copy:
        shutil.copy2(exe, args.copy)
        shutil.copy2(exe[:-4] + ".pdb", args.copy)
        print("copied to", args.copy)
    return 0


if __name__ == "__main__":
    sys.exit(main())
