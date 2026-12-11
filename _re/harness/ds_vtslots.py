"""The LS3D interfaces' virtual slots in the client and the server build (ds_translate.py's slot rewrite).

The server's LS3DRF.dll lacks the render slots; src/ls3d's headers leave them out under HD2_DEDICATED, so later slots
move down (I3D_driver::FindFrame 0x88 -> 0x58). Both the port's server build and the server's original call the
harness's fake engine objects at the server's slots, so a fake vtable filled at a client offset must move too.
slot_map() preprocesses src/ls3d/i3d.h and igraph.h both ways and returns {class: {client offset: server offset or
None (the server has no such slot)}} for the slots that differ."""
import os
import re
import subprocess
import tempfile

HEAD = re.compile(r"\b(class|struct)\s+(?:alignas\(\d+\)\s+)?(\w+)\s*(?::\s*public\s+(\w+))?\s*\{")
VIRT = re.compile(r"\bvirtual\b[^;{(]*?\b(\w+)\s*\(")
MINGW = r"C:\nim-2.2.6\dist\mingw32\bin"


def classes(text):
    text = re.sub(r"^#.*$", "", text, flags=re.M)
    text = re.sub(r"__attribute__\s*\(\(\s*\w+\s*\)\)", "", text)
    out = {}
    for m in HEAD.finditer(text):
        name, base = m.group(2), m.group(3)
        depth, i = 1, m.end()
        while depth and i < len(text):
            depth += {"{": 1, "}": -1}.get(text[i], 0)
            i += 1
        own, seen = [], {}
        for v in VIRT.finditer(text[m.end():i - 1]):
            n = v.group(1)
            seen[n] = seen.get(n, 0) + 1
            own.append((n, seen[n]))
        if own or base:
            out[name] = (base, own)
    return out


def slots(table, name):
    base, own = table[name]
    return (slots(table, base) if base and base in table else []) + own


def preprocess(src, dedicated):
    with tempfile.TemporaryDirectory() as tmp:
        probe = os.path.join(tmp, "probe.cpp")
        open(probe, "w").write('#include "ls3d/i3d.h"\n#include "ls3d/igraph.h"\n')
        env = dict(os.environ, PATH=MINGW + os.pathsep + os.environ.get("PATH", ""))
        args = ["g++", "-std=c++17", "-E", "-DLS3D_API=", "-DRW_DATA_API=", "-I" + src, probe]
        if dedicated:
            args.insert(1, "-DHD2_DEDICATED")
        return subprocess.run(args, capture_output=True, text=True, env=env, check=True).stdout


def slot_map(src):
    cl, ds = classes(preprocess(src, False)), classes(preprocess(src, True))
    result = {}
    for name in cl:
        if name not in ds or not name.startswith(("I3D_", "IGraph", "ISND_")):
            continue
        b = {key: 4 * i for i, key in enumerate(slots(ds, name))}
        moved = {4 * i: b.get(key) for i, key in enumerate(slots(cl, name)) if b.get(key) != 4 * i}
        if moved:
            result[name] = moved
    return result


# The harness's fake vtables, by name (the first pattern that matches; None: not an engine class that moves).
VT_NAMES = [
    (r"snd|sound", None),
    (r"graph", "IGraph"),
    (r"driver", "I3D_driver"),
    (r"scene", "I3D_scene"),
    (r"emitter|partic", "I3D_particle_visual"),
    (r"lmap", "I3D_lmap_visual"),
    (r"proj", "I3D_projector_visual"),
    (r"^g_objVt$", "I3D_object_visual"),
    (r"billboard", "I3D_billboard_visual"),
]
SLOT = re.compile(r"\b(\w+)\[(0x[0-9A-Fa-f]+) */ *4\]")
# (menu/menu_state_diff.cpp's set(VT_SCENE, 0x90, Fn(...)): its fake frames' tables by kind; game_save/game_diff.cpp's
# set(g_vtScene, 0xE0 / 4, Fn(...)).)
SET_SLOT = re.compile(r"\bset\((\w+), (0x[0-9A-Fa-f]+)( / 4)?,")
# (A fake frame's table that stands for a visual: told by the handler put in its slot, its name does not say. A model's
# slots, the animation ones at the same offsets, do not move.)
VISUAL_SLOT = re.compile(r"\b(\w+)\[(0x[0-9A-Fa-f]+) */ *4\](?=\s*=[^;]*?\b\w*(?:Alpha|OwnMesh|DuplicateMesh|SetLightLevel|"
                         r"VisualDuplicate|VisualPositions|VisualRefresh|SetMesh|SelectLightmap|VisualUnknownAC|RefreshLevels|"
                         r"DmRefresh)\b)")
# (The menu suites' tables: {0x7C, Fn(G_SetViewport)}, the handler's prefix telling the interface.)
BRACE_SLOT = re.compile(r"\{(0x[0-9A-Fa-f]+), ((?:Fn|reinterpret_cast<void \*>)\(([GS])_\w+\))\}")
# (interface/ui_vt.inc's generated tables: the handler names its class, V_I3D_scene_Render.)
NAMED_SLOT = re.compile(r"\b(\w+)\[(0x[0-9A-Fa-f]+) */ *4\](?=\s*=[^;]*?\bV_(IGraph|I3D_(?:\w+?_visual|[a-z]+))_\w+)")
TABLE_ROW = re.compile(r'^([ \t]*)\{"(\w+)", "(\w*)", (0x[0-9A-Fa-f]+), (.*)$', re.M)
DROP = ("#ifndef DS_DROP_SLOT\n#define DS_DROP_SLOT\n"
        "// (ds_translate.py: a client slot the server lacks is written here, not over a slot that moved into its place.)\n"
        "template <class T> T &DsDropSlot(T *) { static T slot; return slot; }\n#endif\n")


def vt_class(name):
    for pattern, cls in VT_NAMES:
        if re.search(pattern, name, re.I):
            return cls
    return None


def rewrite(text, smap, counts):
    """Moves NAME[0xNN / 4] for the fake vtables of classes whose slots move; returns the new text."""
    used_drop = False

    def sub(m):
        nonlocal used_drop
        cls = vt_class(m.group(1))
        if cls not in smap:
            return m.group(0)
        off = int(m.group(2), 16)
        if off not in smap[cls]:
            return m.group(0)
        to = smap[cls][off]
        counts[(cls, "drop" if to is None else "move")] += 1
        if to is None:
            used_drop = True
            return "DsDropSlot(%s)" % m.group(1)
        return "%s[0x%X / 4]" % (m.group(1), to)

    def visual(m):
        off, moved = int(m.group(2), 16), smap.get("I3D_lmap_visual", {})
        if vt_class(m.group(1)) is not None or moved.get(off) is None:
            return m.group(0)
        counts[("visual by handler", "move")] += 1
        return "%s[0x%X / 4]" % (m.group(1), moved[off])

    def brace(m):
        cls, off = {"G": "IGraph", "S": "I3D_scene"}[m.group(3)], int(m.group(1), 16)
        if off not in smap.get(cls, {}):
            return m.group(0)
        to = smap[cls][off]
        counts[(cls, "row drop" if to is None else "row move")] += 1
        if to is None:
            to = max(smap[cls])             # (the client's last slot: the server's table is shorter)
        return "{0x%X, %s}" % (to, m.group(2))

    def named(m):
        nonlocal used_drop
        cls, off = m.group(3), int(m.group(2), 16)
        if vt_class(m.group(1)) is not None or off not in smap.get(cls, {}):
            return m.group(0)
        to = smap[cls][off]
        counts[(cls, "named drop" if to is None else "named move")] += 1
        if to is None:
            used_drop = True
            return "DsDropSlot(%s)" % m.group(1)
        return "%s[0x%X / 4]" % (m.group(1), to)

    text = NAMED_SLOT.sub(named, BRACE_SLOT.sub(brace, text))
    new = VISUAL_SLOT.sub(visual, SLOT.sub(sub, text))

    # The script tests' generated slot tables (script/*_calls.inc ENGINE_SLOTS: {"I3D_driver", "", 0x88, ...}):
    # a moved slot's offset changes, a dropped slot's row goes.
    def row(m):
        indent, cls, base, off, rest = m.group(1), m.group(2), m.group(3), int(m.group(4), 16), m.group(5)
        if cls not in smap or off not in smap[cls]:
            return m.group(0)
        to = smap[cls][off]
        counts[(cls, "table drop" if to is None else "table move")] += 1
        if to is None:
            return indent + '// (the server has no such slot) {"%s", "%s", 0x%02X, %s' % (cls, base, off, rest)
        return indent + '{"%s", "%s", 0x%02X, %s' % (cls, base, to, rest)

    new = TABLE_ROW.sub(row, new)

    def set_slot(m):
        cls = vt_class(m.group(1))
        off = int(m.group(2), 16)
        if cls not in smap or off not in smap[cls]:
            return m.group(0)
        to = smap[cls][off]
        counts[(cls, "set drop" if to is None else "set move")] += 1
        if to is None:
            return "if (false) " + m.group(0)
        return "set(%s, 0x%X%s," % (m.group(1), to, m.group(3) or "")

    new = SET_SLOT.sub(set_slot, new)
    if used_drop:
        nl = "\r\n" if "\r\n" in text else "\n"
        new = DROP.replace("\n", nl) + new
    return new
