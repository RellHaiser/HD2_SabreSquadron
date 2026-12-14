"""Line ranges of a source that only the server build compiles: #ifdef HD2_DEDICATED bodies, #ifndef HD2_DEDICATED's
#else bodies, #if defined(HD2_DEDICATED) ... (simple forms only; others printed for a look by hand).
    python _re/tools/ds_ranges.py FILE... -> "FILE RANGES count" (repository paths; RANGES as gen_mutations.py takes them)
"""
import os
import re
import sys

R = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def ranges(path):
    lines = open(os.path.join(R, path), errors="replace").read().splitlines()
    stack = []          # per #if: (kind, active_server_only) kind: 'ds' (server branch now), 'cl' (client branch now), None
    out, odd, client = [], [], set()
    for i, l in enumerate(lines, 1):
        s = l.strip()
        m = re.match(r"#\s*(ifdef|ifndef|if|elif|else|endif)\b(.*)", s)
        if m:
            d, rest = m.group(1), m.group(2).split("//")[0].strip()
            if d in ("ifdef", "ifndef", "if"):
                if d == "ifdef" and rest == "HD2_DEDICATED" or d == "if" and rest in ("defined(HD2_DEDICATED)", "HD2_DEDICATED"):
                    stack.append("ds")
                elif d == "ifndef" and rest == "HD2_DEDICATED" or d == "if" and rest == "!defined(HD2_DEDICATED)":
                    stack.append("cl")
                else:
                    if "HD2_DEDICATED" in rest:
                        odd.append((i, s))
                    stack.append(None)
            elif d == "else":
                if stack and stack[-1] in ("ds", "cl"):
                    stack[-1] = "cl" if stack[-1] == "ds" else "ds"
            elif d == "elif":
                if "HD2_DEDICATED" in rest:
                    odd.append((i, s))
                if stack and stack[-1] in ("ds", "cl"):
                    stack[-1] = None
            elif d == "endif":
                if stack:
                    stack.pop()
            continue
        if "cl" in stack:
            client.add(i)
        elif "ds" in stack:
            out.append(i)
    rs = []
    for n in out:
        if rs and rs[-1][1] == n - 1:
            rs[-1][1] = n
        else:
            rs.append([n, n])
    ranges.client_only = client       # (the lines only the client build compiles, of the last file read)
    return rs, odd, len(out)


if __name__ == "__main__":
    for f in sys.argv[1:]:
        rs, odd, n = ranges(f)
        if n or odd:
            print(f, ",".join("%d-%d" % tuple(r) for r in rs), n, odd if odd else "")
