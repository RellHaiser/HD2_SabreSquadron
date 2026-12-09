"""Checks the port's server slots and engine offsets against the original server's (group A2 of the server review).

Group A2: the client's and the server's originals differ only in small numbers: LS3DRF's vtable slots, offsets of
engine structures (I3D_scene, the light, ...) and of game objects that embed one. For each such pair this finds the
numbers the server's original changes (aligned instruction by instruction: `call [r+x]` -> `call [r+y]`, `[r+x]` ->
`[r+y]`), and the numbers the port's server build changes in the same function (its client and server listings from
ds_port_compare.py). Each original change is then:

  matched     the port's server build makes the same change;
  kept        the port's client listing has x and its server listing keeps it: the port reads or calls the
              client's slot on the server (a port bug when the operand is an engine object's);
  other       the port's server build changes x to another number;
  elsewhere   not in the same function, but the port's server build makes the same change in another function
              (the port moved the call into a helper, e.g. physics::HierarchyBound);
  absent      none of the above (another code shape): read by hand.
  unlinked    the client address has no port function linked by name, and the change is nowhere in the port.

A slot loaded into a register and called later (`mov ecx,[eax+N]` ... `call ecx`) counts as a call.

Stack (esp / ebp) operands are left out: frame sizes differ. Usage: python ds_slots.py [--work DIR]
Writes DIR/ds_slots.json and prints a summary with every kept / other change.
"""
import argparse
import collections
import difflib
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import ds_compare  # noqa: E402
import ds_inventory  # noqa: E402
import ds_port_compare  # noqa: E402

MEM = re.compile(r"\[([a-z]{3})(?:\*\d)?(?:\+[a-z]{3}(?:\*\d)?)*\+(0x[0-9a-f]+|\d+)\]")


def operand_numbers(ops, hexa):
    """(register, displacement) of every [reg+disp] memory operand that is not on the stack."""
    out = []
    for m in MEM.finditer(ops.replace(" ", "")):
        reg, num = m.group(1), m.group(2)
        if reg in ("esp", "ebp"):
            continue
        out.append(int(num, 16) if num.startswith("0x") else int(num))
    return out


def substitutions(a, b, key):
    """{(kind, x, y)} between two instruction lists aligned on key(); kind: call / mem."""
    ka, kb = [key(x) for x in a], [key(x) for x in b]
    out = set()
    sm = difflib.SequenceMatcher(None, ka, kb, autojunk=False)
    for tag, i1, i2, j1, j2 in sm.get_opcodes():
        if tag == "equal":
            pa, pb = list(range(i1, i2)), list(range(j1, j2))
        elif tag == "replace" and i2 - i1 == j2 - j1:
            pa, pb = list(range(i1, i2)), list(range(j1, j2))
        else:
            continue
        for i, j in zip(pa, pb):
            xa, xb = a[i], b[j]
            if xa[0] != xb[0]:
                continue
            na, nb = xa[1], xb[1]
            if len(na) != len(nb):
                continue
            for x, y in zip(na, nb):
                if x != y:
                    out.add(("call" if xa[0] == "call" else "mem", x, y))
    return out


def orig_list(img, start, size):
    return fold_register_calls(_orig_list(img, start, size))


def _orig_list(img, start, size):
    out = []
    for addr in img.body(start, size):
        mnem, ops = img.ins[addr]
        out.append((mnem, operand_numbers(ops, True), re.sub(r"0x[0-9a-f]+|\b\d+\b", "n", ops)))
    return out


def port_list(text):
    return fold_register_calls(_port_list(text))


def _port_list(text):
    out = []
    for line in text.splitlines():
        parts = line.split(None, 1)
        mnem, ops = parts[0], (parts[1] if len(parts) > 1 else "")
        ops = re.sub(r"(DWORD|WORD|BYTE|QWORD|TBYTE) PTR ", "", ops)
        out.append((mnem, operand_numbers(ops, False), re.sub(r"\b\d+\b", "n", ops)))
    return out


def key(x):
    return x[0] + " " + x[2]


def fold_register_calls(lst):
    """`mov reg, [obj+slot]` ... `call reg`: the load is the slot call (MSVC does this when it schedules the load
    early). The load becomes a "call" line with the slot; the `call reg` keeps no number."""
    out = list(lst)
    for i, (mnem, nums, ops) in enumerate(out):
        m = re.fullmatch(r"(e[a-ds][xi]|e[bs]p)", ops.strip()) if mnem == "call" else None
        if not m:
            continue
        reg = m.group(1)
        for j in range(i - 1, max(i - 8, -1), -1):
            pm, pn, po = out[j]
            if pm == "mov" and po.replace(" ", "").startswith(reg + ",") and pn:
                out[j] = ("call", pn, po)
                break
            if po.replace(" ", "").startswith(reg + ","):
                break
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--work", default=r"T:\mutwork\ds0")
    args = ap.parse_args()
    inv = json.load(open(os.path.join(args.work, "ds_inventory.json")))
    pairs = json.load(open(os.path.join(args.work, "ds_pairs.json")))["pairs"]
    port = json.load(open(os.path.join(args.work, "port", "port_diff.json")))
    link = ds_inventory.link_port(port, ds_inventory.marked_names())
    index = json.load(open(os.path.join(ds_compare.RE_DIR, "index.json")))
    sizes = json.load(open(os.path.join(args.work, "ds_sizes.json")))
    cl = ds_compare.Image(r"H:\Other HD2 Files\HD2_SabreSquadron_unpacked.exe", args.work, "cl")
    ds = ds_compare.Image(r"H:\Other HD2 Files\HD2DS_SabreSquadron.exe", args.work, "ds")
    listings = {}

    def listing(side, name):
        k = (side, name)
        if k not in listings:
            listings[k] = ds_port_compare.functions(os.path.join(args.work, "port", side, name))
        return listings[k]

    # Every change the port's server build makes anywhere (a slot call the port moved into a helper shows there).
    anywhere = set()
    for k, p in port.items():
        if p["verdict"] != "differs":
            continue
        fa = listing("client", p["listing"]).get(k)
        fb = listing("server", p["listing"]).get(k)
        if fa and fb:
            anywhere |= substitutions(port_list(fa[0]), port_list(fb[0]), key)

    report = {}
    tally = collections.Counter()
    for c in inv["groups"]["A2"]:
        r = pairs[c]
        d = r["server"]
        csz, dsz = index[c]["size"], sizes.get(d) or r["size"][1]
        o = substitutions(orig_list(cl, int(c, 16), csz), orig_list(ds, int(d, 16), dsz), key)
        if not o:
            continue
        keys = link.get(c, [])
        port_subs, port_client_nums, port_server_nums = set(), set(), set()
        for k in keys:
            p = port[k]
            fa = listing("client", p["listing"]).get(k)
            fb = listing("server", p["listing"]).get(k)
            if not fa or not fb:
                continue
            la, lb = port_list(fa[0]), port_list(fb[0])
            port_subs |= substitutions(la, lb, key)
            for x in la:
                port_client_nums.update((x[0] == "call", n) for n in x[1])
            for x in lb:
                port_server_nums.update((x[0] == "call", n) for n in x[1])
        rows = []
        for kind, x, y in sorted(o):
            if not keys:
                v = "elsewhere" if (kind, x, y) in anywhere else "unlinked"
            elif (kind, x, y) in port_subs:
                v = "matched"
            elif any(s[0] == kind and s[1] == x for s in port_subs):
                v = "other"
            elif (kind == "call", x) in port_client_nums and (kind == "call", x) in port_server_nums:
                v = "kept"
            elif (kind, x, y) in anywhere:
                v = "elsewhere"
            else:
                v = "absent"
            tally[(kind, v)] += 1
            rows.append({"kind": kind, "client": x, "server": y, "verdict": v})
        report[c] = {"server": d, "name": r["name"], "port": [port[k]["pretty"] for k in keys], "changes": rows}
    json.dump(report, open(os.path.join(args.work, "ds_slots.json"), "w"), indent=1)
    for k, n in sorted(tally.items()):
        print("%-5s %-9s %d" % (k[0], k[1], n))
    print()
    for c, r in sorted(report.items()):
        bad = [x for x in r["changes"] if x["verdict"] in ("kept", "other")]
        if bad:
            print(c, r["name"], "|", ", ".join(r["port"])[:60], "|",
                  ", ".join("%s %#x->%#x %s" % (x["kind"], x["client"], x["server"], x["verdict"]) for x in bad))


if __name__ == "__main__":
    main()
