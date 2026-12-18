"""The game's mirror of the engine's classes (src/ls3d/i3d.h, igraph.h) against the engines' own layouts, 32- and 64-bit.

The mirror reads some engine fields by offset: Field<T>(LS3D_OFFSET(x86, x64)) (or "(this) + LS3D_OFFSET(..)", or any
LS3D_OFFSET), the original's offset and the 64-bit
build's. This finds each one's engine field (the member at the x86 offset in the engine's class: LS3DF's for the
client, LS3DRF's for the dedicated server's HD2_DEDICATED parts, both for the rest) and the field's x64 offset, from
MSVC's class layout reports (/d1reportAllClassLayout) of the engines' headers, x86 and x64. It also checks the
mirror's own data members sit where the engine's do in both builds, in every class or structure the engine has by
the same name, and that a structure of data is the engine's size in both.

Usage: python _re/tools/engine_layout.py [--write] [--table]
    (default) checks every LS3D_OFFSET pair and every plain Field<T>(0x..) offset; exit 1 on a difference.
    --write   rewrites src/ls3d/i3d.h: each Field<T>(0xNNN) and LS3D_OFFSET pair gets its computed x64 offset.
    --table   prints every field: line, class, offsets, the engine member.
A read of a subclass's field through a base class says which engine class has it: "(engine class X)" in a comment on
its line or the line before.
The x64 offsets are MSVC's (Windows' LLP64). The engines' classes have no long or wchar_t member, but GCC's and Clang's
C++ ABI (Itanium's: Linux, macOS, FreeBSD, MinGW) lays some classes out otherwise: a class with virtual functions lets
its subclass use its tail padding. So a third layout, Clang's for x86-64 Itanium (-fdump-record-layouts-complete), must
put every member the mirror reads, and the mirror's own members, at the MSVC x64 offset too. (Needs Clang and
MinGW-w64's headers: engine_vtables.py finds them.) engine_vtables.py checks the virtual tables.
"""
import argparse
import os
import re
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools", "build"))
import toolchain                                                              # noqa: E402

ROOT = toolchain.ROOT
MIRROR = os.path.join(ROOT, "src", "ls3d", "i3d.h")
# The mirror's names for the engine's classes, where they differ.
ENGINE_NAMES = {"I3D_lensflare_visual": "I3D_lens", "I3D_object_visual": "I3D_object",
                "I3D_singlemesh_visual": "I3D_singlemesh", "I3D_billboard_visual": "I3D_billboard",
                "I3D_projector_visual": "I3D_projector", "I3D_lmap_visual": "I3D_lit_object",
                "I3D_particle_visual": "I3D_emitor", "I3D_texture": "ITexture",
                "I3D_joint_override_set": "I3D_pose_set", "I3D_model_part": "I3D_anim_track"}
# Classes only the client's engine has (the server's draws nothing): a read of theirs is LS3DF's alone.
CLIENT_ONLY = {"ITexture", "ISND_source"}
# Structures the game allocates and the engine only fills: the mirror may be larger (I3D_collision_info: alignas(16)).
FILLED_BY_ENGINE = {"I3D_collision_info"}
MIRROR_HEADERS = ("i3d.h", "igraph.h")
# A 64-bit build's named tail padding (an engine class's last 4 bytes, which the Itanium ABI would give a subclass): not
# a member of the layouts compared.
TAIL_PADDING = "paddingTail"
DEPS = os.path.join(os.path.dirname(ROOT), "HD2_SabreSquadron_devel32", "deps")


def engine_flags(engine):
    src = os.path.join(ROOT, engine, "src")
    flags = ["/DLS3D_API=", "/I" + src, "/I" + os.path.join(ROOT, engine, "include")]
    if engine == "ls3df":
        for dep in ("sdl3", "openal-soft", "ffmpeg"):
            env = {"sdl3": "SDL3_DIR", "openal-soft": "OPENAL_DIR", "ffmpeg": "FFMPEG_DIR"}[dep]
            base = os.environ.get(env) or os.path.join(DEPS, dep + "-x86")
            flags.append("/I" + os.path.join(base, "include"))
    return flags


def report(arch, flags, text, name):
    """MSVC's class layouts for a translation unit of `text`: {class: (size, [(offset, type, name), ...])}, members
    flattened (the bases' first, at their offsets; no alignment members)."""
    tc = toolchain.Toolchain("msvc", arch)
    tc.require()
    work = os.path.join(tempfile.gettempdir(), "engine_layout")
    os.makedirs(work, exist_ok=True)
    cpp = os.path.join(work, "%s_%s.cpp" % (name, arch))
    open(cpp, "w").write(text)
    r = tc.run_bat(os.path.join(work, "%s_%s.bat" % (name, arch)), [
        'cd /d "%s" && cl /nologo /c /std:c++17 /EHsc /permissive- /D_CRT_SECURE_NO_WARNINGS /DWIN32_LEAN_AND_MEAN '
        '/DNOMINMAX %s /d1reportAllClassLayout /Fonul "%s"' % (work, " ".join('"%s"' % f for f in flags), cpp)])
    out = r.stdout + r.stderr
    if r.returncode:
        sys.exit("%s (%s): the probe does not compile:\n%s" % (name, arch, "\n".join(
            l for l in out.splitlines() if ": error" in l)[:3000]))
    classes, current = {}, None
    for line in out.splitlines():
        m = re.match(r"^(?:class|struct) (\S+)\tsize\((\d+)\):", line)
        if m:
            current = classes[m.group(1)] = (int(m.group(2)), [])
            continue
        if current is None:
            continue
        if not line.strip():
            current = None
            continue
        m = re.match(r"^\s*(\d+)\t((?:\| )*)(.*)$", line)
        if not m:
            continue
        body = m.group(3).strip()
        if body.startswith("+---") or body.startswith("<alignment"):
            continue
        parts = body.rsplit(" ", 1)
        typ, member = (parts[0], parts[1]) if len(parts) == 2 else ("", parts[0])
        if member != TAIL_PADDING:
            current[1].append((int(m.group(1)), typ, member))
    return classes


def itanium_report(flags, text, name):
    """Clang's class layouts for x86-64 in the Itanium ABI, in report()'s form: {class: (size, [(offset, type, name),
    ...])}, the bases' members flattened at their offsets, a member of class type one entry."""
    from engine_vtables import TARGET, env_with_mingw, find_clang
    work = os.path.join(tempfile.gettempdir(), "engine_layout")
    os.makedirs(work, exist_ok=True)
    cpp = os.path.join(work, "%s_itanium.cpp" % name)
    open(cpp, "w").write(text)
    gnu = [re.sub(r"^/([DI])", r"-\1", f) for f in flags]
    r = subprocess.run([find_clang(None), TARGET, "-std=c++17", "-fms-extensions", "-w", "-DLS3D_FORCE_POSIX", *gnu,
                        "-fsyntax-only", "-Xclang", "-fdump-record-layouts-complete", cpp],
                       capture_output=True, text=True, errors="replace", env=env_with_mingw())
    if r.returncode:
        sys.exit("%s (Itanium): the probe does not compile:\n%s" % (name, "\n".join(
            l for l in (r.stdout + r.stderr).splitlines() if "error" in l)[:3000]))
    classes, current, kinds = {}, None, {}
    for line in r.stdout.splitlines():
        m = re.match(r"^\s*([\d:-]*) \| (\s*)(.*)$", line)
        if not m:
            current = None if line.startswith("*** Dumping") else current
            continue
        offset, depth, body = m.group(1), len(m.group(2)) // 2, m.group(3)
        if not offset:
            size = re.match(r"\[sizeof=(\d+)", body.strip())
            if size and current is not None:
                classes[current[0]] = (int(size.group(1)), current[1])
                current = None
            continue
        if depth == 0:
            cls = re.sub(r"^(class|struct|union) ", "", body)
            current, kinds = (cls, []), {}
            continue
        if current is None:
            continue
        kinds = {d: k for d, k in kinds.items() if d < depth}
        if any(kinds.get(d) != "base" for d in range(1, depth)):
            continue
        off = int(offset.split(":")[0])
        if body.endswith(("(primary base)", "(base)", "(virtual base)")) or body.endswith("(empty)"):
            kinds[depth] = "base"
        elif body.endswith("vtable pointer)"):
            kinds[depth] = "field"
            current[1].append((off, "", "{vfptr}"))
        else:
            kinds[depth] = "field"
            typ, _, member = body.rpartition(" ")
            if member != TAIL_PADDING:
                current[1].append((off, re.sub(r"^(class|struct|union|enum) ", "", typ), member))
    return classes


# ---------------------------------------------------------------- the mirror's field reads

def mirror_fields(text):
    """Each Field/MutableField offset of the mirror: (index in text, line, class, build, x86 offset, its x64 offset or
    None, span of the offset expression). build: "client", "ds" or "both"."""
    out = []
    stack = []          # (class, brace depth at its body)
    depth = 0
    pending = None
    conds = []          # per #if: "ds", "client" or ""
    pos = 0
    pattern = re.compile(r"(?:(?:Mutable)?Field<.*?>\(|uint8_t \*>\(this\) \+ |(?=LS3D_OFFSET\())(LS3D_OFFSET\((0x[0-9A-Fa-f]+),\s*(?:(0x[0-9A-Fa-f]+)|"
                         r"LS3D_ENGINE\((0x[0-9A-Fa-f]+),\s*(0x[0-9A-Fa-f]+)\))\)|0x[0-9A-Fa-f]+)(?=\s*[),+])")
    previous = ""
    for n, line in enumerate(text.splitlines(True), 1):
        # (A read of a subclass's field through a base: "(engine class X)" on the line or the one before names X.)
        override = re.search(r"\(engine class (\w+)\)", previous + line)
        previous = line
        s = line.strip()
        if s.startswith("#"):
            if re.match(r"#\s*ifdef\s+HD2_DEDICATED\b", s):
                conds.append("ds")
            elif re.match(r"#\s*ifndef\s+HD2_DEDICATED\b|#\s*if\s+!defined\(HD2_DEDICATED\)", s):
                conds.append("client")
            elif re.match(r"#\s*if", s):
                conds.append("")
            elif re.match(r"#\s*else", s) and conds:
                conds[-1] = {"ds": "client", "client": "ds"}.get(conds[-1], "")
            elif re.match(r"#\s*endif", s) and conds:
                conds.pop()
        code = line.split("//", 1)[0]
        m = re.match(r"\s*(?:class|struct)\s+(?:LS3D_API\s+)?(\w+)\b[^;]*$", code)
        if m:
            pending = m.group(1)
        for m in pattern.finditer(line):
            build = next((c for c in reversed(conds) if c), "both")
            if m.group(2) and m.group(3):
                x86, x64 = int(m.group(2), 16), int(m.group(3), 16)
            elif m.group(2):
                x86, x64 = int(m.group(2), 16), (int(m.group(4), 16), int(m.group(5), 16))
            else:
                x86, x64 = int(m.group(1), 16), None
            cls = override.group(1) if override else stack[-1][0] if stack else None
            out.append((pos + m.start(1), pos + m.end(1), n, cls, build, x86, x64))
        for ch in code:
            if ch == "{":
                depth += 1
                if pending:
                    stack.append((pending, depth))
                    pending = None
            elif ch == "}":
                if stack and stack[-1][1] == depth:
                    stack.pop()
                depth -= 1
            elif ch == ";" and pending:
                pending = None
        pos += len(line)
    return out


def plain_size_equal(t86, t64, typ):
    """Whether a member type is the same size in both builds (a delta into it then stays)."""
    if typ in t86 and typ in t64:
        return t86[typ][0] == t64[typ][0]
    return False


def locate(lay86, lay64, cls, offset):
    """The engine member at the x86 `offset` of `cls`, and the offset's x64 counterpart: (x64, description, problem)."""
    if cls not in lay86 or cls not in lay64:
        return None, None, "no class %s in the engine" % cls
    size86, m86 = lay86[cls]
    size64, m64 = lay64[cls]
    if [x[2] for x in m86] != [x[2] for x in m64]:
        return None, None, "%s: x86's and x64's members differ" % cls
    best = None
    for i, (off, typ, name) in enumerate(m86):
        if off <= offset:
            best = i
    if best is None:
        return None, None, "offset before the first member"
    off86, typ, name = m86[best]
    end86 = next((o for o, _, _ in m86[best + 1:] if o > off86), size86)
    off64 = m64[best][0]
    end64 = next((o for o, _, _ in m64[best + 1:] if o > off64), size64)
    delta = offset - off86
    desc = "%s%s" % (name, "+0x%X" % delta if delta else "")
    if offset >= end86:
        return None, desc, "in padding after %s" % name
    if delta:
        inner = member_layout(lay86, typ)
        if inner and inner in lay64:
            # (Inside a class member: its own layout, x86's and x64's.)
            got, inner_desc, problem = locate(lay86, lay64, inner, delta)
            if problem:
                return None, desc, "inside %s: %s" % (name, problem)
            return off64 + got, "%s.%s" % (name, inner_desc), None
        same = plain_size_equal(lay86, lay64, typ.split()[-1] if typ else "") if typ else (end86 - off86 == end64 - off64)
        if not same:
            return None, desc, "inside %s (%s), whose size changes" % (name, typ or "scalar or array")
    return off64 + delta, desc, None


def member_layout(lay, typ):
    """The layout's name for a member's type: a C_vector's is any instantiation's (they share one), the rest their own."""
    if typ.startswith("?$C_vector@"):
        return "ls3d::C_vector<int>"
    return typ if typ in lay else None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--write", action="store_true")
    ap.add_argument("--table", action="store_true")
    args = ap.parse_args()

    layouts = {}
    for engine in ("ls3df", "ls3drf"):
        headers = sorted(f for f in os.listdir(os.path.join(ROOT, engine, "src", "i3d")) if f.endswith(".h"))
        text = "".join('#include "i3d/%s"\n' % h for h in headers)
        for extra in ("igraph/itexture.h", "igraph/igraph.h", "isnd/isnd.h"):
            if os.path.exists(os.path.join(ROOT, engine, "src", extra)):
                text += '#include "%s"\n' % extra
        layouts[engine] = {arch: report(arch, engine_flags(engine), text, engine) for arch in ("x86", "x64")}
        layouts[engine]["itanium"] = itanium_report(engine_flags(engine) + ["/Dfinal="], text, engine)
    mirror_flags = ["/I" + os.path.join(ROOT, "src")]
    mirror = {}
    for build, extra in (("client", []), ("ds", ["/DHD2_DEDICATED"])):
        mirror[build] = {arch: report(arch, mirror_flags + extra, '#include "ls3d/i3d.h"\n#include "ls3d/igraph.h"\n',
                                      "mirror_" + build)
                         for arch in ("x86", "x64")}
        mirror[build]["itanium"] = itanium_report(mirror_flags + extra, '#include "ls3d/i3d.h"\n#include "ls3d/igraph.h"\n',
                                                  "mirror_" + build)

    text = open(MIRROR, encoding="utf-8").read()
    declared = set()
    for header in MIRROR_HEADERS:
        declared |= set(re.findall(r"^\s*(?:class|struct)\s+(?:LS3D_API\s+)?(?:alignas\(\d+\)\s+)?(\w+)\b[^;]*$",
                                   open(os.path.join(ROOT, "src", "ls3d", header), encoding="utf-8").read(), re.M))
    problems, edits = [], []
    for start, end, line, cls, build, x86, x64 in mirror_fields(text):
        engines = {"client": ["ls3df"], "ds": ["ls3drf"], "both": ["ls3df", "ls3drf"]}[build]
        ecls = ENGINE_NAMES.get(cls, cls)
        if ecls in CLIENT_ONLY:
            engines = ["ls3df"]
        found = {}
        descs = []
        for engine in engines:
            got, desc, problem = locate(layouts[engine]["x86"], layouts[engine]["x64"], ecls, x86)
            if problem:
                problems.append("i3d.h(%d): %s 0x%X (%s): %s" % (line, cls, x86, engine, problem))
            else:
                # (One x64 offset for both ABIs: the Itanium one's must be MSVC's.)
                got_it, _, problem_it = locate(layouts[engine]["x86"], layouts[engine]["itanium"], ecls, x86)
                if problem_it or got_it != got:
                    problems.append("i3d.h(%d): %s 0x%X (%s, %s): x64 0x%X in MSVC's ABI, %s in the Itanium ABI" % (
                        line, cls, x86, engine, desc, got, problem_it or "0x%X" % got_it))
                found[engine] = got
                descs.append("%s %s" % (engine, desc))
        if len(found) != len(engines):
            continue
        values = sorted(set(found.values()))
        # (LS3DF's and LS3DRF's classes can differ: the client's offset, then the server's.)
        new = values[0] if len(values) == 1 else (found["ls3df"], found["ls3drf"])
        shown = "0x%03X" % new if isinstance(new, int) else "0x%03X/0x%03X" % new
        if args.table:
            print("i3d.h(%d) %-22s %-6s 0x%03X -> %s  %s" % (line, cls, build, x86, shown, "; ".join(descs)))
        if x64 != new:
            if not args.write:
                problems.append("i3d.h(%d): %s 0x%X: %s, x64 %s" % (
                    line, cls, x86, "no x64 offset" if x64 is None else "x64 is %s" % x64, shown))
            edits.append((start, end, "LS3D_OFFSET(0x%X, %s)" % (x86, "0x%X" % new if isinstance(new, int)
                                                               else "LS3D_ENGINE(0x%X, 0x%X)" % new)))

    # The mirror's own members: where the engine's member at the same x86 offset is, in both builds; and the sizes
    # of the structures the two share (arrays of them are read, S_IGraphInit is passed), every class or structure
    # of the mirror's headers that the engine has by the same name.
    for build, engine in (("client", "ls3df"), ("ds", "ls3drf")):
        for cls, (size86, members) in mirror[build]["x86"].items():
            ecls = ENGINE_NAMES.get(cls, cls)
            if cls not in declared or ecls not in layouts[engine]["x86"] or cls not in mirror[build]["x64"]:
                continue
            size64 = mirror[build]["x64"][cls][0]
            esize86, esize64 = layouts[engine]["x86"][ecls][0], layouts[engine]["x64"][ecls][0]
            # (An interface's mirror has only its slots; a class whose mirror stops early is smaller: only a
            # structure with data members must be the engine's size.)
            larger = cls in FILLED_BY_ENGINE and size86 >= esize86 and size64 >= esize64
            if members and not any(n == "{vfptr}" for _, _, n in members) and (size86, size64) != (esize86, esize64) \
                    and not larger:
                problems.append("%s (%s): the mirror's size 0x%X / 0x%X (x86 / x64), the engine's 0x%X / 0x%X" % (
                    cls, build, size86, size64, esize86, esize64))
            if members and not any(n == "{vfptr}" for _, _, n in members) and cls in mirror[build]["itanium"] \
                    and ecls in layouts[engine]["itanium"] and not larger \
                    and mirror[build]["itanium"][cls][0] != layouts[engine]["itanium"][ecls][0]:
                problems.append("%s (%s): the mirror's size 0x%X in the Itanium ABI, the engine's 0x%X" % (
                    cls, build, mirror[build]["itanium"][cls][0], layouts[engine]["itanium"][ecls][0]))
            m64 = {name: off for off, _, name in mirror[build]["x64"][cls][1]}
            m_it = {name: off for off, _, name in mirror[build]["itanium"].get(cls, (0, []))[1]}
            for off86, _, name in members:
                if name == "{vfptr}" or name.startswith("I3D_SLOT") or re.match(r"slot\w*$", name):
                    continue
                want, desc, problem = locate(layouts[engine]["x86"], layouts[engine]["x64"], ecls, off86)
                if problem:
                    problems.append("%s::%s (+0x%X, %s): %s" % (cls, name, off86, build, problem))
                elif m64.get(name) != want:
                    problems.append("%s::%s (%s): the mirror's x64 offset 0x%X, the engine's (%s) 0x%X" % (
                        cls, name, build, m64.get(name, -1), desc, want))
                else:
                    want_it, _, problem_it = locate(layouts[engine]["x86"], layouts[engine]["itanium"], ecls, off86)
                    if problem_it or m_it.get(name) != want_it:
                        problems.append("%s::%s (%s): in the Itanium ABI the mirror's offset 0x%X, the engine's (%s) %s"
                                        % (cls, name, build, m_it.get(name, -1), desc,
                                           problem_it or "0x%X" % want_it))

    if args.write and edits:
        for start, end, new in sorted(edits, reverse=True):
            text = text[:start] + new + text[end:]
        open(MIRROR, "w", encoding="utf-8", newline="").write(text)
        print("i3d.h: %d offsets written" % len(edits))
    for p in problems:
        print(p)
    print("engine layout:", "%d problems" % len(problems) if problems else "the mirror matches")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
