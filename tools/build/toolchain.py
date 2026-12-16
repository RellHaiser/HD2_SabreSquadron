"""The shared build toolchain: finds and drives MSVC (x86, x64), clang-cl, GCC, Clang and Apple Clang, and
turns tools/build/targets.json into command lines.

The build scripts (_re/tools/build_game.py, build_check.py, build_rw_data.py, link_check.py, ijoy/build.py,
hd2ds_sabresquadron/build.py) import it. The 32-bit MSVC build stays the reference: its command lines are
the ones those scripts always ran, in the same order (targets.json keeps that order).

    tc = Toolchain.select(args.toolchain, args.arch)      # None, None: the platform's default
    tgt = target("game")
    flags = tc.compile_flags(tgt, "release")

Toolchains (--toolchain): msvc, clang-cl (both the "msvc" family, with vcvars32/vcvars64), gcc, clang,
apple-clang (the "gnu" family, $CXX if set). Architectures (--arch): x86, x64, arm64.
"""
import glob
import json
import os
import platform
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
UP = os.path.dirname(ROOT)
DATA = os.path.join(os.path.dirname(os.path.abspath(__file__)), "targets.json")
VSWHERE = r"C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe"

TOOLCHAINS = ("msvc", "clang-cl", "gcc", "clang", "apple-clang")
ARCHES = ("x86", "x64", "arm64")
FAMILY = {"msvc": "msvc", "clang-cl": "msvc", "gcc": "gnu", "clang": "gnu", "apple-clang": "gnu"}

_data = None


def data():
    global _data
    if _data is None:
        with open(DATA, encoding="utf-8") as fh:
            _data = json.load(fh)
    return _data


def path(rel):
    """A path of targets.json (relative, forward slashes) as an absolute native path."""
    return os.path.join(ROOT, *rel.split("/"))


def target(name):
    """A target of targets.json, with what it inherits merged in (the child's keys win; for the
    'msvc', 'gnu' and 'outputs' tables, key by key)."""
    targets = data()["targets"]
    t = dict(targets[name])
    parent = t.pop("inherits", None)
    if parent:
        base = target(parent)
        for key, value in t.items():
            if key in ("msvc", "gnu", "outputs") and isinstance(value, dict):
                merged = dict(base.get(key, {}))
                merged.update(value)
                base[key] = merged
            else:
                base[key] = value
        t = base
    t["name"] = name
    return t


def walk_sources(dirs, exclude_dirs=()):
    """Every .cpp under `dirs` (absolute), skipping directories named in exclude_dirs; sorted."""
    files = []
    for d in dirs:
        d = os.path.abspath(d)
        if os.path.isdir(d):
            for dp, sub, fns in os.walk(d):
                sub[:] = [s for s in sub if s not in exclude_dirs]
                files += [os.path.join(dp, f) for f in fns if f.endswith(".cpp")]
        else:
            files.append(d)
    return sorted(files)


def sources(tgt):
    """The target's sources: the sorted walk, less exclude_files, then each glob's sorted matches."""
    spec = tgt.get("sources", {})
    files = walk_sources([path(d) for d in spec.get("walk", [])], spec.get("exclude_dirs", []))
    skip = {os.path.normcase(path(f)) for f in spec.get("exclude_files", [])}
    files = [f for f in files if os.path.normcase(f) not in skip]
    for g in spec.get("glob", []):
        files += sorted(glob.glob(path(g)))
    return files


def import_lib(name, search=None, arch="x86"):
    """The MSVC import library of a library in targets.json: in this repository (its 'dir'), else in a
    sibling clone of its own repository (its 'sibling'). The first place searched is the answer when
    the library is in none of them. Another arch's is in msvc_<arch> where x86's is in msvc."""
    lib = data()["libraries"][name]
    if search is None:
        search = ("repo", "sibling") if lib.get("sibling") else ("repo",)
    rel = lib["msvc_import_lib"].split("/")
    if arch != "x86":
        rel = ["msvc_" + arch if part == "msvc" else part for part in rel]
    candidates = [os.path.join(ROOT, lib["dir"], *rel) if where == "repo" else os.path.join(UP, lib["sibling"], *rel)
                  for where in search]
    for c in candidates:
        if os.path.exists(c):
            return c
    return candidates[0]


def gnu_os():
    """The system a gnu-family build is for, as targets.json's gnu tables name it: windows (MinGW), darwin, other."""
    if os.name == "nt":
        return "windows"
    return "darwin" if sys.platform == "darwin" else "other"


def host_arch():
    m = platform.machine().lower()
    if m in ("arm64", "aarch64"):
        return "arm64"
    if m in ("x86", "i386", "i686"):
        return "x86"
    return "x64"


def default_toolchain():
    if os.name == "nt":
        return "msvc"
    if sys.platform == "darwin":
        return "apple-clang"
    if sys.platform.startswith("freebsd"):
        return "clang"
    return "gcc"


def find_vcvars(arch="x86"):
    """vcvars32.bat (x86) or vcvars64.bat (x64) of the newest Visual Studio with the C++ tools."""
    bat_name = {"x86": "vcvars32.bat", "x64": "vcvars64.bat"}.get(arch)
    if bat_name and os.path.exists(VSWHERE):
        r = subprocess.run([VSWHERE, "-latest", "-products", "*", "-requires",
                            "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property",
                            "installationPath"], capture_output=True, text=True)
        for line in r.stdout.splitlines():
            bat = os.path.join(line.strip(), r"VC\Auxiliary\Build", bat_name)
            if line.strip() and os.path.exists(bat):
                return bat
    return None


def find_clang_cl(vcvars):
    """clang-cl: %CLANG_CL%, PATH, Visual Studio's own LLVM component, then LLVM's installer."""
    cands = [os.environ.get("CLANG_CL"), shutil.which("clang-cl")]
    if vcvars:
        vs = vcvars.split(r"\VC\Auxiliary")[0]
        cands += [os.path.join(vs, r"VC\Tools\Llvm\x64\bin\clang-cl.exe"), os.path.join(vs, r"VC\Tools\Llvm\bin\clang-cl.exe")]
    cands.append(r"C:\Program Files\LLVM\bin\clang-cl.exe")
    return next((c for c in cands if c and os.path.exists(c)), None)


def add_options(parser, toolchain=True):
    """--toolchain and --arch, for a script's argparse parser."""
    if toolchain:
        parser.add_argument("--toolchain", choices=TOOLCHAINS,
                            help="compiler (default: msvc on Windows, gcc on Linux, clang on FreeBSD, apple-clang on macOS)")
    parser.add_argument("--arch", choices=ARCHES,
                        help="target architecture (default: x86 with MSVC, the host's otherwise)")


class Toolchain:
    def __init__(self, name, arch):
        if name not in TOOLCHAINS:
            raise ValueError("unknown toolchain %r" % name)
        self.name, self.arch, self.family = name, arch, FAMILY[name]
        self.vcvars = None
        self.cxx = None
        if self.family == "msvc" and arch not in ("x86", "x64"):
            sys.exit("%s: --arch %s is not supported (x86 or x64)" % (name, arch))

    @classmethod
    def select(cls, name=None, arch=None):
        name = name or default_toolchain()
        if not arch:
            arch = "x86" if FAMILY[name] == "msvc" else host_arch()
        return cls(name, arch)

    @property
    def is_reference(self):
        """The 32-bit MSVC x87 build: the one that must not change."""
        return self.name == "msvc" and self.arch == "x86"

    def suffix(self):
        """Appended to a work folder, so another toolchain never mixes its objects with the reference's."""
        return "" if self.is_reference else "_%s_%s" % (self.name.replace("-", ""), self.arch)

    def work_dir(self, tgt, extra=""):
        return os.path.join(tempfile.gettempdir(), *(tgt["outputs"]["work"] + extra + self.suffix()).split("/"))

    def check_supported(self, tgt):
        fams = tgt.get("families")
        if fams and self.family not in fams:
            sys.exit("%s: built only by %s (asked for %s)" % (tgt["name"], ", ".join(fams), self.name))

    # ------------------------------------------------------------------ finding the tools

    def find(self):
        """Locates the compiler: vcvars for the msvc family (and clang-cl), the C++ driver for gnu.
        Returns an error message, or None."""
        if self.family == "msvc":
            self.vcvars = find_vcvars(self.arch)
            if not self.vcvars:
                return "Visual Studio with the C++ %s tools not found" % self.arch
            if self.name == "clang-cl":
                self.clang_cl = find_clang_cl(self.vcvars)
                if not self.clang_cl:
                    return "clang-cl not found (set CLANG_CL, or add Visual Studio's C++ Clang tools)"
            return None
        default = {"gcc": "g++", "clang": "clang++", "apple-clang": "clang++"}[self.name]
        self.cxx = os.environ.get("CXX") or default
        if not shutil.which(self.cxx):
            return "%s not found (set CXX)" % self.cxx
        return None

    def require(self):
        err = self.find()
        if err:
            sys.exit(err)
        return self

    @property
    def cl(self):
        """The compiler as a batch-file command: plain 'cl' for MSVC, as the reference always ran it."""
        return "cl" if self.name == "msvc" else '"%s"' % self.clang_cl

    # ------------------------------------------------------------------ command lines

    def arch_flags(self):
        fam = data()["families"][self.family]
        if self.name == "apple-clang":
            return ["-arch", {"x64": "x86_64", "arm64": "arm64"}.get(self.arch, self.arch)]
        if self.family == "gnu" and self.arch == "x64" and host_arch() == "arm64":
            return ["--target=x86_64-linux-gnu"]
        if self.family == "gnu" and self.arch == "arm64" and host_arch() != "arm64":
            return ["--target=aarch64-linux-gnu"]
        return list(fam["arch"].get(self.arch, []))

    def machine(self):
        return data()["families"]["msvc"]["machine"].get(self.arch, self.arch.upper())

    def _render(self, kind, values):
        if self.family == "msvc":
            return ["/D" + v for v in values] if kind == "defines" else ['/I"%s"' % path(v) for v in values]
        return ["-D" + v for v in values] if kind == "defines" else ["-I" + path(v) for v in values]

    def expand(self, template, tgt, config=None, options=(), values=None):
        """A flag template of targets.json with its placeholders filled in (see targets.json's notes)."""
        fam = tgt.get(self.family, {})
        conf = fam.get("configs", {}).get(config, {}) if config else {}
        lists = {
            "defines": tgt.get("defines", []),
            "late_defines": tgt.get("late_defines", []),
            "includes": tgt.get("include_dirs", []),
            "arch": self.arch_flags(),
            "common": data()["families"][self.family]["common"] if self.family == "gnu" else [],
            "options": [f for o in options for f in tgt.get("options", {}).get(o, {}).get(self.family, [])],
        }
        lists.update({k: v for k, v in conf.items() if isinstance(v, list)})
        scalars = {"machine": self.machine()}
        for k, v in data()["families"][self.family].get("values", {}).get(self.arch, {}).items():
            (lists if isinstance(v, list) else scalars)[k] = v
        if tgt.get("def_file"):
            scalars["def_file"] = path(tgt["def_file"])
        scalars.update(values or {})
        out = []
        for item in template:
            m = re.fullmatch(r"\{(\w+)\}", item)
            if m:
                key = m.group(1)
                v = lists.get(key, [])
                if key.endswith("defines"):
                    out += self._render("defines", v)
                elif key == "includes":
                    out += self._render("includes", v)
                else:
                    out += list(v)
            else:
                out.append(re.sub(r"\{(\w+)\}", lambda mm: str(scalars[mm.group(1)]), item))
        return out

    def compile_flags(self, tgt, config=None, options=()):
        """The compiler's flags for `tgt` (no sources, no output). For clang-cl: MSVC's, then the
        target and the common non-MSVC flags (passed through with /clang:)."""
        flags = self.expand(tgt[self.family]["compile"], tgt, config, options)
        if self.name == "clang-cl":
            flags += ["-m32" if self.arch == "x86" else "-m64"]
            flags += ["/clang:" + f for f in data()["families"]["gnu"]["common"]]
        return flags

    def link_flags(self, tgt, config=None):
        return self.expand(tgt["msvc"].get("link", []), tgt, config)

    # ------------------------------------------------------------------ running

    def run_bat(self, bat, lines):
        """Writes a batch file that calls vcvars first, runs it, and returns the CompletedProcess."""
        with open(bat, "w") as fh:
            fh.write("@echo off\n")
            fh.write('call "%s" >nul\n' % self.vcvars)
            fh.write("\n".join(lines) + "\n")
        return subprocess.run([bat], capture_output=True, text=True, errors="replace")

    def compile_rsp(self, out, files, flags):
        """The msvc family's compile of `files` into `out` through a response file, in one cl."""
        rsp = os.path.join(out, "files.rsp")
        with open(rsp, "w") as fh:
            fh.write("\n".join('"%s"' % f for f in files))
        return self.run_bat(os.path.join(out, "build.bat"), ['%s %s /Fo"%s\\\\" @"%s"' % (self.cl, " ".join(flags), out, rsp)])

    def compile_gnu(self, out, files, flags, obj_name, jobs=None):
        """The gnu family's compile: one process per file, in parallel. Returns (failed count, output lines)."""
        extra = shlex.split(os.environ.get("CXXFLAGS", ""))

        def one(src):
            cmd = [self.cxx, *flags, *extra, src]
            if "-fsyntax-only" not in flags:
                cmd += ["-o", obj_name(src)]
            r = subprocess.run(cmd, capture_output=True, text=True, errors="replace")
            return r.returncode, (r.stdout + r.stderr)

        failed, lines = 0, []
        with ThreadPoolExecutor(jobs or max(2, os.cpu_count() or 4)) as ex:
            for rc, text in ex.map(one, files):
                failed += rc != 0
                lines += [l for l in text.splitlines() if l.strip()]
        return failed, lines

    def obj_ext(self):
        return ".obj" if self.family == "msvc" else ".o"

    def describe(self):
        return "%s %s" % (self.name, self.arch)

    # ------------------------------------------------------------------ the gnu family's link

    def binary_name(self, tgt):
        """The target's executable: targets.json's name, without .exe off Windows."""
        name = tgt["outputs"]["binary"]
        return name if os.name == "nt" else os.path.splitext(name)[0]

    def gnu_lib(self, name):
        """The shared library of `name` (targets.json's libraries) that this toolchain's build made (its gnu_lib):
        LS3DF's and LS3DRF's own build folder, rw_data's work folder for this toolchain and arch. The library's
        variable (LS3DF_LIB, LS3DRF_LIB, RW_DATA_LIB) names another."""
        g = data()["libraries"][name]["gnu_lib"]
        if os.environ.get(g["env"]):
            return os.environ[g["env"]]
        file = g.get(gnu_os() + "_name", g["name"])
        if "work_target" in g:
            return os.path.join(self.work_dir(target(g["work_target"])), file)
        folder = g["x86_dir"] if self.arch == "x86" and "x86_dir" in g else g["dir"]
        return os.path.join(ROOT, data()["libraries"][name]["dir"], *folder.split("/"), file)

    def missing_gnu_libs(self, tgt):
        """The dependencies of `tgt` whose shared library is not there: (name, path, the command that builds it)."""
        return [(d, self.gnu_lib(d), data()["libraries"][d]["gnu_lib"]["build"]) for d in tgt["deps"]
                if not os.path.exists(self.gnu_lib(d))]

    def link_gnu(self, exe, objs, tgt, config=None):
        """Links the executable `exe` of `tgt` from `objs`, its dependencies' shared libraries and the system's
        (targets.json's gnu link and link_libs; $LDFLAGS last), the objects through a response file."""
        fam = tgt["gnu"]
        rsp = exe + ".rsp"
        with open(rsp, "w") as fh:
            fh.write("\n".join('"%s"' % o.replace("\\", "/") for o in objs) + "\n")
        cmd = [self.cxx, *self.expand(fam.get("link", []), tgt, config), "-o", exe, "@" + rsp,
               *[self.gnu_lib(d) for d in tgt["deps"]], *fam.get("link_libs", {}).get(gnu_os(), []),
               *shlex.split(os.environ.get("LDFLAGS", ""))]
        return subprocess.run(cmd, capture_output=True, text=True, errors="replace")
