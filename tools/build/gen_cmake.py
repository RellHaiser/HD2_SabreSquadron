"""Writes a CMakeLists.txt from tools/build/targets.json: the same sources, include directories, defines, flags,
dependencies and outputs that the build.py scripts use, for a CMake (+ Ninja) build.

Usage: python tools/build/gen_cmake.py [-o CMakeLists.txt]     (default: stdout)

What it is not: the reference. The 32-bit MSVC build of build_game.py, build_rw_data.py and the rest stays the
one whose binaries are compared; CMake adds flags of its own (e.g. /O2 /Ob2 /DNDEBUG in Release and its own
runtime library choice, set here to the static one). The boundary checks stay standalone Python scripts; a
generated build can run them as custom targets. LS3DF and LS3DRF are imported libraries built by their own
build.py, which another work stream is extending.
"""
import argparse
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import toolchain                                                              # noqa: E402

# Flags CMake writes itself, or that only make sense for the scripts' one-command builds.
CMAKE_OWNS = {"/nologo", "/c", "/LD", "-c", "-fsyntax-only", "/MP"}
CONFIGS = {"release": "Release", "checked": "Debug", "debug": "Debug"}
KINDS = {"executable": "add_executable({name} {win32}", "shared_library": "add_library({name} SHARED",
         "objects": "add_library({name} OBJECT"}


def rel(p):
    return os.path.relpath(p, toolchain.ROOT).replace("\\", "/")


def plain_flags(template):
    """The literal flags of a template: placeholders and what CMake owns left out."""
    return [f for f in template if not re.fullmatch(r"\{\w+\}", f) and f not in CMAKE_OWNS and "{" not in f]


def config_flags(fam, family_name):
    """Per-configuration flags as generator expressions."""
    out = []
    for conf, values in fam.get("configs", {}).items():
        for key, flags in values.items():
            if not isinstance(flags, list):
                continue
            if key.endswith("defines"):
                flags = [("/D" if family_name == "msvc" else "-D") + d for d in flags]
            out += ["$<$<CONFIG:%s>:%s>" % (CONFIGS.get(conf, conf), f) for f in flags]
    return out


def q(items, indent="    "):
    return "\n".join(indent + (('"%s"' % i) if (" " in i or ";" in i) else i) for i in items)


def target_block(name, tgt, libs):
    fams = tgt.get("families", ["msvc", "gnu"])
    lines = []
    srcs = [rel(s) for s in toolchain.sources(tgt)]
    if tgt.get("def_file"):
        srcs.append(tgt["def_file"])           # CMake passes a .def among the sources to the linker
    gui = any(f.startswith("/SUBSYSTEM:WINDOWS") for f in tgt.get("msvc", {}).get("link", []))
    head = KINDS[tgt["kind"]].format(name=name, win32="WIN32" if gui else "")
    lines.append("# %s" % tgt.get("description", name))
    lines.append(head.rstrip())
    lines.append(q(srcs))
    lines.append(")")
    lines.append("target_include_directories(%s PRIVATE %s)" % (name, " ".join(tgt.get("include_dirs", []))))
    defines = tgt.get("defines", []) + tgt.get("late_defines", [])
    if defines:
        lines.append("target_compile_definitions(%s PRIVATE %s)" % (name, " ".join(defines)))
    for fam_name in ("msvc", "gnu"):
        fam = tgt.get(fam_name)
        if not fam or fam_name not in fams:
            continue
        cond = "MSVC" if fam_name == "msvc" else "NOT MSVC"
        opts = plain_flags(fam.get("compile", [])) + config_flags(fam, fam_name)
        if "{arch}" in fam.get("compile", []):
            x86 = toolchain.data()["families"][fam_name]["arch"]["x86"]
            opts += ["$<$<EQUAL:${CMAKE_SIZEOF_VOID_P},4>:%s>" % f for f in x86]
        if "{common}" in fam.get("compile", []):
            opts += toolchain.data()["families"]["gnu"]["common"]
        lines.append("if(%s)" % cond)
        if opts:
            lines.append("  target_compile_options(%s PRIVATE\n%s)" % (name, q(opts, "      ")))
        if fam_name == "msvc":
            link = [f for f in plain_flags(fam.get("link", [])) if not f.startswith(("/MACHINE", "/DLL", "/DEF", "/SUBSYSTEM"))]
            if "link_laa" in fam:
                link.append(fam["link_laa"])
            if tgt.get("outputs", {}).get("stack"):
                link.append("/STACK:" + tgt["outputs"]["stack"])
            if link:
                lines.append("  target_link_options(%s PRIVATE\n%s)" % (name, q(link, "      ")))
            if fam.get("libs"):
                lines.append("  target_link_libraries(%s PRIVATE %s)" % (name, " ".join(fam["libs"])))
        lines.append("endif()")
    deps = [d for d in tgt.get("deps", []) if d in libs]
    if deps and tgt["kind"] != "objects":
        lines.append("target_link_libraries(%s PRIVATE %s)" % (name, " ".join(deps)))
    out = tgt.get("outputs", {}).get("binary")
    if out and tgt["kind"] != "objects":
        lines.append("set_target_properties(%s PROPERTIES OUTPUT_NAME %s)" % (name, os.path.splitext(out)[0]))
    block = "\n".join(lines)
    if fams == ["msvc"]:
        block = "if(MSVC)\n" + block + "\nendif()"
    return block


def generate():
    d = toolchain.data()
    parts = ["# Generated by tools/build/gen_cmake.py from tools/build/targets.json: edit those, not this file.",
             "cmake_minimum_required(VERSION 3.21)",
             "project(HD2_SabreSquadron CXX)",
             "set(CMAKE_CXX_STANDARD 17)",
             "set(CMAKE_CXX_STANDARD_REQUIRED ON)",
             'set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")',
             ""]
    libs = {}
    for name, lib in d["libraries"].items():
        if lib["kind"] == "external":
            parts.append("# %s: built by `%s`, imported here." % (name, lib["build"]))
            parts.append("add_library(%s SHARED IMPORTED)" % name)
            parts.append('set_target_properties(%s PROPERTIES IMPORTED_IMPLIB "${CMAKE_CURRENT_SOURCE_DIR}/%s/%s")'
                         % (name, lib["dir"], lib["msvc_import_lib"]))
            parts.append("")
        libs[name] = lib
    for name in d["targets"]:
        tgt = toolchain.target(name)
        if tgt["kind"] == "objects":
            continue                           # (the compile check: a CMake build compiles everything anyway)
        parts.append(target_block(name, tgt, libs))
        parts.append("")
    parts.append("# The boundary checks stay standalone scripts; e.g.:")
    parts.append("find_package(Python3 COMPONENTS Interpreter)")
    parts.append("if(Python3_FOUND)")
    parts.append("  add_custom_target(link_check COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/_re/tools/link_check.py)")
    parts.append("endif()")
    return "\n".join(parts) + "\n"


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("-o", "--output")
    args = ap.parse_args()
    text = generate()
    if args.output:
        with open(args.output, "w", newline="\n") as fh:
            fh.write(text)
    else:
        sys.stdout.write(text)


if __name__ == "__main__":
    main()
