"""Runs a client suite against the dedicated server's original (the server review's harness mode).

The suites call the client's original (HD2_SabreSquadron_unpacked.exe) by its addresses, written as literals all over
the harness sources (OriginalAt, RedirectOriginal, raw globals, IAT slots, patch points inside functions). This copies
src/ and _re/harness/ to a work folder, rewrites every client address in the harness copy to the server's, adds
-DHD2_DEDICATED to the suite's g++ lines (the port side compiled as the server: LS3DRF's slots from src/ls3d), and runs
the suite with HD2_ORIGINAL_EXE set to HD2DS_SabreSquadron.exe (which imports LS3DRF.dll).

Address map (from _re/tools/ds_compare.py's ds_pairs.json):
  function starts     the pair map;
  inside a function   the same instruction index in the server's copy (pairs whose instruction counts are equal);
  IAT slots           by DLL and import name;
  globals             the data map voted by ds_compare.py; an address without a vote takes the delta of the nearest
                      voted address below it when the nearest above (within 0x400 bytes) has the same delta.
Anything else in the client's image range is left as it is and listed (it may be a plain number).

The suite's functions are listed with their ds_compare verdicts: a suite of "same" functions must pass unchanged; one
that calls server versions (length / code) shows where the server's original differs.

Usage: python ds_translate.py BAT [--work DIR] [--run] [--keep]
  BAT    the suite's build script, relative to _re/harness (e.g. net/build_bits.bat)
"""
import argparse
import bisect
import collections
import json
import os
import re
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "_re", "tools"))
import ds_compare  # noqa: E402

DS_EXE = r"H:\Other HD2 Files\HD2DS_SabreSquadron.exe"
CL_EXE = r"H:\Other HD2 Files\HD2_SabreSquadron_unpacked.exe"
LITERAL = re.compile(r"\b0x00([4-9a-bA-B][0-9a-fA-F]{5})\b")


class AddressMap:
    def __init__(self, work):
        j = json.load(open(os.path.join(work, "ds_pairs.json")))
        self.pairs = {int(c, 16): (int(r["server"], 16), r) for c, r in j["pairs"].items()}
        self.data = {int(c, 16): int(s, 16) for c, s in j["data_map"].items()}
        self.data_keys = sorted(self.data)
        self.cl = ds_compare.Image(CL_EXE, work, "cl")
        self.ds = ds_compare.Image(DS_EXE, work, "ds")
        self.imports = {v: k for k, v in self.ds.imports.items()}
        index = json.load(open(os.path.join(ROOT, "_re", "index.json")))
        self.csize = {int(k, 16): v["size"] for k, v in index.items()}
        self.cstarts = sorted(self.csize)
        sizes = json.load(open(os.path.join(work, "ds_sizes.json")))
        self.dsize = {int(k, 16): v for k, v in sizes.items()}
        self.names = {int(k, 16): v.get("name", "") for k, v in index.items()}
        self.absent = {}        # client function / import -> its sentinel (original_exe.h's kAbsentLimit)

    def sentinel(self, a):
        if a not in self.absent:
            self.absent[a] = 0x1000 + 0x10 * len(self.absent)
            assert self.absent[a] < 0x10000
        return self.absent[a]

    def code_inside(self, a):
        i = bisect.bisect_right(self.cstarts, a) - 1
        if i < 0:
            return None
        c = self.cstarts[i]
        if not (c < a < c + self.csize[c]) or c not in self.pairs:
            return None
        d, r = self.pairs[c]
        bc = self.cl.body(c, self.csize[c])
        bd = self.ds.body(d, self.dsize.get(d) or r["size"][1] or 0)
        if a not in bc or len(bc) != len(bd):
            return None
        return bd[bc.index(a)], c

    def data_near(self, a):
        i = bisect.bisect_right(self.data_keys, a) - 1
        if i < 0:
            return None
        lo = self.data_keys[i]
        if a - lo > 0x400:
            return None
        delta = self.data[lo] - lo
        if i + 1 < len(self.data_keys):
            hi = self.data_keys[i + 1]
            if hi - a <= 0x400 and self.data[hi] - hi != delta:
                return None
        return a + delta

    def translate(self, a):
        """(server address, kind, client function) or (None, why, None)."""
        if a in self.pairs:
            return self.pairs[a][0], "function", a
        if a in self.cl.imports:
            name = self.cl.imports[a]
            if name in self.imports:
                return self.imports[name], "import " + name, None
            return self.sentinel(a), "absent import " + name, None
        sec = self.cl.section(a)
        if sec == ".text":
            if a in self.csize:     # a client function with no server counterpart
                return self.sentinel(a), "absent function", None
            r = self.code_inside(a)
            if r:
                return r[0], "inside", r[1]
            return None, "code with no pair", None
        if sec in (".rdata", ".data", ".tls", ".bss"):
            if a in self.data:
                return self.data[a], "data", None
            n = self.data_near(a)
            if n is not None:
                return n, "data near", None
            return None, "data with no vote", None
        return None, "outside the sections (" + str(sec) + ")", None


def harness_files(tree):
    for root, _, files in os.walk(os.path.join(tree, "_re", "harness")):
        for fn in files:
            if fn.endswith((".cpp", ".inc", ".h", ".hpp")):
                yield os.path.join(root, fn)


def suite_files(bat, bat_text):
    """The harness sources a bat names, and the .inc / .h files they include."""
    bat_dir = os.path.dirname(bat)
    named = set()
    for m in re.finditer(r"[\w.\\/-]+\.(?:cpp|inc)", bat_text):
        p = os.path.normpath(os.path.join(bat_dir, m.group(0)))
        if os.path.exists(p) and os.sep + "_re" + os.sep + "harness" + os.sep in p:
            named.add(p)
    for p in list(named):
        for m in re.finditer(r'#include\s+"([^"]+\.(?:inc|h))"', open(p, errors="replace").read()):
            q = os.path.normpath(os.path.join(os.path.dirname(p), m.group(1)))
            if os.path.exists(q):
                named.add(q)
    return named


def translate_tree(tree, amap):
    """Rewrites every harness file of the copy; per file: {"kinds", "unmapped", "used"}."""
    info = {}
    for path in harness_files(tree):
        text = open(path, newline="", errors="replace").read()
        rec = {"kinds": collections.Counter(), "unmapped": collections.defaultdict(list), "used": {}, "absent": set()}

        def sub(m):
            a = int(m.group(0), 16)
            s, kind, fn = amap.translate(a)
            rec["kinds"][kind.split(" ")[0] if s else "unmapped: " + kind] += 1
            if s is None:
                line = text.count("\n", 0, m.start()) + 1
                rec["unmapped"][(a, kind)].append("%s:%d" % (os.path.relpath(path, tree), line))
                return m.group(0)
            if fn is not None:
                rec["used"][fn] = amap.pairs[fn][1]
            if kind.startswith("absent"):
                rec["absent"].add(a)
            return "0x%08X" % s

        new = LITERAL.sub(sub, text)
        # The server imports LS3DRF.dll (the same exports by name, fewer) where the client imports LS3DF.dll.
        new = new.replace('"LS3DF.dll"', '"LS3DRF.dll"')
        if new != text:
            open(path, "w", newline="").write(new)
        info[path] = rec
    return info


def patch_bat(tree, bat):
    """The port side as the server (-DHD2_DEDICATED, the server-only stand-ins); the server exe as the original."""
    bat_text = open(bat, errors="replace").read()
    if "g++" not in bat_text:
        return bat_text
    stubs = os.path.relpath(os.path.join(tree, "_re", "harness", "ds_server_stubs.cpp"), os.path.dirname(bat))
    extra = "" if "net_autorestart.cpp" in bat_text else stubs.replace("/", "\\") + " "
    new_bat = re.sub(r"(?m)^(\s*g\+\+ )(?!.*\s-c\s)", lambda m: m.group(1) + "-DHD2_DEDICATED " + extra, bat_text)
    new_bat = re.sub(r"(?m)^(\s*g\+\+ )(?=.*\s-c\s)", r"\1-DHD2_DEDICATED ", new_bat)   # compile-only lines
    if "set PATH=" in new_bat:
        new_bat = new_bat.replace("set PATH=", "set HD2_ORIGINAL_EXE=%s\nset PATH=" % DS_EXE, 1)
    else:
        new_bat = new_bat.replace("@echo off", "@echo off\nset HD2_ORIGINAL_EXE=%s" % DS_EXE, 1)
    open(bat, "w", newline="").write(new_bat)
    return bat_text


def summary(info, named):
    kinds, unmapped, used, absent = collections.Counter(), collections.defaultdict(list), {}, set()
    for p in named:
        rec = info.get(p)
        if not rec:
            continue
        kinds.update(rec["kinds"])
        for k, v in rec["unmapped"].items():
            unmapped[k] += v
        used.update(rec["used"])
        absent |= rec["absent"]
    return kinds, unmapped, used, absent


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("bat", nargs="?")
    ap.add_argument("--all", action="store_true", help="translate the whole harness and run every suite "
                                                       "(the copy's run_suites.py; report in WORK/ds_suites.json)")
    ap.add_argument("--work", default=r"T:\mutwork\dsh")
    ap.add_argument("--pairs", default=r"T:\mutwork\ds0")
    ap.add_argument("--run", action="store_true")
    ap.add_argument("--jobs", default="4")
    args = ap.parse_args()
    tree = os.path.join(args.work, "tree")
    if os.path.exists(tree):
        shutil.rmtree(tree)
    shutil.copytree(os.path.join(ROOT, "src"), os.path.join(tree, "src"))
    for d in ("ls3df", "ls3drf", "rw_data", "ijoy"):     # (the DLL ports some suites build from)
        if os.path.isdir(os.path.join(ROOT, d)):
            shutil.copytree(os.path.join(ROOT, d), os.path.join(tree, d),
                            ignore=shutil.ignore_patterns("*.exe", "*.o", "*.obj", "*.pdb", "*.ilk", "__pycache__"))
    shutil.copytree(os.path.join(ROOT, "_re", "harness"), os.path.join(tree, "_re", "harness"),
                    ignore=shutil.ignore_patterns("*.exe", "*.o", "log.txt", "__pycache__"))
    amap = AddressMap(args.pairs)
    info = translate_tree(tree, amap)
    hdir = os.path.join(tree, "_re", "harness")
    bats = [args.bat] if not args.all else sorted(
        os.path.relpath(os.path.join(r, f), hdir).replace(os.sep, "/")
        for r, _, fs in os.walk(hdir) for f in fs if f.endswith(".bat"))
    per_bat = {}
    for b in bats:
        bat = os.path.join(hdir, *b.split("/"))
        original = patch_bat(tree, bat)
        kinds, unmapped, used, absent = summary(info, suite_files(bat, original))
        per_bat[b] = {"kinds": dict(kinds),
                      "absent": ["%08x %s" % (a, amap.names.get(a) or amap.cl.imports.get(a, "")) for a in sorted(absent)],
                      "unmapped": {"%08x %s" % k: v[:3] for k, v in unmapped.items()},
                      "functions": len(used),
                      "verdicts": dict(collections.Counter(r["verdict"] for r in used.values())),
                      "server_differs": {"%08x" % fn: r["name"] for fn, r in used.items()
                                         if r["verdict"] not in ("same", "offsets")}}
    json.dump({"%04x" % s: "%08x %s" % (a, amap.names.get(a) or amap.cl.imports.get(a, ""))
               for a, s in sorted(amap.absent.items(), key=lambda x: x[1])},
              open(os.path.join(args.work, "absent.json"), "w"), indent=1)
    if not args.all:
        b = per_bat[args.bat]
        print("absent from the server (sentinels):", len(b["absent"]))
        print("suite", args.bat, "| literals in its sources:", b["kinds"])
        print("its original functions:", b["functions"], b["verdicts"])
        for fn, name in sorted(b["server_differs"].items()):
            print("   server differs: %s %s" % (fn, name))
        for k, where in sorted(b["unmapped"].items()):
            print("   unmapped %s at %s" % (k, ", ".join(where)))
        if args.run:
            env = dict(os.environ, HD2_ORIGINAL_EXE=DS_EXE)
            r = subprocess.run(["cmd", "/c", os.path.join(hdir, *args.bat.split("/"))], capture_output=True,
                               text=True, errors="replace", env=env)
            print("\n".join((r.stdout + r.stderr).splitlines()[-25:]))
            print("exit", r.returncode)
        return
    json.dump(per_bat, open(os.path.join(args.work, "ds_bats.json"), "w"), indent=1)
    env = dict(os.environ, HD2_ORIGINAL_EXE=DS_EXE)
    r = subprocess.run([sys.executable, os.path.join(hdir, "run_suites.py"), "--work", os.path.join(args.work, "suites"),
                        "--jobs", args.jobs], env=env, cwd=hdir)
    print("run_suites exit", r.returncode, "| report:", os.path.join(args.work, "suites", "report.md"))


if __name__ == "__main__":
    main()
