"""Compares the client's and the dedicated server's original functions, pair by pair.

The server is the client's game code compiled again with server branches. A function of the port that
the client's suites test also counts as tested on the server when the server's original is the same as
the client's. This tool decides that for each pair of the address map.

Pairs: the `0x00XXXXXX (DS 0x00YYYYYY)` marks of src/ (the seeds), then every call of a matched pair
(grown until nothing new is learned). Both exes are disassembled with objdump; the server's function
bounds come from Ghidra (its incremental-link thunks resolved), the client's from _re/index.json.

Normalized compare, instruction by instruction:
  - jumps inside the function: the target's instruction index;
  - calls and code addresses: through the pair map (an unknown pair is learned from a matched function);
  - globals (.data / .rdata): through a data map learned by votes from the matched functions; read-only
    data's bytes compared too (floats, strings);
  - imports: by DLL and name (LS3DF.dll and LS3DRF.dll are one engine).

Verdicts: same; offsets (only small numbers differ: member offsets, vtable slots, stack frame);
callee (a call goes to another function than the map pairs); data (a global differs from the map or
read-only data's bytes differ); code (the instructions differ); length (instruction counts differ).

Usage: python ds_compare.py [--work DIR] [--client EXE] [--server EXE]
Writes DIR/ds_pairs.json (every pair, its verdict and first difference) and DIR/ds_pairs.txt.
"""
import argparse
import bisect
import collections
import json
import os
import re
import struct
import subprocess
import sys
import urllib.request

RE_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REPO = os.path.dirname(RE_DIR)
OBJDUMP = r"C:\nim-2.2.6\dist\mingw32\bin\objdump.exe"
HEX = re.compile(r"0x[0-9a-f]+")
MARK = re.compile(r"(0x[0-9a-fA-F]{8})\s*\(DS (0x[0-9a-fA-F]+)(?:\s*/\s*DS (0x[0-9a-fA-F]+))?\)")


class Image:
    def __init__(self, path, work, tag):
        self.path, self.tag = path, tag
        self.data = open(path, "rb").read()
        pe = struct.unpack_from("<I", self.data, 0x3C)[0]
        nsec = struct.unpack_from("<H", self.data, pe + 6)[0]
        opt = struct.unpack_from("<H", self.data, pe + 20)[0]
        self.base = struct.unpack_from("<I", self.data, pe + 24 + 28)[0]
        self.sections = []
        off = pe + 24 + opt
        for i in range(nsec):
            name = self.data[off:off + 8].rstrip(b"\0").decode()
            vsize, va, rsize, raw = struct.unpack_from("<IIII", self.data, off + 8)
            self.sections.append((name, self.base + va, self.base + va + max(vsize, rsize), raw, rsize))
            off += 40
        asm = os.path.join(work, tag + ".asm")
        if not os.path.exists(asm):
            with open(asm, "w") as f:
                subprocess.run([OBJDUMP, "-d", "-M", "intel", "--no-show-raw-insn", "-j", ".text", path],
                               stdout=f, check=True)
        self.addrs, self.ins = [], {}
        line_re = re.compile(r"^\s+([0-9a-f]+):\t(\S+)\s*(.*)$")
        for line in open(asm):
            m = line_re.match(line)
            if m:
                a = int(m.group(1), 16)
                ops = m.group(3).split("#")[0].strip()
                self.addrs.append(a)
                self.ins[a] = (m.group(2), ops)
        p = os.path.join(work, tag + ".p")
        if not os.path.exists(p):
            with open(p, "w") as f:
                subprocess.run([OBJDUMP, "-p", path], stdout=f, check=True)
        self.imports = self._imports(open(p).read())

    def _imports(self, text):
        out = {}
        for block in re.split(r"\n\s*\n", text):
            m = re.search(r"DLL Name: (\S+)", block)
            if not m:
                continue
            head = re.findall(r"^\s*([0-9a-f]{8})\t([0-9a-f]{8}) ([0-9a-f]{8}) ([0-9a-f]{8}) ([0-9a-f]{8}) ([0-9a-f]{8})",
                              text[:text.find(block)], re.M)
            if not head:
                continue
            first_thunk = int(head[-1][5], 16)
            dll = m.group(1).upper().replace("LS3DRF.DLL", "LS3D").replace("LS3DF.DLL", "LS3D")
            entries = re.findall(r"^\t([0-9a-f]+)\t\s*(\d+)\s+(\S+)", block, re.M)
            for i, (_, ordinal, name) in enumerate(entries):
                out[self.base + first_thunk + 4 * i] = dll + ":" + (name if name != "<none>" else "#" + ordinal)
        return out

    def section(self, a):
        for name, lo, hi, raw, rsize in self.sections:
            if lo <= a < hi:
                return name
        return None

    def read(self, a, n):
        for name, lo, hi, raw, rsize in self.sections:
            if lo <= a < hi:
                o = a - lo
                return self.data[raw + o: raw + min(o + n, rsize)]
        return b""

    def resync(self, start, size):
        """objdump's sweep of the whole .text lost step at `start` (data between functions): the range again,
        disassembled from `start` itself."""
        out = subprocess.run([OBJDUMP, "-d", "-M", "intel", "--no-show-raw-insn", "-j", ".text",
                              "--start-address=0x%x" % start, "--stop-address=0x%x" % (start + size), self.path],
                             capture_output=True, text=True).stdout
        line_re = re.compile(r"^\s+([0-9a-f]+):\t(\S+)\s*(.*)$")
        new = {}
        for line in out.splitlines():
            m = line_re.match(line)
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

    def body(self, start, size):
        i = bisect.bisect_left(self.addrs, start)
        if size and (i >= len(self.addrs) or self.addrs[i] != start) and self.section(start) == ".text":
            self.resync(start, size)
            i = bisect.bisect_left(self.addrs, start)
        out = []
        while i < len(self.addrs) and self.addrs[i] < start + size:
            out.append(self.addrs[i])
            i += 1
        return out


BRANCH = re.compile(r"^(j\w+|call|loop\w*)$")


def normalize(img, start, size, thunks):
    """The function as (mnemonic, ops with placeholders, [tokens])."""
    body = img.body(start, size)
    if not body or body[0] != start:
        return None
    index = {a: i for i, a in enumerate(body)}
    out = []
    for a in body:
        mnem, ops = img.ins[a]
        toks = []

        def sub(m):
            v = int(m.group(0), 16)
            if BRANCH.match(mnem) and ops.startswith("0x"):
                # (A recursive call is a call on both sides: the server's goes through its thunk.)
                if start <= v < start + size and v in index and not (mnem == "call" and v == start):
                    toks.append(("L", index[v]))
                    return "@"
                v = thunks.get(v, v)
                toks.append(("C", v))
                return "@"
            if v in img.imports:
                toks.append(("I", img.imports[v]))
                return "@"
            in_mem = ops[:m.start()].count("[") > ops[:m.start()].count("]")
            if v >= 0x10000 and v & 0xFFF == 0 and not in_mem and v not in getattr(img, "starts", ()) and \
                    img.section(v) not in (".rdata", ".data", ".tls", ".idata", ".bss"):
                # A round immediate (or eax,0x604000: flags; push 0x820000): a constant, not an address
                # (unless a function starts there: push 0x678000, a callback).
                return m.group(0)
            sec = img.section(v)
            if sec == ".text":
                if start <= v < start + size or (in_mem and start <= v < start + size + 0x400):
                    # A jump table or index bytes in the function itself or right after it: where.
                    toks.append(("T", v - start))
                    return "@"
                b = img.read(v, 6)
                if len(b) == 6 and b[0] == 0xB8 and b[5] == 0xE9:
                    # An exception handler's stub (mov eax,funcinfo; jmp __CxxFrameHandler).
                    toks.append(("H", 0))
                    return "@"
                toks.append(("C", thunks.get(v, v)))
                return "@"
            if sec in (".rdata", ".data", ".tls", ".idata", ".bss"):
                toks.append(("D", v))
                return "@"
            if sec is not None:
                toks.append(("X", sec))
                return "@"
            if v < 0x10000:
                toks.append(("N", v))
                return "#"
            return m.group(0)

        ops2 = HEX.sub(sub, ops)
        out.append((mnem, ops2, toks))
    return out


ROLE_CLIENT, ROLE_SERVER = 0x00982100, 0x009DC9FC     # g_gameRole


def hunks(A, B, cl, ds, code):
    """What the client has and the server has not, and the reverse (aligned on normalized lines)."""
    import difflib
    inv = {}
    for k, v in code.items():
        inv.setdefault(v, k)

    def key(ins, side):
        mnem, ops, toks = ins
        out = [mnem, ops]
        for t in toks:
            if t[0] == "C":
                out.append("C%08x" % (t[1] if side == "c" else inv.get(t[1], 0xFFFF0000 | (t[1] & 0xFFFF))))
            elif t[0] == "D":
                out.append("D")
            elif t[0] == "L":
                out.append("L")
            else:
                out.append(str(t[1]))
        return " ".join(out)

    ka = [key(x, "c") for x in A]
    kb = [key(x, "d") for x in B]
    sm = difflib.SequenceMatcher(None, ka, kb, autojunk=False)
    only_c, only_s, role_c, role_s, calls_s, calls_c = 0, 0, 0, 0, set(), set()
    nh = 0
    for tag, i1, i2, j1, j2 in sm.get_opcodes():
        if tag == "equal":
            continue
        nh += 1
        only_c += i2 - i1
        only_s += j2 - j1
        for x in A[i1:i2]:
            if ("D", ROLE_CLIENT) in x[2]:
                role_c += 1
            for t in x[2]:
                if t[0] in ("C", "I") and x[0] == "call":
                    calls_c.add("%08x" % t[1] if t[0] == "C" else t[1])
        for x in B[j1:j2]:
            if ("D", ROLE_SERVER) in x[2]:
                role_s += 1
            for t in x[2]:
                if t[0] in ("C", "I") and x[0] == "call":
                    calls_s.add(("%08x" % t[1]) if t[0] == "C" else t[1])
    return {"ratio": round(sm.ratio(), 3), "hunks": nh, "client_only": only_c, "server_only": only_s,
            "client_role_reads": role_c, "server_role_reads": role_s,
            "client_only_calls": sorted(calls_c)[:20], "server_only_calls": sorted(calls_s)[:20]}


def load_marks():
    pairs = {}
    for root, dirs, files in os.walk(os.path.join(REPO, "src")):
        dirs.sort()             # (a fixed order: the first pairs seed the rounds' learning order)
        if "tier1" in root:
            continue
        for fn in sorted(files):
            if not fn.endswith((".cpp", ".h", ".inc")):
                continue
            path = os.path.join(root, fn)
            for ln, line in enumerate(open(path, encoding="utf-8", errors="replace"), 1):
                for m in MARK.finditer(line):
                    c = int(m.group(1), 16)
                    for g in (2, 3):
                        if m.group(g):
                            pairs.setdefault(c, [])
                            d = int(m.group(g), 16)
                            if d not in pairs[c]:
                                pairs[c].append(d)
    return pairs


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--work", default=r"T:\mutwork\ds0")
    ap.add_argument("--client", default=r"H:\Other HD2 Files\HD2_SabreSquadron_unpacked.exe")
    ap.add_argument("--server", default=r"H:\Other HD2 Files\HD2DS_SabreSquadron.exe")
    args = ap.parse_args()
    os.makedirs(args.work, exist_ok=True)

    cl = Image(args.client, args.work, "cl")
    ds = Image(args.server, args.work, "ds")
    index = json.load(open(os.path.join(RE_DIR, "index.json")))
    csize = {int(k, 16): v["size"] for k, v in index.items()}
    cname = {int(k, 16): v["name"] for k, v in index.items()}

    fl = os.path.join(args.work, "ds_funcs.json")
    if not os.path.exists(fl):
        q = "http://127.0.0.1:8089/find_functions?limit=0&program=HD2DS_SabreSquadron.exe"
        open(fl, "w").write(urllib.request.urlopen(q, timeout=300).read().decode())
    dfuncs = json.load(open(fl))["functions"]
    sl = os.path.join(args.work, "ds_sizes.json")
    if not os.path.exists(sl):
        import concurrent.futures

        def fetch(chunk):
            q = ("http://127.0.0.1:8089/get_functions?fields=signature&program=HD2DS_SabreSquadron.exe&functions=" +
                 ",".join("0x" + a for a in chunk))
            r = json.loads(urllib.request.urlopen(q, timeout=300).read().decode())
            return {k[2:].rjust(8, "0"): v.get("size") for k, v in r["functions"].items()}
        real = [f["address"] for f in dfuncs if not f["is_thunk"]]
        sizes = {}
        with concurrent.futures.ThreadPoolExecutor(6) as ex:
            for part in ex.map(fetch, [real[i:i + 20] for i in range(0, len(real), 20)]):
                sizes.update(part)
        json.dump(sizes, open(sl, "w"))
    dsizes = {int(k, 16): v for k, v in json.load(open(sl)).items()}
    cl.starts, ds.starts = set(csize), set(dsizes)
    # The server's incremental-link thunks: a lone JMP to the function.
    # The table runs from the image's start to the first real function (0x41a010), not all marked by Ghidra.
    thunks = {}
    first_real = min(int(f["address"], 16) for f in dfuncs if not f["is_thunk"])
    for a in ds.addrs:
        if a >= first_real:
            break
        ins = ds.ins[a]
        if ins[0] == "jmp" and ins[1].startswith("0x"):
            thunks[a] = int(ins[1], 16)
    for f in dfuncs:
        if f["is_thunk"]:
            a = int(f["address"], 16)
            ins = ds.ins.get(a)
            if ins and ins[0] == "jmp" and ins[1].startswith("0x"):
                thunks[a] = int(ins[1], 16)

    # Every function of the incremental link has an ILT thunk: a thunk's target Ghidra made no function at
    # is a function too (most of them unreferenced, kept by the incremental link), as far as the next start
    # less its padding.
    ilt = {t for a, t in thunks.items() if a < first_real and ds.section(t) == ".text"}
    known_d = sorted(set(dsizes) | ilt)
    ghidra_d = sorted(dsizes)
    extra = {}
    for t in sorted(ilt):
        if t in dsizes:
            continue
        g = bisect.bisect_right(ghidra_d, t) - 1
        if g >= 0 and t < ghidra_d[g] + (dsizes[ghidra_d[g]] or 0):
            continue            # inside a function Ghidra measured
        k = bisect.bisect_right(known_d, t)
        end = known_d[k] if k < len(known_d) else t + 1
        body = ds.body(t, end - t)
        # (Padding ends it: a static object's initializer that follows has no thunk, the C library's table names it.)
        cut = next((k for k, a in enumerate(body) if ds.ins[a][0] == "int3"), len(body))
        del body[cut:]
        while body and ds.ins[body[-1]][0] in ("int3", "nop"):
            body.pop()
        if body and body[0] == t:
            i = bisect.bisect_left(ds.addrs, body[-1])
            stop = ds.addrs[i + 1] if i + 1 < len(ds.addrs) else body[-1] + 1
            extra[t] = stop - t
    dsizes.update(extra)
    ds.starts |= set(extra)
    # Referenced: a call, jump or immediate operand naming the function or its thunk, or a word in the data.
    named = collections.Counter()
    for a in ds.addrs:
        if a < first_real:
            continue
        for h in HEX.findall(ds.ins[a][1]):
            named[int(h, 16)] += 1
    for name, lo, hi, raw, rsize in ds.sections:
        if name in (".rdata", ".data"):
            blob = ds.data[raw:raw + rsize]
            for k in range(0, len(blob) - 3, 4):
                named[struct.unpack_from("<I", blob, k)[0]] += 1
    via = collections.defaultdict(list)
    for a, t in thunks.items():
        via[t].append(a)
    unreferenced = sorted(d for d in dsizes if d < 0x007E0000 and not named.get(d) and
                          not any(named.get(a) for a in via.get(d, ())))
    json.dump({"extra": {"%08x" % k: v for k, v in sorted(extra.items())},
               "unreferenced": ["%08x" % d for d in unreferenced]},
              open(os.path.join(args.work, "ds_extra.json"), "w"), indent=1)
    unref_set = set(unreferenced)
    print("ILT functions Ghidra lacks", len(extra), "unreferenced server functions", len(unreferenced),
          file=sys.stderr)

    marks = load_marks()
    code = {}            # client -> server, the accepted map
    source = {}          # client -> "mark" / "learned"
    multi = {}
    for c, ds_list in sorted(marks.items()):
        code[c] = thunks.get(ds_list[0], ds_list[0])
        source[c] = "mark"
        if len(ds_list) > 1:
            multi[c] = ds_list
    # A marked client function Ghidra made no function at (reached only through a pointer, or a
    # tail of another): as many instructions as its server copy, unless a known function starts
    # in the way.
    known = sorted(csize)
    for c, ds_list in sorted(marks.items()):
        d = code[c]
        if c in csize or d not in dsizes:
            continue
        n = len(ds.body(d, dsizes[d]))
        body = cl.body(c, 1)
        i = bisect.bisect_left(cl.addrs, c)
        if not n or not body or i + n > len(cl.addrs):
            continue
        end = cl.addrs[i + n] if i + n < len(cl.addrs) else cl.addrs[-1] + 1
        k = bisect.bisect_right(known, c)
        if k < len(known) and known[k] < end:
            end = known[k]
        csize[c] = end - c
        cname[c] = ""
        cl.starts.add(c)

    cache_c, cache_d = {}, {}

    def norm_c(c):
        if c not in cache_c:
            cache_c[c] = normalize(cl, c, csize[c], {}) if c in csize else None
        return cache_c[c]

    # A server address Ghidra made no function at: as many instructions as the client's, ended at the
    # first RET past them if the stream runs on (the verdict then says how it compares).
    guessed = set()

    def server_size(d, c):
        # (An ILT function Ghidra lacks runs on to the next start, past a jump table: paired, it is sized by
        # its client like an address without a function.)
        if d in dsizes and (d not in extra or not c):
            return dsizes[d]
        A = norm_c(c)
        i = bisect.bisect_left(ds.addrs, d)
        if not A or i >= len(ds.addrs) or ds.addrs[i] != d:
            return dsizes.get(d)
        j = min(i + len(A) - 1, len(ds.addrs) - 1)
        guessed.add(d)
        end = ds.addrs[j + 1] if j + 1 < len(ds.addrs) else ds.addrs[j] + 1
        return end - d

    pair_of = {}

    def norm_d(d):
        key = (d, pair_of.get(d, 0)) if d in extra else d
        if key not in cache_d:
            size = server_size(d, pair_of.get(d, 0))
            cache_d[key] = normalize(ds, d, size, thunks) if size else None
            if size and (d not in dsizes or d in extra):
                dsizes[d] = size
        return cache_d[key]

    cstarts = sorted(csize)
    dstarts = sorted(set(dsizes))

    def extended(img, start, count, starts, th=None):
        """The stream at `start` normalized over `count` instructions, or None if that runs into
        the next known function."""
        i = bisect.bisect_left(img.addrs, start)
        if i + count > len(img.addrs):
            return None
        end = img.addrs[i + count] if i + count < len(img.addrs) else img.addrs[-1] + 1
        k = bisect.bisect_right(starts, start)
        if k < len(starts) and starts[k] < end:
            return None
        out = normalize(img, start, end - start, th or {})
        return out if out is not None and len(out) == count else None

    def structure(c, d):
        """('length'|'code'|'offsets'|None, first index, tokens pairs) for the pair's instruction streams."""
        pair_of.setdefault(d, c)
        A, B = norm_c(c), norm_d(d)
        if A is None or B is None:
            return "missing", 0, []
        if len(A) != len(B):
            n = min(len(A), len(B))
            first = next((i for i in range(n) if A[i][0] != B[i][0]), n)
            if first < n:
                return "length", first, []
            # One is a prefix of the other: Ghidra measured a size short (a body past a jump
            # table or a far exit). Run the short one on as far as the other, unless a known
            # function starts in the way.
            if len(A) < len(B):
                A2 = extended(cl, c, len(B), cstarts)
                if A2 is None:
                    return "length", first, []
                A = A2
            else:
                B2 = extended(ds, d, len(A), dstarts, thunks)
                if B2 is None:
                    return "length", first, []
                B = B2
        tokpairs, offsets_at = [], None
        for i, (x, y) in enumerate(zip(A, B)):
            if x[0] != y[0] or len(x[2]) != len(y[2]):
                return "code", i, []
            if x[1] != y[1]:
                # Only literal numbers differ (member offsets, slots, frame sizes)?
                sx = re.sub(r"\b\d+\b|0x[0-9a-f]+", "n", x[1])
                sy = re.sub(r"\b\d+\b|0x[0-9a-f]+", "n", y[1])
                if sx != sy:
                    return "code", i, []
                if offsets_at is None:
                    offsets_at = i
            for tx, ty in zip(x[2], y[2]):
                if tx[0] != ty[0]:
                    return "code", i, []
                if tx[0] in ("N", "T") and tx[1] != ty[1]:
                    if offsets_at is None:
                        offsets_at = i
                    continue
                tokpairs.append((i, tx, ty))
        return ("offsets" if offsets_at is not None else None), (offsets_at or 0), tokpairs

    def fingerprint(ins):
        # (The tuple itself, not its hash(): string hashes change from run to run.)
        return tuple((x[0], x[1], tuple(t if t[0] in ("L", "N", "I") else (t[0],) for t in x[2])) for x in ins)

    def fingerprint_pass():
        """Unpaired functions of 8 instructions or more whose fingerprint is unique on both sides.
        A live server function wins; an unreferenced one (a dead copy the incremental link kept) pairs
        only when no live one matches and it is the only one (the client's copy may be live: RemovePlayer).
        A pair learned from a stretch that only aligns by shape (its own verdict length or code) is weak: its client
        and server functions take part too, and a unique match replaces it (BindSkeleton, 3,501 bytes, had learned
        FindHeadDummy's 30-byte server copy first; which came first depended on the marks)."""
        weak = {c for c, d in code.items() if source.get(c) == "learned" and c in csize and
                structure(c, d)[0] in ("length", "code", "missing")}
        taken = {d for c, d in code.items() if c not in weak}
        holders = collections.defaultdict(list)
        for c in sorted(weak):
            holders[code[c]].append(c)
        fc, fd, fu = collections.defaultdict(list), collections.defaultdict(list), collections.defaultdict(list)
        for c in sorted(csize):
            if (c not in code or c in weak) and c < 0x0080F000:
                A = norm_c(c)
                if A and len(A) >= 8:
                    fc[fingerprint(A)].append(c)
        for d in sorted(dsizes):
            if d not in taken and d not in guessed:
                B = norm_d(d)
                if B and len(B) >= 8:
                    (fu if d in unref_set else fd)[fingerprint(B)].append(d)
        n = 0
        for h, cs in fc.items():
            ds_ = fd.get(h) or fu.get(h)
            if len(cs) == 1 and ds_ and len(ds_) == 1:
                if code.get(cs[0]) == ds_[0]:
                    continue        # (a weak pair the fingerprint confirms)
                for other in holders.get(ds_[0], ()):
                    if other != cs[0] and code.get(other) == ds_[0] and source.get(other) == "learned":
                        del code[other]
                code[cs[0]] = ds_[0]
                source[cs[0]] = "unique"
                n += 1
        print("fingerprint pairs", n, file=sys.stderr)
        return n

    # Grow the code map and vote the data map.
    data_votes = collections.defaultdict(collections.Counter)
    for rnd in range(60):
        new = {}
        # Calls learned from stretches of differing functions that only align by shape: voted, and not a
        # server function another client function already has (a call the server left out shifts the
        # stretch onto its neighbour), unless the server's is a stub of 5 bytes or less (a RET) (the linker folds
        # the server's emptied functions into one).
        block_votes = collections.defaultdict(collections.Counter)
        data_votes.clear()
        for c, d in list(code.items()):
            if c not in csize:
                continue
            kind, first, tps = structure(c, d)
            if kind in ("length", "code"):
                # Learn from the stretches that align (calls and globals as placeholders), 4 or more lines.
                import difflib
                A, B = norm_c(c), norm_d(d)
                ka = [x[0] + " " + x[1] + " " + "".join(t[0] for t in x[2]) for x in A]
                kb = [x[0] + " " + x[1] + " " + "".join(t[0] for t in x[2]) for x in B]
                sm = difflib.SequenceMatcher(None, ka, kb, autojunk=False)
                for i1, j1, n in sm.get_matching_blocks():
                    if n < 4:
                        continue
                    for x, y in zip(A[i1:i1 + n], B[j1:j1 + n]):
                        for tx, ty in zip(x[2], y[2]):
                            if tx[0] == "C" and tx[1] not in code:
                                block_votes[tx[1]][ty[1]] += 1
                continue
            if kind not in (None, "offsets"):
                continue
            for i, tx, ty in tps:
                if tx[0] == "C":
                    if tx[1] not in code and tx[1] not in new:
                        new[tx[1]] = ty[1]
                elif tx[0] == "D":
                    data_votes[tx[1]][ty[1]] += 1
        # Vtables: the slots of a voted read-only pair whose words are code on both sides.
        for cx, v in data_votes.items():
            dx = v.most_common(1)[0][0]
            if cl.section(cx) != ".rdata" or ds.section(dx) != ".rdata":
                continue
            for k in range(0, 256, 4):
                bx, by = cl.read(cx + k, 4), ds.read(dx + k, 4)
                if len(bx) < 4 or len(by) < 4:
                    break
                a, b = struct.unpack("<I", bx)[0], struct.unpack("<I", by)[0]
                if cl.section(a) != ".text" or ds.section(b) != ".text":
                    break
                b = thunks.get(b, b)
                if a not in code and a not in new:
                    new[a] = b
        taken_now = set(code.values()) | set(new.values())
        for c, votes in sorted(block_votes.items()):
            if c in new:
                continue
            d, n = votes.most_common(1)[0]
            if n * 2 <= sum(votes.values()):
                continue
            if d in taken_now and not (dsizes.get(d) or 99) <= 5:
                continue
            new[c] = d
            taken_now.add(d)
        added = 0
        for c, d in new.items():
            code[c] = d
            source[c] = "learned"
            added += 1
        print("round", rnd, "pairs", len(code), "learned", added, file=sys.stderr)
        if not added and not fingerprint_pass():
            break
    # A server function more than a stub that one client function matches (same or offsets) belongs to that one:
    # the others that learned it lost step (a call the server left out); they go back to unpaired.
    claim = collections.defaultdict(list)
    for c, d in code.items():
        if c in csize and source.get(c) != "mark":
            claim[d].append(c)
    dropped = 0
    for d, cs in claim.items():
        if len(cs) < 2 or (dsizes.get(d) or 99) <= 5:
            continue
        exact = [c for c in cs if structure(c, d)[0] in (None, "offsets")]
        if len(exact) == 1:
            for c in cs:
                if c != exact[0]:
                    del code[c]
                    dropped += 1
    print("lost-step pairs dropped", dropped, file=sys.stderr)

    def ret_pops(ins):
        """The bytes its RETs pop (its stack arguments): a set, empty without a RET."""
        return {tuple(t[1] for t in x[2]) for x in ins or () if x[0] == "ret"}

    # By position: link order is the same, so a gap between two paired neighbours that holds as many
    # unpaired functions on both sides (at most 6) pairs them in order. Not verified: the verdict says.
    dreal_sorted = sorted(a for a in dsizes if a not in guessed and a < 0x007E0000)
    taken = set(code.values())
    pairs_sorted = sorted((c, d) for c, d in code.items() if c in csize and d in dsizes and c < 0x007E0000)
    ckeys = sorted(c for c in csize if c < 0x007E0000)
    npos = 0
    for (c1, d1), (c2, d2) in zip(pairs_sorted, pairs_sorted[1:]):
        if d2 <= d1:
            continue
        cs = [c for c in ckeys[bisect.bisect_right(ckeys, c1):bisect.bisect_left(ckeys, c2)] if c not in code]
        # (Not a function nothing names: the incremental link kept the server's, the client's link dropped its own.)
        gap = [d for d in dreal_sorted[bisect.bisect_right(dreal_sorted, d1):bisect.bisect_left(dreal_sorted, d2)]
               if d not in taken]
        dd = [d for d in gap if d not in unref_set]
        if not cs or len(cs) > 8:
            continue
        # (A dead server copy still pairs when it is the same code: the client's copy may be live, and the server's
        # dead copy is then its only code. In order. Not by count: most dead copies in a gap are the server's emptied
        # versions, ReadTypedChars' 22 bytes, which the server-mode suites take for absent.)
        dead, last = [d for d in gap if d in unref_set], -1
        for c in list(cs):
            for j in range(last + 1, len(dead)):
                if structure(c, dead[j])[0] in (None, "offsets"):
                    code[c] = dead[j]
                    source[c] = "position"
                    taken.add(dead[j])
                    npos += 1
                    cs.remove(c)
                    last = j
                    break
        if not cs or not dd or len(dd) > 8:
            continue
        # Exact matches first (the server may have dropped or added one in the gap: a client
        # GetSize paired with the server's copy of the function before it); they split the gap,
        # and each piece with as many on both sides pairs in order.
        anchors, last = [], -1
        for i, c in enumerate(cs):
            for j in range(last + 1, len(dd)):
                if structure(c, dd[j])[0] in (None, "offsets"):
                    anchors.append((i, j))
                    last = j
                    break
        bounds = [(-1, -1)] + anchors + [(len(cs), len(dd))]
        for (i0, j0), (i1, j1) in zip(bounds, bounds[1:]):
            if i1 < len(cs):
                pieces = [(cs[i1], dd[j1])]
            else:
                pieces = []
            sub_c, sub_d = cs[i0 + 1:i1], dd[j0 + 1:j1]
            if len(sub_c) == len(sub_d) and len(sub_c) <= 6:
                pieces += list(zip(sub_c, sub_d))
            for c, d in pieces:
                if ret_pops(norm_c(c)) and ret_pops(norm_d(d)) and ret_pops(norm_c(c)) != ret_pops(norm_d(d)):
                    continue        # (other arguments: DrawClouds, ret 4, on the server's lone ret)
                code[c] = d
                source[c] = "position"
                taken.add(d)
                npos += 1
    print("position pairs", npos, file=sys.stderr)
    data = {c: v.most_common(1)[0][0] for c, v in data_votes.items()}
    data_conflicts = {c: dict(v) for c, v in data_votes.items() if len(v) > 1}

    results = {}
    for c, d in sorted(code.items()):
        if c not in csize:
            continue            # a CRT helper or an unwind stub: mapped, not compared
        kind, first, tps = structure(c, d)
        detail = ""
        if kind in (None, "offsets"):
            for i, tx, ty in tps:
                if tx[0] == "C":
                    if code.get(tx[1]) != ty[1]:
                        kind, first, detail = "callee", i, "client %08x -> server %08x (map: %s)" % (
                            tx[1], ty[1], "%08x" % code[tx[1]] if tx[1] in code else "none")
                        break
                elif tx[0] == "D":
                    if data.get(tx[1]) != ty[1]:
                        kind, first, detail = "data", i, "client %08x -> server %08x (voted %s)" % (
                            tx[1], ty[1], "%08x" % data[tx[1]] if tx[1] in data else "none")
                        break
                    if cl.section(tx[1]) == ".rdata":
                        bx, by = cl.read(tx[1], 8), ds.read(ty[1], 8)
                        if bx != by:
                            wx = [struct.unpack_from("<I", bx, o)[0] for o in (0, 4)] if len(bx) == 8 else []
                            wy = [struct.unpack_from("<I", by, o)[0] for o in (0, 4)] if len(by) == 8 else []
                            okptr = all(a == b or
                                        (cl.section(a) == ".text" and code.get(a, b) == thunks.get(b, b)) or
                                        (cl.section(a) in (".rdata", ".data") and data.get(a, b) == b)
                                        for a, b in zip(wx, wy)) if wx and wy else False
                            if not okptr and bx[:4] != by[:4]:
                                kind, first, detail = "data", i, "read-only bytes at client %08x differ" % tx[1]
                                break
                elif tx[0] == "I":
                    if tx[1] != ty[1]:
                        kind, first, detail = "callee", i, "import %s -> %s" % (tx[1], ty[1])
                        break
                elif tx[0] == "L":
                    if tx[1] != ty[1]:
                        kind, first, detail = "code", i, "jump target"
                        break
                elif tx != ty:
                    kind, first, detail = "code", i, "%s vs %s" % (tx, ty)
                    break
        A, B = norm_c(c), norm_d(d)
        ia = cl.body(c, csize.get(c, 0))
        ib = ds.body(d, dsizes.get(d, 0))
        where = ""
        if kind and ia and ib and first < len(ia) and first < len(ib):
            where = "client %08x: %s %s | server %08x: %s %s" % (
                ia[first], *cl.ins[ia[first]], ib[first], *ds.ins[ib[first]])
        results["%08x" % c] = {
            "server": "%08x" % d, "name": cname.get(c, ""), "source": source[c],
            "verdict": kind or "same", "detail": detail, "where": where,
            "size": [csize.get(c), dsizes.get(d)], "ghidra_function": d not in guessed,
        }
        if kind in ("length", "code") and A and B:
            results["%08x" % c]["hunks"] = hunks(A, B, cl, ds, code)
        if c in multi:
            results["%08x" % c]["server_all"] = ["%08x" % x for x in multi[c]]

    json.dump({"pairs": results, "data_conflicts": {"%08x" % k: {"%08x" % a: n for a, n in v.items()}
                                                     for k, v in data_conflicts.items()},
               "data_map": {"%08x" % k: "%08x" % v for k, v in data.items()}},
              open(os.path.join(args.work, "ds_pairs.json"), "w"), indent=1)
    cnt = collections.Counter((r["source"], r["verdict"]) for r in results.values())
    with open(os.path.join(args.work, "ds_pairs.txt"), "w") as f:
        for (s, v), n in sorted(cnt.items()):
            f.write("%-8s %-8s %d\n" % (s, v, n))
            print("%-8s %-8s %d" % (s, v, n))
        print("data map", len(data), "conflicts", len(data_conflicts))


if __name__ == "__main__":
    main()
