"""Build the dedicated server, HD2DS_Port.exe, from the game's src/ with HD2_DEDICATED defined.

It uses _re/tools/build_game.py's compiler and linker flags. The differences:
- /DHD2_DEDICATED, and objects in %TEMP%\\hd2ds_game, so the client build's objects stay.
- The engine is LS3DRF.dll (ls3drf/, the engine without sound, input or video) instead of LS3DF.dll.
- The .cpp files in CLIENT_ONLY are not built. hd2ds_sabresquadron/src/*_ds.cpp stand in for them (stubs).
- The game's icon, but no title resource.

The sources, flags and libraries are the "dedicated_server" target of tools/build/targets.json (which inherits "game").

Usage: python hd2ds_sabresquadron/build.py [--all] [--link-only] [--compile-only] [--keep-client] [--copy DIR] [--unresolved FILE]
                                           [--toolchain T] [--arch A]
    --keep-client     builds the CLIENT_ONLY files too, and not the stubs (to count what the link needs without them).
    --unresolved FILE writes the unresolved symbols of a failed link to FILE, one per line.
    --compile-only    compiles, does not link.
    --toolchain, --arch  another compiler (see build_game.py), in %TEMP%\\hd2ds_game_<toolchain>_<arch>: MSVC x64 links against
                      ls3drf/build/msvc_x64 and rw_data/build/msvc_x64 (ls3drf/build.py --arch x64, build_rw_data.py --arch x64);
                      GCC and Clang against LS3DRF's and rw_data's shared libraries (ls3drf/build.py gcc, build_rw_data.py
                      --toolchain gcc, or LS3DRF_LIB and RW_DATA_LIB): HD2DS_Port off Windows; clang-cl only compiles.
"""
import argparse
import glob
import os
import re
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.path.dirname(HERE), "_re", "tools"))
from build_check import ROOT, SRC, collect                                   # noqa: E402
from build_game import COMMON, RELEASE, LINK, LAA, dll_lib, run_bat, compile_files, REFERENCE, links, libs_for, link_gnu, build_resources  # noqa: E402,F401
import toolchain                                                              # noqa: E402
from toolchain import Toolchain                                               # noqa: E402

TARGET = toolchain.target("dedicated_server")

# The game's .cpp files with no counterpart in HD2DS_SabreSquadron.exe: none of their client functions match a server function,
# and none pairs with a changed server function between the same matched neighbours (MEDIUM: only 6334 of the client's 11400
# functions are mapped to a src/ file, so a file is listed only when several of its functions are mapped). Human poses, stains,
# vehicle sounds / lamps / effects and the in-game interface.
# Built although listed by that measure: files whose other functions the server's code calls (human_pose_ik.cpp's pose math,
# input_controls.cpp's g_controls / WideToAnsi / render callback, speech_slots.cpp's LoadMaterialTables, vehicle_damage.cpp's
# Deform / ShowPartDamage: the server has them, without the lamps).
# (The list itself is the dedicated_server target's exclude_files in tools/build/targets.json.)
CLIENT_ONLY = [os.path.relpath(f, "src").replace("\\", "/") for f in TARGET["sources"]["exclude_files"]]

DEFINES = ["/D" + d for d in TARGET["late_defines"]]


def sources(keep_client):
    if keep_client:
        return collect([])
    return toolchain.sources(TARGET)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--all", action="store_true")
    ap.add_argument("--link-only", action="store_true")
    ap.add_argument("--keep-client", action="store_true")
    ap.add_argument("--copy")
    ap.add_argument("--unresolved")
    ap.add_argument("--stack", default=TARGET["outputs"]["stack"])
    ap.add_argument("--compile-only", action="store_true")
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
            if args.link_only:
                sys.exit("--link-only: clang-cl does not link")
            args.compile_only = True
    out = tc.work_dir(TARGET)
    os.makedirs(out, exist_ok=True)
    files = sources(args.keep_client)
    objname = lambda f: os.path.join(out, os.path.splitext(os.path.basename(f))[0] + tc.obj_ext())
    names = [objname(f) for f in files]
    if len(set(names)) != len(names):
        sys.exit("two sources share an object name")
    if not args.link_only:
        stale = [f for f in files if args.all or not os.path.exists(objname(f)) or os.path.getmtime(f) > os.path.getmtime(objname(f))]
        if stale:
            if not compile_files(tc, out, stale, tc.compile_flags(TARGET, "release"), objname):
                print("compile failed")
                return 1
    known = set(names)
    for stale_obj in glob.glob(os.path.join(out, "*" + tc.obj_ext())):
        if stale_obj not in known:
            os.remove(stale_obj)
    if args.compile_only:
        print("compiled (%s), not linked: %s" % (tc.describe(), out))
        return 0
    if tc.family == "gnu":
        return link_gnu(tc, out, sorted(known), TARGET, "release", args.copy, args.unresolved)
    exe = os.path.join(out, TARGET["outputs"]["binary"])
    rsp = os.path.join(out, "link.rsp")
    res = build_resources(out, title=False)
    with open(rsp, "w") as fh:
        fh.write("\n".join('"%s"' % o for o in sorted(known)) + "\n")
        if res:
            fh.write('"%s"\n' % res)
        fh.write("\n".join('"%s"' % l if "\\" in l else l for l in libs_for(tc, TARGET)) + "\n")
    r = tc.run_bat(os.path.join(out, "link.bat"), ['link %s %s /STACK:%s /OUT:"%s" /MAP:"%s" @"%s"' % (
        " ".join(tc.link_flags(TARGET)), LAA, args.stack, exe, exe[:-4] + ".map", rsp)])
    text = (r.stdout + r.stderr).splitlines()
    # (A C++ symbol is shown as "its declaration" (its decorated name); a C one as its decorated name.)
    unresolved = sorted({m.group(1) for l in text for m in [re.search(r'LNK20(?:19|01): unresolved external symbol ("[^"]*" \(\S+\)|\S+)', l)] if m})
    others = [l for l in text if "LNK" in l and "LNK4099" not in l and "LNK2019" not in l and "LNK2001" not in l]
    for l in others[:40]:
        print(l[:220])
    print("unresolved symbols", len(unresolved))
    if args.unresolved:
        with open(args.unresolved, "w") as fh:
            fh.write("\n".join(unresolved) + "\n")
    print("link return code", r.returncode, exe)
    if r.returncode:
        return 1
    if args.copy:
        shutil.copy2(exe, args.copy)
        shutil.copy2(exe[:-4] + ".pdb", args.copy)
        print("copied to", args.copy)
    return 0


if __name__ == "__main__":
    sys.exit(main())
