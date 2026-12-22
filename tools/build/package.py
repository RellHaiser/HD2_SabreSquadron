"""Gathers a build of the game into one folder and an archive, to be copied into an installed game's folder
(phase 3's packaging: a tarball first; the Windows release's 7z).

Usage: python tools/build/package.py [--toolchain T] [--arch A] [--bundle DIR] [--server-only] [--out DIR]

    MSVC x86 (the reference, the Windows release): HD2_Port.exe from build_game.py's work folder, LS3DF.dll from
    ls3df/build/msvc and rw_data.dll from rw_data/build/msvc (the original's exports and ordinals, and the Mods
    folder: it replaces the game's), each with its PDB, in hd2-port-windows-x86.7z (.zip without 7-Zip). --bundle
    DIR adds DIR's *.dll and its licenses folder: the DLLs LS3DF's optional backends load (SDL3, OpenAL Soft,
    FFmpeg; see windows_bundle.py). The game's own binkw32.dll and vorbisfile.dll are used.

GCC and Clang:

    The game (HD2_Port) and the server (HD2DS_Port) from build_game.py's and hd2ds_sabresquadron/build.py's work
    folders, and the shared libraries they link (libls3df.so, libls3drf.so, librw_data.so: targets.json's
    gnu_lib). The executables find those beside themselves ($ORIGIN rpath), and LS3DF loads SDL3, OpenAL Soft and
    FFmpeg from beside the executable before the system's: --bundle DIR copies DIR's shared libraries (*.so*,
    links kept as links) in with them, for the systems that have no such versions of their own.

    --server-only  the dedicated server alone (HD2DS_Port, libls3drf.so, librw_data.so): the systems where only the
                server has been tried (FreeBSD). The folder and tarball are hd2-port-server-<os>-<arch>.
    --out DIR   where the folder and the tarball go (default: the build's work folder for the game);
                the folder is hd2-port-<os>-<arch>, the tarball hd2-port-<os>-<arch>.tar.gz.
"""
import argparse
import glob
import os
import platform
import shutil
import sys
import subprocess
import tarfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import toolchain                                                              # noqa: E402
from toolchain import Toolchain                                               # noqa: E402

# What the package holds: (target, its executable) and the libraries, by targets.json's names.
EXECUTABLES = ["game", "dedicated_server"]
LIBRARIES = ["ls3df", "ls3drf", "rw_data"]
SERVER_EXECUTABLES = ["dedicated_server"]
SERVER_LIBRARIES = ["ls3drf", "rw_data"]
README = """\
Hidden & Dangerous 2: Sabre Squadron, the port ({os}, {arch})

Copy every file here into an installed game's folder (the one with HD2_SabreSquadron.exe and its
Maps, Missions and *.dta files), then run ./HD2_Port there, or ./HD2DS_Port -c ServerConfigs/<file>.cfg
for the dedicated server. The settings go to settings.ini in that folder (if it can be written; otherwise
$XDG_DATA_HOME/HD2SabreSquadron, else ~/.local/share/HD2SabreSquadron).

Needed from the system: libvorbisfile (libvorbisfile3), OpenAL Soft (libopenal1), and a Vulkan or
OpenGL 3.3 driver. SDL3 3.x and FFmpeg 7 are here when the package brings them ({bundled}).
Mods: every .dta archive in a Mods folder beside the executable is mounted ahead of the game's own, so its
files replace the game's (Mods/load_order.txt sets the order; RW_DATA_MODS_DIR names another folder).
"""
README_SERVER = """\
Hidden & Dangerous 2: Sabre Squadron, the port's dedicated server ({os}, {arch})

Copy every file here into a folder with an installed game's data (its Maps, Missions, ServerConfigs and *.dta
files: real copies, not links), then run ./HD2DS_Port -c ServerConfigs/<file>.cfg there.

Only the dedicated server is packaged for this system: the game itself has not been tried on it yet.
Mods: every .dta archive in a Mods folder beside the executable is mounted ahead of the game's own, so its
files replace the game's (Mods/load_order.txt sets the order; RW_DATA_MODS_DIR names another folder).
"""


def main():
    ap = argparse.ArgumentParser()
    toolchain.add_options(ap)
    ap.add_argument("--bundle")
    ap.add_argument("--server-only", action="store_true")
    ap.add_argument("--out")
    args = ap.parse_args()
    tc = Toolchain.select(args.toolchain, args.arch)
    if tc.name == "msvc" and tc.arch == "x86":
        return package_windows(tc, args.out, args.bundle)
    if tc.family != "gnu":
        sys.exit("package: MSVC x86, GCC or Clang builds only (%s)" % tc.describe())
    executables, libraries = (SERVER_EXECUTABLES, SERVER_LIBRARIES) if args.server_only else (EXECUTABLES, LIBRARIES)
    files, missing = [], []
    for name in executables:
        tgt = toolchain.target(name)
        files.append(os.path.join(tc.work_dir(tgt), tc.binary_name(tgt)))
    files += [tc.gnu_lib(name) for name in libraries]
    missing = [f for f in files if not os.path.exists(f)]
    for f in missing:
        print("package: not built:", f)
    if missing:
        return 1
    osname = platform.system().lower()          # linux, darwin, freebsd (gnu_os() calls Linux and FreeBSD "other")
    stem = "hd2-port-%s%s-%s" % ("server-" if args.server_only else "", osname, tc.arch)
    out = args.out or tc.work_dir(toolchain.target("game"))
    folder = os.path.join(out, stem)
    shutil.rmtree(folder, ignore_errors=True)
    os.makedirs(folder)
    for f in files:
        shutil.copy2(f, folder)
    bundled = []
    if args.bundle:
        for f in sorted(glob.glob(os.path.join(args.bundle, "*.so*")) + glob.glob(os.path.join(args.bundle, "*.dylib"))):
            dst = os.path.join(folder, os.path.basename(f))
            if os.path.islink(f):
                os.symlink(os.readlink(f), dst)
            else:
                shutil.copy2(f, dst)
            bundled.append(os.path.basename(f))
    with open(os.path.join(folder, "README-port.txt"), "w", newline="\n") as fh:
        if args.server_only:
            fh.write(README_SERVER.format(os=osname, arch=tc.arch))
        else:
            fh.write(README.format(os=osname, arch=tc.arch, bundled=", ".join(bundled) if bundled else "none bundled"))
    tarball = os.path.join(out, stem + ".tar.gz")
    with tarfile.open(tarball, "w:gz") as tar:
        tar.add(folder, arcname=stem)
    for name in sorted(os.listdir(folder)):
        print("  %s" % name)
    print("package:", tarball)
    return 0


def package_windows(tc, out, bundle=None):
    """The Windows release's files (see the docstring) in a folder and a .7z (a .zip without 7-Zip)."""
    exe = os.path.join(tc.work_dir(toolchain.target("game")), toolchain.target("game")["outputs"]["binary"])
    files = [exe, exe[:-4] + ".pdb"]
    for dll in (os.path.join(toolchain.ROOT, "ls3df", "build", "msvc", "LS3DF.dll"),
                os.path.join(toolchain.ROOT, "rw_data", "build", "msvc", "rw_data.dll")):
        files += [dll, dll[:-4] + ".pdb"]
    missing = [f for f in files if not os.path.exists(f)]
    for f in missing:
        print("package: not built:", f)
    if missing:
        return 1
    stem = "hd2-port-windows-x86"
    out = out or tc.work_dir(toolchain.target("game"))
    folder = os.path.join(out, stem)
    shutil.rmtree(folder, ignore_errors=True)
    os.makedirs(folder)
    for f in files:
        shutil.copy2(f, folder)
    if bundle:
        dlls = sorted(glob.glob(os.path.join(bundle, "*.dll")))
        if not dlls:
            print("package: no DLLs in", bundle)
            return 1
        for f in dlls:
            shutil.copy2(f, folder)
        if os.path.isdir(os.path.join(bundle, "licenses")):
            shutil.copytree(os.path.join(bundle, "licenses"), os.path.join(folder, "licenses"))
    sevenzip = shutil.which("7z") or shutil.which("7z.exe")
    if sevenzip:
        archive = os.path.join(out, stem + ".7z")
        if os.path.exists(archive):
            os.remove(archive)
        subprocess.run([sevenzip, "a", "-t7z", "-mx=9", "-bd", archive, os.path.join(folder, "*")],
                       check=True, stdout=subprocess.DEVNULL)
    else:
        archive = shutil.make_archive(os.path.join(out, stem), "zip", folder)
    for name in sorted(os.listdir(folder)):
        print("  %s" % name)
    print("package:", archive)
    return 0


if __name__ == "__main__":
    sys.exit(main())
