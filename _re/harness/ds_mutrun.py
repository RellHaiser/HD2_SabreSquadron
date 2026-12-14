"""Mutants in server mode: mutrun.py over a suite of ds_translate.py's translated tree, against the server's original.

    python ds_mutrun.py BAT MUTATIONS WORK [--tree DIR] [--jobs N] [--wrapper SRC] [--extra SRC ...] [--inc DIR ...]
                  [--pass REGEX] [--timeout S] [--only LABEL ...]

BAT: the suite's build script, relative to _re/harness (net/build_cmds.bat). MUTATIONS: a mutation list whose ROOT is
the tree (the lists under _re/harness name ROOT relative to themselves: run the tree's copy). --tree: the translated
tree (default T:\\mutwork\\dsp2\\tree; ds_translate.py --all --work T:\\mutwork\\dsp2 makes it). The build script's g++
line gives the options mutrun.py does not read itself: -include of the fakes, -DHD2_DS_* switches, the libraries;
-DHD2_DEDICATED, the server stubs and original_exe.cpp are always added, the image base 0x20000000 too.
--wrapper: the suite's source that #includes the mutated file (app_diff.cpp); --extra: more sources the line links
from outside src/ (repository paths: _re/harness/script/ga_calls.s), --inc their include directories; --pass: the
passing run's regex when the summary is not "NAME: N checks, 0 failures".
Mutants that survive here were run against the server's original; equivalents are listed in each list's header.
"""
import argparse
import os
import re
import subprocess
import sys

DS_EXE = r"H:\Other HD2 Files\HD2DS_SabreSquadron.exe"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("bat")
    ap.add_argument("mutations")
    ap.add_argument("work")
    ap.add_argument("--tree", default=r"T:\mutwork\dsp2\tree")
    ap.add_argument("--jobs", default="6")
    ap.add_argument("--wrapper")
    ap.add_argument("--extra", nargs="*", default=[])
    ap.add_argument("--inc", nargs="*", default=[], help="more include directories (repository paths)")
    ap.add_argument("--pass", dest="passing")
    ap.add_argument("--timeout", default="120")
    ap.add_argument("--only", nargs="*", default=[], help="only these mutants (their labels)")
    args = ap.parse_args()
    hdir = os.path.join(args.tree, "_re", "harness")
    line = next(l for l in open(os.path.join(hdir, *args.bat.split("/")), encoding="latin-1") if l.startswith("g++"))
    defs = ["-DHD2_DEDICATED"] + ["-include " + m for m in re.findall(r"-include (\S+\.h)", line)] + \
        re.findall(r"-DHD2_DS_\w+", line)
    libs = ["-Wl,--image-base=0x20000000"] + re.findall(r"(?<!\S)-l\w+", line)
    env = dict(os.environ, HD2_ORIGINAL_EXE=DS_EXE, MUT_HARNESS=os.path.dirname(args.bat),
               MUT_BAT=os.path.basename(args.bat), MUT_DEFS=" ".join(defs), MUT_LDFLAGS=" ".join(libs),
               MUT_EXTRA_SRCS=";".join(["_re/harness/ds_server_stubs.cpp", "_re/harness/collision/original_exe.cpp"]
                                       + args.extra),
               MUT_EXTRA_INC=";".join(["_re/harness/collision", "_re/harness/interface"] + args.inc),
               MUT_TIMEOUT=args.timeout)
    if args.wrapper:
        env["MUT_WRAPPER"] = args.wrapper
    if args.passing:
        env["MUT_PASS"] = args.passing
    print("defs:", " ".join(defs), "| libs:", " ".join(libs), flush=True)
    sys.exit(subprocess.run([sys.executable, os.path.join(hdir, "mutrun.py"), args.mutations, args.work, args.jobs] + args.only,
                            env=env, cwd=hdir).returncode)


if __name__ == "__main__":
    main()
