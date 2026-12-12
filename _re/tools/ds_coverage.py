"""Which group B and D rows of DS_INVENTORY.md the server-mode suites run (phase 2 of DS_REVIEW.md).

    python ds_coverage.py COVERAGE_JSON_GZ [--work DIR] [--area PREFIX ...]

COVERAGE_JSON_GZ: the gcov report of a server-mode run (ds_translate.py --all --coverage writes it to
WORK/suites/coverage/coverage.json.gz). --work: ds_compare / ds_inventory's folder (ds_inventory.json,
port/port_diff.json; default T:\\mutwork\\ds5).

Each row is linked to its port functions as ds_inventory.py does (the name on the marked line, its class from the
enclosing block, then the marks inside a definition), server-only marks ("DS 0x...") the same way, and each port
function to gcov's by its qualified name (stdcall names demangled with c++filt). States:
  run       a linked function ran in a server-mode suite (the suites compare against the server's original)
  compiled  it was compiled into a suite, never run
  absent    no suite compiles it
  nofn      the mark is on an instruction or data, not a function: the marked line's count (or the next lines with
            code) is printed instead
Writes WORK/ds_coverage.json; prints the counts per group and the rows not run (--area: only files under these
prefixes, e.g. src/net).
"""
import argparse
import collections
import gzip
import json
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
import ds_inventory as di  # noqa: E402

CXXFILT = r"C:\nim-2.2.6\dist\mingw32\bin\c++filt.exe"


def link_rows(inv, port):
    names_c = di.marked_names()
    saved = di.client_part
    di.client_part = lambda c: " ".join("0x" + m.rjust(8, "0") for m in re.findall(r"DS 0x([0-9a-fA-F]+)", c))
    try:
        names_d = di.marked_names()
    finally:
        di.client_part = saved
    link_c, link_d = di.link_port(port, names_c), di.link_port(port, names_d)
    rows = inv["rows"]
    out = {}
    for g in ("B", "D"):
        for k in inv["groups"][g]:
            r = rows.get(k) or rows.get("DS:" + k)
            srv = (r.get("server") or k).lower()
            keys = list(link_c.get(k, [])) if g == "B" else []
            keys += [x for x in link_d.get(srv, []) if x not in keys]
            keys += [f for f, e in port.items() if (k in e.get("marks", []) or srv in e.get("marks", [])) and f not in keys]
            out[k] = dict(group=g, name=r.get("name", ""), server=srv, files=r.get("files", []),
                          port=[dict(fn=f, file=port[f]["file"], pretty=port[f].get("pretty", ""),
                                     verdict=port[f]["verdict"]) for f in keys])
    return out


def gcov_names(files):
    """qualified name (no arguments) -> [(file, line, count)]"""
    stdcall = sorted({k for t in files.values() for k in t["functions"] if re.search(r"@\d+$", k)})
    filt = subprocess.run([CXXFILT, "-n"], input="\n".join(re.sub(r"@\d+$", "", k) for k in stdcall),
                          capture_output=True, text=True).stdout.splitlines()
    fixed = dict(zip(stdcall, filt))
    by_name = collections.defaultdict(list)
    for rel, t in files.items():
        for mangled, (line, count, dem) in t["functions"].items():
            d = fixed.get(mangled, dem or mangled).replace("(anonymous namespace)", "ANON")
            base = d.split("(")[0].split(" ")[-1].replace("ANON", "(anonymous namespace)")
            by_name[base].append((rel, line, count))
    return by_name


def mark_lines(addr, files_of_row, cov_files):
    """For a mark on an instruction or data: [(file, line, [(line, count) of the next two lines gcov counts])]."""
    out = []
    for f in files_of_row:
        lines = open(os.path.join(ROOT, f), errors="replace").read().splitlines()
        counts = cov_files.get(f, {}).get("lines", {})
        for i, l in enumerate(lines):
            if re.search(r"DS 0x0*%s\b" % addr.lstrip("0"), l, re.I):
                near = [(j + 1, counts[str(j + 1)]) for j in range(i, min(i + 6, len(lines))) if str(j + 1) in counts][:2]
                out.append((f, i + 1, near))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("coverage")
    ap.add_argument("--work", default=r"T:\mutwork\ds5")
    ap.add_argument("--area", nargs="*", default=[])
    args = ap.parse_args()
    inv = json.load(open(os.path.join(args.work, "ds_inventory.json")))
    port = json.load(open(os.path.join(args.work, "port", "port_diff.json")))
    cov = json.load(gzip.open(args.coverage, "rt"))["files"]
    rows = link_rows(inv, port)
    by_name = gcov_names(cov)
    for k, v in rows.items():
        hits = []
        for p in v["port"]:
            n = p["pretty"].replace("`anonymous namespace'::", "(anonymous namespace)::")
            hits += [(n, rel, line, count) for rel, line, count in by_name.get(n, [])]
        v["hits"] = hits
        v["state"] = ("run" if any(h[3] for h in hits) else "compiled" if hits else "absent") if v["port"] else "nofn"
        if v["state"] == "nofn":
            v["lines"] = mark_lines(v["server"], v["files"], cov)
    json.dump(rows, open(os.path.join(args.work, "ds_coverage.json"), "w"), indent=1)
    print(sorted(collections.Counter((v["group"], v["state"]) for v in rows.values()).items()))
    for k, v in sorted(rows.items(), key=lambda x: ((x[1]["files"] or ["?"])[0], x[0])):
        f = (v["files"] or ["?"])[0]
        if v["state"] == "run" or (args.area and not f.startswith(tuple(args.area))):
            continue
        what = " ".join(p["pretty"] for p in v["port"][:2]) or " ".join(
            "%s:%d %s" % (os.path.basename(a), b, c) for a, b, c in v.get("lines", []))
        print("%s %-8s %s DS %s %-34s %s" % (v["group"], v["state"], k, v["server"], f, what))


if __name__ == "__main__":
    main()
