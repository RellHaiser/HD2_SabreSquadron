"""Server-mode mutants on a suite by its run_suites.py name: mutrun.py over ds_translate.py's tree, with everything the
suite's bat line uses (ds_mutrun.py reads only part of it).

    python ds_mutsuite.py SUITE LIST [LABEL ...]

SUITE: run_suites.py's name (human.remote). LIST: a ds_mutations.py list (repository path; its copy in the tree is run).
From the bat's main g++ line (the one naming the most %SRC% sources): every -D and -include, the -I directories, the
--wrap options and @response files, set variables such as %WRAP%, the -l libraries, the objects other g++ lines build
(built first, into OBJS), the .s and outside .cpp sources. A list source the line does not link is mutated through
the local source that #includes it (MUT_WRAPPER). The original is the server's (HD2_ORIGINAL_EXE); EQUIPMENT_SAVE is
the user's temp copy, as run_suites.py finds it. Env DS_JOBS (default 4), DS_TIMEOUT (seconds, default 300), DS_TREE
(default T:\\mutwork\\dsp2\\tree), DS_WORK (default T:\\mutwork\\dsm\\SUITE).
"""
import os, re, shutil, subprocess, sys

REPO = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
TREE = os.environ.get("DS_TREE", r"T:\mutwork\dsp2\tree")
HARNESS = os.path.join(REPO, "_re", "harness")
GXX = r"C:\nim-2.2.6\dist\mingw32\bin\g++.exe"

suite, list_path, labels = sys.argv[1], sys.argv[2], sys.argv[3:]
WORK = os.environ.get("DS_WORK", r"T:\mutwork\dsm\%s" % suite.replace(".", "_"))
OBJS = os.path.join(WORK, "objs")

rs = open(os.path.join(HARNESS, "run_suites.py"), encoding="utf-8").read()
m = re.search(r'T\("%s",\s*"([^"]+)"' % re.escape(suite), rs)
if not m:
    sys.exit("no suite " + suite)
bat = m.group(1)
hdir = os.path.dirname(bat)
base = os.path.join(TREE, "_re", "harness", hdir)

rel_list = os.path.relpath(os.path.abspath(list_path), REPO)
tree_list = os.path.join(TREE, rel_list)
shutil.copy(os.path.join(REPO, rel_list), tree_list)
spec_text = open(tree_list, encoding="utf-8").read()
sources = sorted(set(re.findall(r"os\.path\.join\(ROOT, '(src/[^']+)'\)", spec_text)))
text = open(os.path.join(base, os.path.basename(bat)), encoding="latin-1").read()
sets = {}
for l in text.splitlines():
    mm = re.match(r"set (\w+)=(.*)$", l)
    if mm:
        sets[mm.group(1)] = mm.group(2)


def expand(s):
    s = s.replace("%TEMP%", OBJS)
    s = s.replace("%SRC%", r"..\..\..\src")
    for k, v in sets.items():
        if k not in ("PATH", "SRC"):
            s = s.replace("%" + k + "%", v)
    return s


if os.path.isdir(WORK):
    shutil.rmtree(WORK)
os.makedirs(OBJS)
glines = [l for l in text.splitlines() if l.startswith("g++")]
line = max(glines, key=lambda l: l.count("%SRC%"))
env = dict(os.environ, PATH=r"C:\nim-2.2.6\dist\mingw32\bin;" + os.environ["PATH"])
# Helper lines (-c ... -o obj): built here.
for l in glines:
    if l is line:
        continue
    cmd = expand(l).replace(" 2>&1", "")
    cmd = cmd.replace("g++", '"%s"' % GXX, 1)
    rr = subprocess.run(cmd, shell=True, cwd=base, capture_output=True, text=True, env=env)
    print("helper:", "ok" if rr.returncode == 0 else "FAILED " + rr.stderr[-800:])

toks = expand(line).replace('"', "").split()
defs, incs, ld, extras = [], [], ["-Wl,--image-base=0x20000000"], []
skip_defs = {"-DLS3D_API=", "-DRW_DATA_API="}
i = 0
while i < len(toks):
    t = toks[i]
    if t == "-include":
        defs += ["-include", toks[i + 1]]
        i += 2
        continue
    if t.startswith("-D") and t not in skip_defs:
        defs.append(t)
    elif t.startswith("-I"):
        p = os.path.normpath(os.path.join(base, t[2:]))
        if os.path.normpath(os.path.join(TREE, "src")) != p:
            incs.append(os.path.relpath(p, TREE).replace("\\", "/"))
    elif t.startswith("@"):
        ld.append("@" + os.path.normpath(os.path.join(base, t[1:])))
    elif t.startswith("-Wl,--wrap") or re.match(r"-l\w+$", t):
        ld.append(t)
    elif t.endswith((".o", ".obj")):
        ld.append(t)
    elif t.endswith(".s"):
        extras.append(os.path.relpath(os.path.normpath(os.path.join(base, t)), TREE).replace("\\", "/"))
    elif t.endswith(".cpp") and ("\\" in t or "/" in t) and not t.startswith(r"..\..\..\src"):
        p = os.path.normpath(os.path.join(base, t))
        extras.append(os.path.relpath(p, TREE).replace("\\", "/"))
    i += 1
incs = list(dict.fromkeys(incs))
if "-DHD2_DEDICATED" not in defs:  # (the translated bats have it; kept for a bat without)
    defs.insert(0, "-DHD2_DEDICATED")

linked = {t.split("\\", 1)[1].replace("\\", "/") for t in line.split() if t.startswith("%SRC%\\")}
wrapper = None
for s in sources:
    if s[len("src/"):] in linked:
        continue
    name = os.path.basename(s)
    for tok in line.split():
        if tok.endswith(".cpp") and "\\" not in tok and "/" not in tok:
            body = open(os.path.join(base, tok), encoding="latin-1").read()
            if re.search(r'#include\s+"[^"]*%s"' % re.escape(name), body):
                if wrapper and wrapper != tok:
                    sys.exit("two wrappers: %s, %s" % (wrapper, tok))
                wrapper = tok
    if not wrapper:
        print("WARNING: %s neither linked nor included by a local source" % s)

menv = dict(os.environ, HD2_ORIGINAL_EXE=r"H:\Other HD2 Files\HD2DS_SabreSquadron.exe", MUT_HARNESS=hdir,
            MUT_BAT=os.path.basename(bat), MUT_DEFS=" ".join(defs), MUT_LDFLAGS=" ".join(ld),
            MUT_EXTRA_SRCS=";".join(extras), MUT_EXTRA_INC=";".join(incs),
            MUT_TIMEOUT=os.environ.get("DS_TIMEOUT", "300"),
            EQUIPMENT_SAVE=os.path.join(os.environ.get("LOCALAPPDATA", ""), "Temp", "eq_saves", "original_SMCAM_quick.sav"))
if wrapper:
    menv["MUT_WRAPPER"] = wrapper
print("DEFS:", " ".join(defs))
print("LD:", " ".join(x if "--wrap" not in x else "wrap" for x in ld)[:300])
print("EXTRA:", ";".join(extras), "| INC:", ";".join(incs), "| WRAPPER:", wrapper)
sys.stdout.flush()
subprocess.run([sys.executable, os.path.join(TREE, "_re", "harness", "mutrun.py"), tree_list, WORK,
                os.environ.get("DS_JOBS", "4")] + labels, env=menv, cwd=os.path.join(TREE, "_re", "harness"))
