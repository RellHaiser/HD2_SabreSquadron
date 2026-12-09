"""Which functions of the port compile differently for the dedicated server.

Compiles every src/ file the server builds (hd2ds_sabresquadron/build.py's list, without its stand-ins) twice, with
build_game.py's release flags, once as the client and once with /DHD2_DEDICATED, to assembly listings (/FAs), and
compares the listings function by function (labels renumbered, comments dropped). A function that compiles the same
in both runs is the client's code on the server: what the client's suites test of it holds there too. Header
changes under the define (i3d.h's LS3DRF slots and offsets) show up here as well.

Usage: python ds_port_compare.py [--work DIR] [--compare-only]
Writes DIR/port_diff.json: {function: {"verdict": same|differs|client_only|server_only, "file", "lines": [a, b],
"marks": [client addresses written in the source within its lines]}}.
"""
import argparse
import collections
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import build_game  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(HERE))
SRC = os.path.join(ROOT, "src")
sys.path.insert(0, os.path.join(ROOT, "hd2ds_sabresquadron"))
import build as ds_build  # noqa: E402

ADDR = re.compile(r"0x(00[4-8][0-9a-fA-F]{5})")


def compile_all(files, out, defines):
    os.makedirs(out, exist_ok=True)
    rsp = os.path.join(out, "files.rsp")
    with open(rsp, "w") as fh:
        fh.write("\n".join('"%s"' % f for f in files))
    flags = build_game.COMMON + build_game.RELEASE + defines + ["/FAs"]
    r = build_game.run_bat(os.path.join(out, "build.bat"),
                           ['cl %s /Fo"%s\\\\" /Fa"%s\\\\" @"%s"' % (" ".join(flags), out, out, rsp)])
    errors = [l for l in (r.stdout + r.stderr).splitlines() if ": error" in l or "fatal error" in l]
    print(out, "compiled", len(files), "errors", len(errors))
    for l in errors[:20]:
        print(l)


PROC = re.compile(r"^(\S+)\s+PROC\b\s*(?:;\s*([^,]+))?")
ENDP = re.compile(r"^(\S+)\s+ENDP\b")
SRCLINE = re.compile(r"^; (\d+)\s*:")
FILELINE = re.compile(r"^; File (.+)$")


def functions(asm):
    """{mangled: (normalized text, file, first line, last line)} of one listing."""
    out = {}
    cur, body, lines, cur_file, fn_file, pretty = None, [], [], None, None, ""
    labels = {}
    for raw in open(asm, errors="replace"):
        line = raw.rstrip("\n")
        m = FILELINE.match(line)
        if m:
            cur_file = m.group(1).strip()
        if cur is None:
            m = PROC.match(line)
            if m:
                cur, body, lines, labels, fn_file = m.group(1), [], [], {}, cur_file
                pretty = (m.group(2) or "").strip()
            continue
        m = ENDP.match(line)
        if m and m.group(1) == cur:
            # Compiler temporaries' numbers, jump sizes and padding are noise between the two runs.
            body = [re.sub(r"\btv\d+", "tv", l.replace("SHORT ", "")) for l in body if not l.startswith("npad")]
            text = "\n".join(body)
            text = re.sub(r"\$[A-Za-z]+\d+@[\w?@$]*", lambda mm: labels.setdefault(mm.group(0), "L%d" % len(labels)), text)
            out[cur] = (text, fn_file, min(lines) if lines else 0, max(lines) if lines else 0, pretty)
            cur = None
            continue
        m = SRCLINE.match(line)
        if m:
            if fn_file == cur_file:
                lines.append(int(m.group(1)))
            continue
        code = line.split(";")[0].rstrip()
        if code.strip():
            body.append(code.strip())
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--work", default=r"T:\mutwork\ds0\port")
    ap.add_argument("--compare-only", action="store_true")
    args = ap.parse_args()
    skip = {os.path.normcase(os.path.join(SRC, *f.split("/"))) for f in ds_build.CLIENT_ONLY}
    files = [f for f in ds_build.collect([]) if os.path.normcase(f) not in skip]
    cdir, ddir = os.path.join(args.work, "client"), os.path.join(args.work, "server")
    if not args.compare_only:
        compile_all(files, cdir, [])
        compile_all(files, ddir, ds_build.DEFINES)

    result = {}
    counts = collections.Counter()
    for f in files:
        name = os.path.splitext(os.path.basename(f))[0] + ".asm"
        a, b = os.path.join(cdir, name), os.path.join(ddir, name)
        if not (os.path.exists(a) and os.path.exists(b)):
            print("no listing:", name)
            continue
        fa, fb = functions(a), functions(b)
        for k in set(fa) | set(fb):
            if k in result and result[k]["verdict"] != "differs":
                continue            # an inline function seen in another listing
            if k not in fb:
                v, info = "client_only", fa[k]
            elif k not in fa:
                v, info = "server_only", fb[k]
            else:
                v, info = ("same" if fa[k][0] == fb[k][0] else "differs"), fb[k]
            result[k] = {"verdict": v, "file": info[1], "lines": [info[2], info[3]], "listing": name,
                         "pretty": info[4]}
    # The client addresses written on a function's definition lines (up to 3 lines above its first line).
    cache = {}
    for k, r in result.items():
        path = r["file"]
        if not path or not os.path.exists(path):
            r["marks"] = []
            continue
        if path not in cache:
            cache[path] = open(path, errors="replace").read().splitlines()
        src = cache[path]
        lo, hi = max(r["lines"][0] - 4, 0), r["lines"][0] + 1      # the definition's lines, not the body's comments
        marks = []
        for ln in src[lo:hi]:
            comment = ln.split("//", 1)[1] if "//" in ln else ""
            comment = re.sub(r"\(DS [^)]*\)|\bDS 0x[0-9a-fA-F]+", "", comment)     # the server's addresses
            marks += [m.lower() for m in ADDR.findall(comment)]
        r["marks"] = sorted(set(marks))
        r["file"] = os.path.relpath(path, ROOT).replace(os.sep, "/") if path.lower().startswith(ROOT.lower()) else path
    for r in result.values():
        counts[r["verdict"]] += 1
    json.dump(result, open(os.path.join(args.work, "port_diff.json"), "w"), indent=1)
    print(dict(counts))


if __name__ == "__main__":
    main()
