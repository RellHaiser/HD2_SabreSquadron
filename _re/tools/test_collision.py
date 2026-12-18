"""Tests the level collision loader's 64-bit path on the game's own files.

Usage: python test_collision.py [--game H:\\HD2_Unmodified] [--rw-data DLL]

C_CollisionWorld::Load reads a level's collision (missions\\<mission>\\tree.klz) in place in a 32-bit build and
through UnpackCollisionMesh (src/game/collision_file.cpp) in any other. This builds test_collision.cpp with MSVC
for x86 and x64, extracts every tree.klz of the game's archives with rw_data.dll (the x86 test), and writes each
mesh as text three times: the original's in-place mesh and UnpackCollisionMesh's in the x86 build, and
UnpackCollisionMesh's in the x64 build. The three texts must be the same.

Windows only (it needs the 32-bit rw_data.dll and the game's archives). The work goes to %TEMP%\\test_collision.
"""
import argparse
import os
import re
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "tools", "build"))
sys.path.insert(0, os.path.join(ROOT, "rw_data", "tools"))
from toolchain import Toolchain                     # noqa: E402
import dta_pack                                     # noqa: E402

# The archives that hold missions, in the game's search order.
ARCHIVES = ["PatchX01.dta", "SabreSquadron.dta", "Patch.dta", "Missions.dta"]


def archive_names(path):
    """The names of the files in a .dta archive (read from each file's header)."""
    entry = [k for k in dta_pack.GAME_KEYS if k[0].lower() == os.path.basename(path).lower()][0]
    key = dta_pack.make_key(entry[1], entry[2])
    names = []
    with open(path, "rb") as f:
        f.read(4)
        count, table_offset, table_size = struct.unpack("<III", dta_pack.xor_key(f.read(20), key)[:12])
        f.seek(table_offset)
        table = dta_pack.xor_key(f.read(table_size), key)
        for i in range(count):
            header_offset = struct.unpack("<I", table[i * 0x1C + 4:i * 0x1C + 8])[0]
            f.seek(header_offset)
            header = dta_pack.xor_key(f.read(0x20), key)
            length = struct.unpack("<H", header[0x1C:0x1E])[0] & 0x7FFF
            # (An ISD0 archive's headers give another length; the name is cut at its extension below.)
            names.append(dta_pack.xor_key(f.read(length), key).decode("latin-1"))
    return names


def collision_files(game):
    found = set()
    for archive in ARCHIVES:
        path = os.path.join(game, archive)
        if not os.path.exists(path):
            continue
        for name in archive_names(path):
            m = re.match(r"(?i)(missions\\[^\\]+\\tree\.klz)", name)
            if m:
                found.add(m.group(1).lower())
    return sorted(found)


def build(arch, work):
    tc = Toolchain.select("msvc", arch).require()
    exe = os.path.join(work, "test_collision_%s.exe" % arch)
    objs = os.path.join(work, "obj_%s" % arch)
    os.makedirs(objs, exist_ok=True)
    flags = '/nologo /std:c++17 /EHsc /W3 /O2 /MT /D_CRT_SECURE_NO_WARNINGS /I"%s"' % os.path.join(ROOT, "src")
    line = 'cl %s /Fe"%s" /Fo"%s\\\\" "%s" "%s" || exit /b 1' % (
        flags, exe, objs, os.path.join(HERE, "test_collision.cpp"), os.path.join(ROOT, "src", "game", "collision_file.cpp"))
    r = tc.run_bat(os.path.join(work, "build_%s.bat" % arch), [line])
    if r.returncode != 0:
        print(r.stdout + r.stderr)
        sys.exit("test_collision: the %s build failed" % arch)
    return exe


def run(cmd):
    r = subprocess.run(cmd, capture_output=True, text=True, errors="replace")
    return r.returncode, (r.stdout + r.stderr).strip()


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--game", default=r"H:\HD2_Unmodified", help="the game's folder (its .dta archives)")
    parser.add_argument("--rw-data", help="the 32-bit rw_data.dll to read them with (default: the game's)")
    args = parser.parse_args()
    dll = args.rw_data or os.path.join(args.game, "rw_data.dll")

    work = os.path.join(tempfile.gettempdir(), "test_collision")
    klz = os.path.join(work, "klz")
    dumps = os.path.join(work, "dumps")
    os.makedirs(klz, exist_ok=True)
    os.makedirs(dumps, exist_ok=True)

    names = collision_files(args.game)
    if not names:
        sys.exit("test_collision: no tree.klz found in %s" % args.game)
    names_file = os.path.join(work, "names.txt")
    with open(names_file, "w") as f:
        f.write("\n".join(names) + "\n")
    x86 = build("x86", work)
    x64 = build("x64", work)
    rc, text = run([x86, "extract", dll, args.game, names_file, klz])
    print(text)
    if rc != 0:
        sys.exit("test_collision: extracting failed")

    failed = skipped = 0
    for name in names:
        mission = name.split("\\")[1]
        path = os.path.join(klz, mission + ".klz")
        if os.path.getsize(path) < 0x18:
            # (Normandy3_MP_Zone's in Missions.dta is 16 bytes: the game cannot load it either.)
            print("%s: skipped, %d bytes (shorter than the file's header)" % (mission, os.path.getsize(path)))
            skipped += 1
            continue
        texts = []
        for label, cmd in (("x86 in place", [x86, "dump", path, None, "reference"]),
                           ("x86 unpacked", [x86, "dump", path, None]),
                           ("x64 unpacked", [x64, "dump", path, None])):
            out = os.path.join(dumps, "%s_%s.txt" % (mission, label.replace(" ", "_")))
            cmd[3] = out
            rc, text = run(cmd)
            if rc != 0:
                print("%s %s: %s" % (mission, label, text))
                texts.append(None)
                continue
            with open(out, "rb") as f:
                texts.append(f.read())
        same = texts[0] is not None and texts[0] == texts[1] == texts[2]
        if not same:
            failed += 1
            print("%s: DIFFERS (%s)" % (mission, ", ".join(
                label for label, t in zip(("x86 unpacked", "x64 unpacked"), texts[1:]) if t != texts[0])))
        # Entries the original leaves mid-record or unrelocated (the unpacker makes those null or keeps the value).
        elif texts[0] is not None and re.search(rb" [A-Z]\d+\+\d+| raw:", texts[0]):
            print("%s: note: entries that point inside a record or keep their file value" % mission)
    print("test_collision: %d files (%d skipped), %s" % (len(names), skipped,
          "all three meshes the same" if not failed else "%d differ" % failed))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
