"""The game's mirror of the engine's interfaces (src/ls3d/i3d.h, igraph.h) against the engines' own virtual tables, as
GCC and Clang build them (the Itanium C++ ABI: Linux, macOS, FreeBSD, and MinGW's POSIX-mode check build).

The game calls the engine through virtual tables it declares itself: each slot in the original's order, the unknown ones
as I3D_SLOT placeholders, so that with MSVC slot n of the mirror is slot n of the engine. The Itanium ABI lays some
tables out otherwise: a virtual destructor takes two slots there (complete and deleting) where MSVC's takes one, and
MSVC gathers a class's overloads of one name together. So the check: for each slot n of a mirror's table in MSVC's
layout, where that slot is in the mirror's Itanium table must be where the engine's function at MSVC slot n is in the
engine's Itanium table.

The tables come from MSVC's class layout report (/d1reportAllClassLayout, x64) and Clang's (-fdump-vtable-layouts, for
x86-64 MinGW, the Itanium ABI): Clang dumps a table it emits, so its probe derives a class from each one, with a key
function defined in the probe. Each engine is compared with the build that uses it: LS3DF with the client's mirror,
LS3DRF with the dedicated server's (HD2_DEDICATED).

Usage: python _re/tools/engine_vtables.py [--clang PATH] [--show CLASS]
    exit 1 on a difference. --show prints the four tables of one mirror class.
Needs Visual Studio (x64), Clang (%CLANG%, PATH or LLVM's install) and MinGW-w64's headers (its g++ on PATH, or
%MINGW% = its bin folder).
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from engine_layout import CLIENT_ONLY, DEPS, ENGINE_NAMES, ROOT, engine_flags, toolchain   # noqa: E402

TARGET = "--target=x86_64-w64-windows-gnu"
CLANG_PATHS = [r"C:\Program Files\LLVM\bin\clang++.exe"]
MINGW_PATHS = [r"C:\nim-2.2.8_64\dist\mingw64\bin", r"C:\msys64\mingw64\bin"]
WORK = os.path.join(tempfile.gettempdir(), "engine_vtables")
DTOR = "{dtor}"
# The mirror's sound classes are named the other way round from the engine's: the game's ISND_source (the player:
# SetSound, Play, SetVolume) is LS3DF's ISND_sound, the game's ISND_sound (a file: Open) LS3DF's ISND_source.
TABLE_NAMES = dict(ENGINE_NAMES, ISND_source="ISND_sound", ISND_sound="ISND_source")
# Known differences: reported, not failed.
KNOWN = {
    # (The pelvis's debug drawing, human_weapon_pose.cpp, calls UnknownA8 only while g_poseDebugJoints is set, and
    # nothing sets it; the port's LS3DF joint ends at Load, 0x70.)
    "I3D_joint": "the mirror's slots past the engine's end (UnknownA8, 0xA8) are only called behind g_poseDebugJoints",
}


def find_clang(arg):
    for cand in (arg, os.environ.get("CLANG"), shutil.which("clang++"), *CLANG_PATHS):
        if cand and os.path.exists(cand):
            return cand
    sys.exit("Clang not found (--clang, %CLANG% or LLVM's install)")


def env_with_mingw():
    """The environment with a MinGW-w64 bin folder on PATH: Clang finds the headers beside its g++."""
    env = dict(os.environ)
    for cand in (os.environ.get("MINGW"), *MINGW_PATHS):
        if cand and os.path.exists(os.path.join(cand, "g++.exe")):
            env["PATH"] = cand + os.pathsep + env["PATH"]
            return env
    if shutil.which("x86_64-w64-mingw32-g++") or shutil.which("g++"):
        return env
    sys.exit("MinGW-w64 not found (%MINGW%: its bin folder)")


def bare(name):
    """A table entry's function name without its class and parameters; a destructor is DTOR."""
    name = name.split("(")[0].split("::")[-1].strip()
    return DTOR if name.startswith("~") or name == DTOR else name


def itanium_tables(clang, env, flags, includes, classes, name):
    """{class: [entry, ...]}: each class's primary table in the Itanium ABI, its functions only, a destructor's two
    slots as DTOR twice."""
    os.makedirs(WORK, exist_ok=True)
    cpp = os.path.join(WORK, name + ".cpp")
    with open(cpp, "w") as f:
        f.write("".join('#include "%s"\n' % h for h in includes))
        for cls in classes:
            # (A key function defined here: the probe's table is emitted, whatever constructors the class has.)
            f.write("struct Probe_%s : %s { virtual void ProbeKey(); };\nvoid Probe_%s::ProbeKey() {}\n" % ((cls,) * 3))
    r = subprocess.run([clang, TARGET, "-std=c++17", "-fms-extensions", "-w", "-DLS3D_FORCE_POSIX", *flags, "-c",
                        "-o", os.devnull, "-Xclang", "-fdump-vtable-layouts", cpp],
                       capture_output=True, text=True, errors="replace", env=env)
    if r.returncode:
        errors = [l for l in (r.stdout + r.stderr).splitlines() if "error" in l]
        sys.exit("%s (Clang): the probe does not compile:\n%s" % (name, "\n".join(errors[:20])))
    tables, current = {}, None
    for line in r.stdout.splitlines():
        m = re.match(r"^Vtable for '([\w:]+)' \(\d+ entries\)\.", line)
        if m:
            # (The probe's table: the class's own, then ProbeKey.)
            current = None
            if m.group(1).startswith("Probe_"):
                current = tables[m.group(1)[6:]] = []
            continue
        if current is None:
            continue
        if not line.strip():
            current = None
            continue
        m = re.match(r"^\s+\d+ \| (.*)$", line)
        if not m:
            continue
        entry = m.group(1)
        if entry.startswith("offset_to_top"):
            if current:
                current = None          # (a secondary table: only the primary one is compared)
            continue
        if entry.endswith("RTTI") or entry.startswith(("vcall_offset", "vbase_offset")):
            continue
        if "::ProbeKey()" not in entry:
            current.append(bare(entry))
    return tables


def msvc_tables(flags, includes, name):
    """{class: [entry, ...]}: each class's primary table as MSVC x64 lays it out, a destructor as one DTOR."""
    tc = toolchain.Toolchain("msvc", "x64")
    tc.require()
    os.makedirs(WORK, exist_ok=True)
    cpp = os.path.join(WORK, name + "_msvc.cpp")
    open(cpp, "w").write("".join('#include "%s"\n' % h for h in includes))
    r = tc.run_bat(os.path.join(WORK, name + "_msvc.bat"), [
        'cd /d "%s" && cl /nologo /c /std:c++17 /EHsc /permissive- /D_CRT_SECURE_NO_WARNINGS /DWIN32_LEAN_AND_MEAN '
        '/DNOMINMAX %s /d1reportAllClassLayout /Fonul "%s"' % (WORK, " ".join('"%s"' % f for f in flags), cpp)])
    out = r.stdout + r.stderr
    if r.returncode:
        sys.exit("%s (MSVC): the probe does not compile:\n%s" % (name, "\n".join(
            l for l in out.splitlines() if ": error" in l)[:3000]))
    tables, current = {}, None
    for line in out.splitlines():
        # (A class with more than one base with a table has one table per base: the first listed, at offset 0, is the
        # primary one.)
        m = re.match(r"^(\w+)::\$vftable@(?:\w+@)?:$", line)
        if m:
            current = None if m.group(1) in tables else tables.setdefault(m.group(1), [])
            continue
        if current is None:
            continue
        m = re.match(r"^\s*(\d+)\t\| &(\S+)", line)
        if m:
            current.append(bare(m.group(2)))
        elif not line.strip():
            current = None
    return tables


def itanium_slot(msvc, itanium, n):
    """Where MSVC slot n's function is in the Itanium table, or None when the name is overloaded (not matched)."""
    name = msvc[n]
    if name == DTOR:
        return itanium.index(DTOR) if DTOR in itanium else None
    if msvc.count(name) != 1 or itanium.count(name) != 1:
        return None
    return itanium.index(name)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--clang")
    ap.add_argument("--show")
    args = ap.parse_args()
    clang, env = find_clang(args.clang), env_with_mingw()

    mirror_headers = ["ls3d/i3d.h", "ls3d/igraph.h"]
    problems, unmatched = [], []
    for build, engine, extra in (("client", "ls3df", []), ("ds", "ls3drf", ["HD2_DEDICATED"])):
        mflags = [os.path.join(ROOT, "src")]
        mirror_msvc = msvc_tables(["/I" + mflags[0]] + ["/D" + d for d in extra], mirror_headers, "mirror_" + build)
        mirror_it = itanium_tables(clang, env, ["-I" + mflags[0]] + ["-D" + d for d in extra], mirror_headers,
                                   sorted(mirror_msvc), "mirror_" + build)

        esrc = os.path.join(ROOT, engine, "src")
        eheaders = ["i3d/" + h for h in sorted(os.listdir(os.path.join(esrc, "i3d"))) if h.endswith(".h")]
        for h in ("igraph/itexture.h", "igraph/igraph.h", "isnd/isnd.h"):
            if os.path.exists(os.path.join(esrc, h)):
                eheaders.append(h)
        engine_msvc = msvc_tables(engine_flags(engine), eheaders, engine)
        wanted = sorted({TABLE_NAMES.get(c, c) for c in mirror_msvc} & set(engine_msvc))
        if engine == "ls3drf":
            wanted = [c for c in wanted if c not in CLIENT_ONLY]
        # (-Dfinal=: the probe derives from every class, a final one too; the layout is the same.)
        eflags = ["-DLS3D_API=", "-Dfinal=", "-I" + esrc, "-I" + os.path.join(ROOT, engine, "include")]
        if engine == "ls3df":
            for dep, var in (("sdl3", "SDL3_DIR"), ("openal-soft", "OPENAL_DIR"), ("ffmpeg", "FFMPEG_DIR")):
                eflags.append("-I" + os.path.join(os.environ.get(var) or os.path.join(DEPS, dep + "-x64"), "include"))
        engine_it = itanium_tables(clang, env, eflags, eheaders, wanted, engine)

        compared = 0
        for cls in sorted(mirror_msvc):
            ecls = TABLE_NAMES.get(cls, cls)
            if ecls not in engine_it or cls not in mirror_it:
                continue
            mm, mi, em, ei = mirror_msvc[cls], mirror_it[cls], engine_msvc[ecls], engine_it[ecls]
            if args.show == cls:
                for n in range(max(len(mm), len(em))):
                    print("%s %3d  %-28s %-28s -> it %s / %s" % (
                        build, n, mm[n] if n < len(mm) else "", em[n] if n < len(em) else "",
                        itanium_slot(mm, mi, n) if n < len(mm) else "", itanium_slot(em, ei, n) if n < len(em) else ""))
            compared += 1
            if len(mm) > len(em) and cls in KNOWN:
                unmatched.append("%s: %s: %d slots, the engine's %d: known: %s" % (build, cls, len(mm), len(em),
                                                                                  KNOWN[cls]))
            elif len(mm) > len(em):
                problems.append("%s: %s: the mirror has %d slots, the engine's %s %d" % (build, cls, len(mm), ecls,
                                                                                        len(em)))
            for n in range(min(len(mm), len(em))):
                i, k = itanium_slot(mm, mi, n), itanium_slot(em, ei, n)
                if i is None or k is None:
                    unmatched.append("%s: %s MSVC slot %d (%s / %s): overloaded, not matched" % (build, cls, n, mm[n],
                                                                                                em[n]))
                    continue
                if i != k:
                    problems.append("%s: %s MSVC slot %d (x64 0x%X, the engine's %s::%s): the mirror's %s is Itanium "
                                    "slot %d, the engine's %d" % (build, cls, n, n * 8, ecls, em[n], mm[n], i, k))
        print("%s: %d tables compared with %s's" % (build, compared, engine))
    for line in unmatched + problems:
        print(line)
    print("%d differences" % len(problems) if problems else "the mirror's tables match the engines' in both ABIs")
    sys.exit(1 if problems else 0)


if __name__ == "__main__":
    main()
