"""Pairs LS3DRF.dll's functions with LS3DF.dll's and compares each pair (the LS3DRF port review).

LS3DRF.dll is the LS3D engine (5.59.5) of LS3DF.dll built again without sound, video, input, window and
device: most of its functions are LS3DF's compiled the same, some are cut down, a few are its own. A
function the same in both is covered by what proves the LS3DF port (its tests and review), as far as the
LS3DRF port keeps LS3DF's code for it; the rest is LS3DRF's own and is reviewed against LS3DRF.dll.

Pairs: the exports (by name), the `LS3DRF 0x... (from LS3DF 0x...)` marks of ls3drf/src (the seeds), then
the calls and vtable slots of matched pairs, grown until nothing new is learned. Both DLLs are
disassembled with objdump (ds_compare's Image and normalize); the functions and their sizes come from
Ghidra (programs LS3DF.dll and LS3DRF.dll on the HTTP API, port 8089).

Verdicts: same; offsets (only small numbers differ: member offsets, vtable slots, stack frame: LS3DRF's
classes are smaller); data (a global differs from the voted data map, or read-only bytes differ);
callee (a call goes elsewhere than the pair map); code (the instructions differ).

Then each LS3DRF function is joined with the port: a function marked `LS3DRF 0x...` was ported from
LS3DRF's body; one only marked with its LS3DF address (`// 0x1000xxxx`) kept LS3DF's code, which is
right only where the originals agree.

Usage: python ls3drf_compare.py [--work DIR] [--ls3df DLL] [--ls3drf DLL]
Writes DIR/ls3drf_pairs.json and DIR/ls3drf_pairs.txt.
"""
import argparse
import bisect
import collections
import concurrent.futures
import difflib
import json
import os
import re
import struct
import subprocess
import sys
import urllib.request

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ds_compare import Image, normalize, OBJDUMP  # noqa: E402

RE_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REPO = os.path.dirname(RE_DIR)
API = "http://127.0.0.1:8089/"
MARK_RF = re.compile(r"LS3DRF (0x[0-9a-fA-F]{8})(?:\s*\(from LS3DF (0x[0-9a-fA-F]{8}))?")
MARK_F = re.compile(r"\b(0x1[0-9a-fA-F]{7})\b")


def ghidra_functions(program, work):
    """{start: size} of the program's non-thunk functions (cached in work)."""
    path = os.path.join(work, program + ".funcs.json")
    if not os.path.exists(path):
        q = API + "find_functions?limit=0&program=" + program
        funcs = json.loads(urllib.request.urlopen(q, timeout=300).read().decode())["functions"]
        real = [f["address"] for f in funcs if not f["is_thunk"]]

        def fetch(chunk):
            q = API + "get_functions?fields=signature&program=" + program + "&functions=" + \
                ",".join("0x" + a for a in chunk)
            r = json.loads(urllib.request.urlopen(q, timeout=300).read().decode())
            return {k[2:].rjust(8, "0"): v.get("size") for k, v in r["functions"].items()}
        sizes = {}
        with concurrent.futures.ThreadPoolExecutor(6) as ex:
            for part in ex.map(fetch, [real[i:i + 20] for i in range(0, len(real), 20)]):
                sizes.update(part)
        json.dump(sizes, open(path, "w"))
    return {int(k, 16): v for k, v in json.load(open(path)).items() if v}


def exports(img):
    """{name: address} from the PE export directory."""
    d = img.data
    pe = struct.unpack_from("<I", d, 0x3C)[0]
    rva = struct.unpack_from("<I", d, pe + 24 + 96)[0]

    def at(r):
        return img.read(img.base + r, 0x10000)
    e = at(rva)
    nfun, nname, afun, aname, aord = struct.unpack_from("<IIIII", e, 20)
    funcs = struct.unpack_from("<%dI" % nfun, at(afun))
    names = struct.unpack_from("<%dI" % nname, at(aname))
    ords = struct.unpack_from("<%dH" % nname, at(aord))
    out = {}
    for n, o in zip(names, ords):
        name = at(n)
        out[name[:name.index(b"\0")].decode()] = img.base + funcs[o]
    return out


class DllImage(Image):
    """ds_compare's Image for a DLL: objdump writes 8-digit addresses without leading blanks."""
    LINE = re.compile(r"^\s*([0-9a-f]+):\t(\S+)\s*(.*)$")

    def __init__(self, path, work, tag):
        super().__init__(path, work, tag)
        if not self.addrs:
            for line in open(os.path.join(work, tag + ".asm")):
                m = self.LINE.match(line)
                if m:
                    a = int(m.group(1), 16)
                    self.addrs.append(a)
                    self.ins[a] = (m.group(2), m.group(3).split("#")[0].strip())

    def resync(self, start, size):
        out = subprocess.run([OBJDUMP, "-d", "-M", "intel", "--no-show-raw-insn", "-j", ".text",
                              "--start-address=0x%x" % start, "--stop-address=0x%x" % (start + size), self.path],
                             capture_output=True, text=True).stdout
        new = {}
        for line in out.splitlines():
            m = self.LINE.match(line)
            if m:
                new[int(m.group(1), 16)] = (m.group(2), m.group(3).split("#")[0].strip())
        if start not in new:
            return
        lo = bisect.bisect_left(self.addrs, start)
        hi = bisect.bisect_left(self.addrs, start + size)
        for a in self.addrs[lo:hi]:
            del self.ins[a]
        self.addrs[lo:hi] = sorted(new)
        self.ins.update(new)


def port_marks():
    """The ls3drf port's marks: {LS3DRF addr: (LS3DF addr or None, file:line)} and the LS3DF-only marks
    {LS3DF addr: file:line} (code kept from the LS3DF port)."""
    rf, f_only = {}, {}
    for root, dirs, files in os.walk(os.path.join(REPO, "ls3drf", "src")):
        dirs.sort()
        for fn in sorted(files):
            if not fn.endswith((".cpp", ".h")):
                continue
            path = os.path.join(root, fn)
            rel = os.path.relpath(path, os.path.join(REPO, "ls3drf")).replace("\\", "/")
            for ln, line in enumerate(open(path, encoding="utf-8", errors="replace"), 1):
                for m in MARK_RF.finditer(line):
                    d = int(m.group(1), 16)
                    c = int(m.group(2), 16) if m.group(2) else None
                    rf.setdefault(d, (c, "%s:%d" % (rel, ln)))
                if "//" not in line:
                    continue
                note = line[line.index("//"):]
                note = MARK_RF.sub("", note)
                for m in MARK_F.finditer(note):
                    f_only.setdefault(int(m.group(1), 16), "%s:%d" % (rel, ln))
    return rf, f_only


def bounds(img, ghidra):
    """Every function start (Ghidra's, call targets, vtable slots, exports) with its size, and the
    vtables {start: [slot targets]} (a run of code pointers that an instruction names, cut at the
    next named run)."""
    text = lambda v: img.section(v) == ".text"
    starts = set(ghidra)
    named = set()
    for a in img.addrs:
        mnem, ops = img.ins[a]
        for h in re.findall(r"0x[0-9a-f]+", ops):
            v = int(h, 16)
            if mnem == "call" and ops.startswith("0x") and text(v):
                starts.add(v)
            elif img.section(v) == ".rdata":
                named.add(v)
    def word(v):
        b = img.read(v, 4)
        return struct.unpack("<I", b)[0] if len(b) == 4 else 0
    heads = sorted(v for v in named if v % 4 == 0 and text(word(v)))
    head_set = set(heads)
    vt = {}
    for v in heads:
        run, k = [], v
        while text(word(k)) and (k == v or k not in head_set):
            run.append(word(k))
            k += 4
        vt[v] = run
        starts.update(run)
    starts.update(exports(img).values())
    # Code pointers in the data (static initialisers in the C runtime's tables, callbacks).
    for name, lo, hi, raw, rsize in img.sections:
        if name in (".rdata", ".data"):
            for k in range(0, rsize - 3, 4):
                v = struct.unpack_from("<I", img.data, raw + k)[0]
                if text(v) and v in img.ins:
                    starts.add(v)
    order = sorted(starts)
    sizes = dict(ghidra)
    for i, s in enumerate(order):
        if s in sizes:
            continue
        end = order[i + 1] if i + 1 < len(order) else s + 1
        body = img.body(s, end - s)
        # The end: the first return (or jump out) past every branch inside.
        reach = s
        for k, a in enumerate(body):
            mnem, ops = img.ins[a]
            if mnem.startswith("j") and ops.startswith("0x"):
                t = int(ops.split()[0], 16)
                if s <= t < end:
                    reach = max(reach, t)
            if a >= reach and (mnem.startswith("ret") or (mnem == "jmp" and not (
                    ops.startswith("0x") and s <= int(ops.split()[0], 16) < end))):
                del body[k + 1:]
                break
        while body and img.ins[body[-1]][0] in ("int3", "nop"):
            body.pop()
        if not body or body[0] != s:
            continue
        j = bisect.bisect_left(img.addrs, body[-1])
        sizes[s] = (img.addrs[j + 1] if j + 1 < len(img.addrs) else body[-1] + 1) - s
    return sizes, vt


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--work", required=True)
    ap.add_argument("--ls3df", default=r"H:\HD2_Unmodified\LS3DF.dll")
    ap.add_argument("--ls3drf", default=r"H:\HD2_Unmodified\LS3DRF.dll")
    args = ap.parse_args()
    os.makedirs(args.work, exist_ok=True)

    F = DllImage(args.ls3df, args.work, "f")
    R = DllImage(args.ls3drf, args.work, "rf")
    fsize, fvt = bounds(F, ghidra_functions("LS3DF.dll", args.work))
    rsize, rvt = bounds(R, ghidra_functions("LS3DRF.dll", args.work))
    F.starts, R.starts = set(fsize), set(rsize)

    cache = {}

    def norm(img, a, sizes):
        key = (img.tag, a)
        if key not in cache:
            cache[key] = normalize(img, a, sizes[a], {}) if a in sizes else None
        return cache[key]

    code = {}            # LS3DF -> LS3DRF
    inv = {}
    source = {}
    conflicts = []

    def pair(c, d, why):
        if c in code or d in inv:
            if code.get(c) != d:
                conflicts.append((c, d, why, code.get(c), inv.get(d)))
            return False
        if c not in fsize or d not in rsize:
            return False
        code[c], inv[d], source[c] = d, c, why
        return True

    fe, re_ = exports(F), exports(R)
    for name, d in re_.items():
        if name in fe:
            pair(fe[name], d, "export")
    rf_marks, f_marks = port_marks()
    for d, (c, where) in sorted(rf_marks.items()):
        if c is not None:
            pair(c, d, "mark")

    votes = collections.defaultdict(collections.Counter)    # LS3DF data -> LS3DRF data

    def shape(img, a, sizes):
        n = norm(img, a, sizes)
        return tuple((x[0], x[1]) for x in n[:60]) if n else ("?", a)

    def grow(c, d):
        A, B = norm(F, c, fsize), norm(R, d, rsize)
        if not A or not B:
            return 0
        ka = [(x[0], x[1]) for x in A]
        kb = [(x[0], x[1]) for x in B]
        sm = difflib.SequenceMatcher(None, ka, kb, autojunk=False)
        new = 0
        for tag, i1, i2, j1, j2 in sm.get_opcodes():
            if tag != "equal":
                continue
            for k in range(i2 - i1):
                ta, tb = A[i1 + k][2], B[j1 + k][2]
                if len(ta) != len(tb):
                    continue
                for x, y in zip(ta, tb):
                    if x[0] == "C" and y[0] == "C":
                        new += pair(x[1], y[1], "call")
                    elif x[0] == "D" and y[0] == "D":
                        votes[x[1]][y[1]] += 1
        return new

    done = set()
    vt_done = set()
    vt_seen = []
    while True:
        new = 0
        for c, d in list(code.items()):
            if (c, d) not in done:
                done.add((c, d))
                new += grow(c, d)
        # Vtables: a voted data pair that is a vtable on both sides, slot by slot (aligned by the
        # slots' code: LS3DRF's classes can lack a method).
        for a, cnt in list(votes.items()):
            b = cnt.most_common(1)[0][0]
            if (a, b) in vt_done or a not in fvt or b not in rvt:
                continue
            vt_done.add((a, b))
            ra, rb = fvt[a], rvt[b]
            vt_seen.append((a, b, len(ra), len(rb)))
            fa = [shape(F, x, fsize) for x in ra]
            fb = [shape(R, y, rsize) for y in rb]
            sm = difflib.SequenceMatcher(None, fa, fb, autojunk=False)
            for tag, i1, i2, j1, j2 in sm.get_opcodes():
                if tag == "equal" or (tag == "replace" and i2 - i1 == j2 - j1):
                    for k in range(i2 - i1):
                        new += pair(ra[i1 + k], rb[j1 + k], "vtable")
        if not new:
            break

    data = {a: cnt.most_common(1)[0][0] for a, cnt in votes.items()}

    def verdict(c, d):
        A, B = norm(F, c, fsize), norm(R, d, rsize)
        if not A or not B:
            return "unread", ""
        if len(A) != len(B):
            return "code", "length %d / %d" % (len(A), len(B))
        kinds = set()
        first = ""
        for i, (x, y) in enumerate(zip(A, B)):
            if x[0] != y[0] or x[1] != y[1] or len(x[2]) != len(y[2]):
                return "code", "ins %d: %s %s / %s %s" % (i, x[0], x[1], y[0], y[1])
            for s, t in zip(x[2], y[2]):
                if s[0] != t[0]:
                    return "code", "ins %d: token %s / %s" % (i, s, t)
                if s[0] == "C" and code.get(s[1]) != t[1]:
                    kinds.add("callee")
                    first = first or "ins %d: call %08x -> %08x (map %s)" % (
                        i, s[1], t[1], "%08x" % code[s[1]] if s[1] in code else "none")
                elif s[0] == "D":
                    ok = data.get(s[1]) == t[1]
                    if F.section(s[1]) == ".rdata" and R.section(t[1]) == ".rdata":
                        ok = ok or F.read(s[1], 8) == R.read(t[1], 8)
                    if not ok:
                        kinds.add("data")
                        first = first or "ins %d: data %08x / %08x" % (i, s[1], t[1])
                elif s[0] in ("N", "I", "L", "T", "X") and s[1] != t[1]:
                    if s[0] == "N":
                        kinds.add("offsets")
                        first = first or "ins %d: %s %s: %#x / %#x" % (i, x[0], x[1], s[1], t[1])
                    elif s[0] != "T":
                        return "code", "ins %d: %s / %s" % (i, s, t)
        for k in ("callee", "data", "offsets"):
            if k in kinds:
                return k, first
        return "same", ""

    out = []
    for d in sorted(rsize):
        c = inv.get(d)
        v, why = verdict(c, d) if c else ("unpaired", "")
        mark = rf_marks.get(d)
        out.append({
            "ls3drf": "%08x" % d, "size": rsize[d], "ls3df": "%08x" % c if c else None,
            "how": source.get(c), "verdict": v, "first": why,
            "port": ("LS3DRF " + mark[1]) if mark else (("LS3DF " + f_marks[c]) if c and c in f_marks else None),
        })
    json.dump(out, open(os.path.join(args.work, "ls3drf_pairs.json"), "w"), indent=1)
    with open(os.path.join(args.work, "ls3drf_pairs.txt"), "w") as f:
        for e in out:
            f.write("%s %6s %s %-8s %-8s %-40s %s\n" % (e["ls3drf"], e["size"], e["ls3df"] or "--------",
                                                     e["how"] or "-", e["verdict"], e["port"] or "-", e["first"]))
    cnt = collections.Counter(e["verdict"] for e in out)
    by = collections.Counter((e["verdict"], (e["port"] or "none").split()[0]) for e in out)
    print("LS3DRF functions", len(out), "paired", sum(1 for e in out if e["ls3df"]), dict(cnt))
    print("verdict x port mark:", dict(sorted(by.items())))
    print("vtable-like data pairs", len(vt_seen), "equal length", sum(1 for x in vt_seen if x[2] == x[3]))
    for x in vt_seen:
        if x[2] != x[3]:
            print("  vtable %08x (%d) / %08x (%d)" % (x[0], x[2], x[1], x[3]))
    with open(os.path.join(args.work, "ls3drf_conflicts.txt"), "w") as f:
        for x in conflicts:
            f.write("LS3DF %08x LS3DRF %08x (%s) has %s / %s\n" % (
                x[0], x[1], x[2], "%08x" % x[3] if x[3] else "-", "%08x" % x[4] if x[4] else "-"))
    print("conflicts", len(conflicts))
    for x in conflicts[:15]:
        print("  conflict LS3DF %08x LS3DRF %08x (%s) has %s / %s" % (
            x[0], x[1], x[2], "%08x" % x[3] if x[3] else "-", "%08x" % x[4] if x[4] else "-"))


if __name__ == "__main__":
    main()
