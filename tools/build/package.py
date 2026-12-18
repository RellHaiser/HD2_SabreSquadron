"""Gathers a GCC or Clang build of the game into one folder and a tarball, to be copied into an installed game's
folder (phase 3's packaging: a tarball first).

Usage: python tools/build/package.py [--toolchain T] [--arch A] [--bundle DIR] [--out DIR]

    The game (HD2_Port) and the server (HD2DS_Port) from build_game.py's and hd2ds_sabresquadron/build.py's work
    folders, and the shared libraries they link (libls3df.so, libls3drf.so, librw_data.so: targets.json's
    gnu_lib). The executables find those beside themselves ($ORIGIN rpath), and LS3DF loads SDL3, OpenAL Soft and
    FFmpeg from beside the executable before the system's: --bundle DIR copies DIR's shared libraries (*.so*,
    links kept as links) in with them, for the systems that have no such versions of their own.

    --out DIR   where the folder and the tarball go (default: the build's work folder for the game);
                the folder is hd2-port-<os>-<arch>, the tarball hd2-port-<os>-<arch>.tar.gz.
"""
import argparse
import glob
import os
import platform
import shutil
import sys
import tarfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import toolchain                                                              # noqa: E402
from toolchain import Toolchain                                               # noqa: E402

# What the package holds: (target, its executable) and the libraries, by targets.json's names.
EXECUTABLES = ["game", "dedicated_server"]
LIBRARIES = ["ls3df", "ls3drf", "rw_data"]
README = """\
Hidden & Dangerous 2: Sabre Squadron, the port ({os}, {arch})

Copy every file here into an installed game's folder (the one with HD2_SabreSquadron.exe and its
Maps, Missions and *.dta files), then run ./HD2_Port there, or ./HD2DS_Port -c ServerConfigs/<file>.cfg
for the dedicated server. The settings go to settings.ini in that folder (if it can be written; otherwise
$XDG_DATA_HOME/HD2SabreSquadron, else ~/.local/share/HD2SabreSquadron).

Needed from the system: libvorbisfile (libvorbisfile3), OpenAL Soft (libopenal1), and a Vulkan or
OpenGL 3.3 driver. SDL3 3.x and FFmpeg 7 are here when the package brings them ({bundled}).
"""


def main():
    ap = argparse.ArgumentParser()
    toolchain.add_options(ap)
    ap.add_argument("--bundle")
    ap.add_argument("--out")
    args = ap.parse_args()
    tc = Toolchain.select(args.toolchain, args.arch)
    if tc.family != "gnu":
        sys.exit("package: GCC or Clang builds only (%s)" % tc.describe())
    files, missing = [], []
    for name in EXECUTABLES:
        tgt = toolchain.target(name)
        files.append(os.path.join(tc.work_dir(tgt), tc.binary_name(tgt)))
    files += [tc.gnu_lib(name) for name in LIBRARIES]
    missing = [f for f in files if not os.path.exists(f)]
    for f in missing:
        print("package: not built:", f)
    if missing:
        return 1
    osname = platform.system().lower()          # linux, darwin, freebsd (gnu_os() calls Linux and FreeBSD "other")
    stem = "hd2-port-%s-%s" % (osname, tc.arch)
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
        fh.write(README.format(os=osname, arch=tc.arch, bundled=", ".join(bundled) if bundled else "none bundled"))
    tarball = os.path.join(out, stem + ".tar.gz")
    with tarfile.open(tarball, "w:gz") as tar:
        tar.add(folder, arcname=stem)
    for name in sorted(os.listdir(folder)):
        print("  %s" % name)
    print("package:", tarball)
    return 0


if __name__ == "__main__":
    sys.exit(main())
