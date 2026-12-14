"""Sorts every dedicated-server function into the review's groups (phase 0 of the server review).

Inputs (run these first): ds_compare.py (DIR/ds_pairs.json: the originals pair by pair) and ds_port_compare.py
(DIR/port/port_diff.json: the port's functions compiled as client and as server).

Groups:
  A   the same: the server's original matches the client's and the port compiles the same for both. The client's
      suites cover it.
  A2  layout only: the originals differ only in small numbers (LS3DRF's vtable slots, LS3D structures embedded in
      game objects, frame sizes). Covered as A once i3d.h / igraph.h's server slots are checked against LS3DRF.
  B   server version ported: the originals differ and the port's server build differs. Test against the server.
  C   suspect, no server version: the originals differ, the port compiles the same for both.
  C2  suspect, a server branch the original lacks: the originals match, the port's server build differs.
  D   server only, in src/: a (DS 0x...) mark with no client address.
  E   server functions with no pair (game code; the compiler's unwind stubs and the C library left out).
  F   stand-ins (hd2ds_sabresquadron/src/*_ds.cpp): what the server's own copy is.
  N   paired, not in src/ (not ported: the C library, STL, unported helpers): listed, not reviewed.

Usage: python ds_inventory.py [--work DIR]   writes DIR/ds_inventory.json and _re/DS_INVENTORY.md.
"""
import argparse
import bisect
import collections
import json
import os
import re

HERE = os.path.dirname(os.path.abspath(__file__))
RE_DIR = os.path.dirname(HERE)
ROOT = os.path.dirname(RE_DIR)


def client_part(comment):
    """A comment without its server addresses: "(DS 0x...)", "(DS 0x... / DS 0x...)"."""
    return re.sub(r"\(DS [^)]*\)|\bDS 0x[0-9a-fA-F]+", "", comment)


def src_marks():
    """client address -> files; server-only marks -> file; stand-in client addresses."""
    where, dsonly, stand = collections.defaultdict(set), {}, {}
    for base, tag in ((os.path.join(ROOT, "src"), "src"), (os.path.join(ROOT, "hd2ds_sabresquadron", "src"), "stand")):
        for root, _, files in os.walk(base):
            if "tier1" in root:
                continue
            for fn in files:
                if not fn.endswith((".cpp", ".h", ".inc")):
                    continue
                path = os.path.join(root, fn)
                rel = os.path.relpath(path, ROOT).replace(os.sep, "/")
                for line in open(path, errors="replace"):
                    if "//" not in line:
                        continue
                    comment = line.split("//", 1)[1]
                    for m in re.finditer(r"0x(00[4-8][0-9a-fA-F]{5})", client_part(comment)):
                        a = m.group(1).lower()
                        if tag == "stand":
                            stand[a] = rel
                        else:
                            where[a].add(rel)
                    for m in re.finditer(r"\(DS 0x([0-9a-fA-F]+)\)", comment):
                        before = comment[:m.start()]
                        if not re.search(r"0x[0-9a-fA-F]{8}\s*$", before) and tag == "src":
                            dsonly[m.group(1).lower().rjust(8, "0")] = rel
    return where, dsonly, stand


KEYWORDS = {"if", "while", "for", "switch", "return", "sizeof", "static_cast", "reinterpret_cast", "const_cast",
            "dynamic_cast", "defined", "decltype", "alignof", "offsetof", "assert", "static_assert"}
CLASS = re.compile(r"^\s*(?:template\s*<[^>]*>\s*)?(?:class|struct|union)\s+(?:LS3D_API\s+)?(?:alignas\s*\([^)]*\)\s+)?(\w+)(?![^;{]*;)")
QUAL = re.compile(r"((?:\w+::)+)(~?\w+)\s*\(")
CALLNAME = re.compile(r"(~?\b\w+)\s*\(")


def marked_names():
    """client address -> qualified function names, from the line each address mark is on (its class from the
    enclosing class block; a comment-only line takes the next line with code)."""
    out = collections.defaultdict(set)
    for root, _, files in os.walk(os.path.join(ROOT, "src")):
        if "tier1" in root:
            continue
        for fn in files:
            if not fn.endswith((".cpp", ".h", ".inc")):
                continue
            lines = open(os.path.join(root, fn), errors="replace").read().splitlines()
            stack, depth, pending, waiting = [], 0, None, []
            for i, line in enumerate(lines):
                code, _, comment = line.partition("//")
                m = CLASS.match(code)
                if m:
                    pending = m.group(1)
                addrs = [a.lower() for a in re.findall(r"0x(00[4-8][0-9a-fA-F]{5})", client_part(comment))]
                cls = stack[-1][0] if stack else None
                if code.strip():
                    name = None
                    if addrs and code.count(")") > code.count("("):
                        # The mark ends a declaration split over lines: name it from where it starts.
                        j, joined = i, code
                        while j > 0 and joined.count(")") > joined.count("(") and i - j < 6:
                            j -= 1
                            joined = lines[j].partition("//")[0] + " " + joined
                        if joined.count(")") <= joined.count("("):
                            code = joined
                    q = QUAL.search(code)
                    if q:
                        name = (q.group(1) + q.group(2))
                    else:
                        for c in CALLNAME.finditer(code):
                            if c.group(1).lstrip("~") not in KEYWORDS and not c.group(1).isdigit():
                                name = c.group(1)
                                break
                        if name and cls:
                            name = cls + "::" + name
                    for a in waiting + addrs:
                        if name:
                            out[a].add(name)
                    waiting = []
                elif addrs and comment.strip().startswith("0x"):
                    waiting = addrs     # a mark on its own line names the next line's function (not prose)
                for ch in code:
                    if ch == "{":
                        if pending:
                            stack.append((pending, depth))
                            pending = None
                        depth += 1
                    elif ch == "}":
                        depth -= 1
                        if stack and stack[-1][1] == depth:
                            stack.pop()
                if pending and code.rstrip().endswith(";"):
                    pending = None
    return out


def link_port(port, names):
    """client address -> port function keys, by name."""
    by_pretty = collections.defaultdict(list)
    by_last = collections.defaultdict(list)
    for k, r in port.items():
        p = r.get("pretty", "")
        by_pretty[p].append(k)
        by_last[p.split("::")[-1]].append(k)
    out = {}
    for a, ns in names.items():
        keys = []
        for n in ns:
            if n in by_pretty:
                keys += by_pretty[n]
                continue
            tail = [k for k in by_last.get(n.split("::")[-1], []) if port[k]["pretty"].endswith("::" + n) or
                    port[k]["pretty"] == n]
            if tail:
                keys += tail
            elif "::" not in n and len(by_last.get(n, [])) == 1:
                keys += by_last[n]
        keys = sorted(set(keys))
        if keys and len({port[k]["pretty"] for k in keys}) <= 2:   # more: a generic name (SaveGame), ambiguous
            out[a] = keys
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--work", default=r"T:\mutwork\ds0")
    args = ap.parse_args()
    pj = json.load(open(os.path.join(args.work, "ds_pairs.json")))
    pairs = pj["pairs"]
    port = json.load(open(os.path.join(args.work, "port", "port_diff.json")))
    dfuncs = json.load(open(os.path.join(args.work, "ds_funcs.json")))["functions"]
    dsizes = json.load(open(os.path.join(args.work, "ds_sizes.json")))
    # ILT targets Ghidra made no function at, and the functions nothing names (ds_compare.py).
    ex = json.load(open(os.path.join(args.work, "ds_extra.json")))
    dsizes.update(ex["extra"])
    dfuncs = dfuncs + [{"address": d, "name": "ILT_" + d, "is_thunk": False} for d in ex["extra"]]
    unreferenced = set(ex["unreferenced"])
    where, dsonly, stand = src_marks()

    # client address -> port functions (mangled): by the marked line's name, else by the definition lines' marks
    port_of = collections.defaultdict(list, link_port(port, marked_names()))
    for name, r in port.items():
        for a in r.get("marks", []):
            if a not in port_of:
                port_of[a].append(name)

    groups = collections.defaultdict(list)
    rows = {}
    for c, r in pairs.items():
        orig = r["verdict"]
        pv = [port[n]["verdict"] for n in port_of.get(c, [])]
        port_state = ("differs" if "differs" in pv or "server_only" in pv else
                      "same" if "same" in pv else
                      "client_only" if pv else "none")
        in_src = c in where
        if c in stand:
            g = "F"
        elif not in_src:
            g = "N"
        elif orig == "same":
            g = "C2" if port_state == "differs" else "A"
        elif orig == "offsets":
            g = "C2" if False else "A2"
        elif orig in ("callee", "data", "length", "code", "missing"):
            g = "B" if port_state == "differs" else "C"
        else:
            g = "C"
        row = {"server": r["server"], "name": r["name"], "orig": orig, "port": port_state,
               "files": sorted(where.get(c, [])), "source": r["source"], "group": g}
        if "hunks" in r:
            row["hunks"] = r["hunks"]
        if r.get("detail"):
            row["detail"] = r["detail"]
        if r.get("where"):
            row["where"] = r["where"]
        rows[c] = row
        groups[g].append(c)

    paired_d = {r["server"] for r in pairs.values()}
    server_to_client = {int(r["server"], 16): c for c, r in pairs.items()}
    by_server = sorted(server_to_client)
    for d, f in dsonly.items():
        groups["D"].append(d)
        rows["DS:" + d] = {"server": d, "files": [f], "group": "D", "size": dsizes.get(d)}
    for f in dfuncs:
        d = f["address"]
        if f["is_thunk"] or d in paired_d or d in dsonly:
            continue
        a = int(d, 16)
        if a >= 0x007E0000:
            continue        # the C library, unwind stubs, GameSpy and DirectPlay glue at the image's end
        groups["E"].append(d)
        # Link order is the client's: the paired neighbours' files say where it sits.
        i = bisect.bisect_left(by_server, a)
        near = []
        for j in (i - 1, i):
            if 0 <= j < len(by_server):
                c = server_to_client[by_server[j]]
                near += sorted(where.get(c, [])) or ["(not in src: %s %s)" % (c, pairs[c]["name"])]
        rows["DS:" + d] = {"server": d, "group": "E", "size": dsizes.get(d), "name": f["name"],
                           "between": list(dict.fromkeys(near)), "referenced": d not in unreferenced}
    for a, f in stand.items():
        if a not in pairs:
            groups["F"].append(a)
            rows[a] = {"group": "F", "files": [f], "server": None, "orig": "no pair"}

    json.dump({"groups": {k: sorted(set(v)) for k, v in groups.items()}, "rows": rows},
              open(os.path.join(args.work, "ds_inventory.json"), "w"), indent=1)

    # The report, per source file for B, C, C2.
    out = []
    w = out.append
    w("# Dedicated server inventory (phase 0)\n")
    w("Generated by `_re/tools/ds_inventory.py` from `ds_compare.py` (the client's and the server's originals, pair by "
      "pair) and `ds_port_compare.py` (the port compiled as client and as server, function by function). Groups: see "
      "the tool's header. Regenerate (Ghidra open with `HD2DS_SabreSquadron.exe`):\n")
    w("```\npython _re/tools/ds_compare.py\npython _re/tools/ds_port_compare.py\npython _re/tools/ds_inventory.py\n```\n")
    w("Limits: a server address Ghidra has no function at is sized by the client's instruction count (its hunks run "
      "on past a short stub); a client address is linked to its port function by the marked line's name (generic "
      "names such as `SaveGame` are left unlinked, so some group C rows only lack a link); group E's files are its "
      "paired neighbours', by link order.\n")
    w("| Group | Functions | What happens to them |\n|---|---|---|")
    what = {"A": "covered by the client's suites", "A2": "covered once the LS3DRF slot table is checked",
            "B": "tested against the server", "C": "read: harmless, or a missed server version",
            "C2": "read: a server branch the original lacks", "D": "tested against the server",
            "E": "sorted live / dead; live ones ported or explained", "F": "checked against the server's copy",
            "N": "not in src/: listed only"}
    for g in ("A", "A2", "B", "C", "C2", "D", "E", "F", "N"):
        w("| %s | %d | %s |" % (g, len(set(groups.get(g, []))), what[g]))
    for g in ("B", "C", "C2"):
        by_file = collections.defaultdict(list)
        for c in groups.get(g, []):
            r = rows[c]
            for f in (r["files"][:1] or ["?"]):
                by_file[f].append(c)
        w("\n## Group %s by file\n" % g)
        w("| File | Functions |\n|---|---|")
        for f, cs in sorted(by_file.items(), key=lambda x: -len(x[1])):
            names = ", ".join("%s `%s`" % (rows[c]["name"] or "?", c) for c in sorted(cs)[:12])
            more = " (+%d)" % (len(cs) - 12) if len(cs) > 12 else ""
            w("| %s | %d: %s%s |" % (f, len(cs), names, more))
    e_bytes = sum(rows["DS:" + d]["size"] or 0 for d in groups.get("E", []))
    e_unref = [d for d in groups.get("E", []) if not rows["DS:" + d].get("referenced", True)]
    w("\n## Group E\n\n%d server functions, %d bytes, with no client pair below 0x7e0000 (all in "
      "`ds_inventory.json`; `ILT_` ones are thunk targets Ghidra made no function at). %d of them, %d bytes, "
      "nothing names (no call, operand or data word names them or their thunk: the incremental link kept them). "
      "The others of 200 bytes or more, with the files of their paired neighbours:\n" %
      (len(groups.get("E", [])), e_bytes, len(e_unref),
       sum(rows["DS:" + d]["size"] or 0 for d in e_unref)))
    w("| Server | Bytes | Between |\n|---|---|---|")
    for d in sorted(groups.get("E", []), key=lambda d: -(rows["DS:" + d]["size"] or 0)):
        r = rows["DS:" + d]
        if (r["size"] or 0) >= 200 and r.get("referenced", True):
            w("| `%s` | %d | %s |" % (d, r["size"], ", ".join(r["between"])))
    w("\n## Group F: stand-ins whose server copy is not empty\n")
    w("| Client | Server | Name | Original verdict | File |\n|---|---|---|---|---|")
    for a in sorted(groups.get("F", [])):
        r = rows[a]
        if r.get("server"):
            w("| `%s` | `%s` | %s | %s | %s |" % (a, r["server"], r.get("name", ""), r.get("orig"),
                                               ", ".join(r.get("files", []))))
    open(os.path.join(RE_DIR, "DS_INVENTORY.md"), "w", newline="\r\n").write("\n".join(out) + "\n")
    for g in ("A", "A2", "B", "C", "C2", "D", "E", "F", "N"):
        print(g, len(set(groups.get(g, []))))


if __name__ == "__main__":
    main()
