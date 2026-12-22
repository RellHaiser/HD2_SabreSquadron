"""Check that the copies of the shared portability headers are identical.

ls3df/, ls3drf/, rw_data/ and ijoy/ each build on their own (ls3df, rw_data and ijoy are subtrees of
their own repositories), so the headers they share cannot live in one place: each keeps a copy.
This compares the copies, ignoring line endings, and fails when one differs.

Usage: python _re/tools/check_shared.py
Edit one copy, then copy it over the others (the list below says which).
"""
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

# Each shared header and the copies of it, relative to the repository's root.
SHARED = {
    "win_types.h": ["ls3df/src/platform/win_types.h", "ls3drf/src/platform/win_types.h", "src/ls3d/win_types.h",
                    "rw_data/src/platform/win_types.h"],
    # The case-insensitive path layer: rw_data's, the game's (os_files) and LS3DF's POSIX platform's (game paths).
    # LS3DRF takes a copy when it uses it.
    "ci_path.h": ["rw_data/src/platform/ci_path.h", "src/common/ci_path.h", "ls3df/src/platform/posix/ci_path.h"],
    # rw_data's public header, and the engines' copies of it.
    "rw_data.h": ["rw_data/include/rw_data.h", "ls3df/src/external/rw_data.h", "ls3drf/src/external/rw_data.h"],
    "layout.h": ["ls3df/src/core/layout.h", "ls3drf/src/core/layout.h", "src/ls3d/layout.h"],
    # Microsoft's rand() on every platform (rw_data has its own, DtaRand).
    "ms_rand.h": ["src/common/ms_rand.h", "ls3df/src/platform/ms_rand.h", "ls3drf/src/platform/ms_rand.h"],
}


def read(rel):
    with open(os.path.join(ROOT, rel), "rb") as f:
        return f.read().replace(b"\r\n", b"\n")


def main():
    ok = True
    for name, copies in SHARED.items():
        missing = [c for c in copies if not os.path.isfile(os.path.join(ROOT, c))]
        if missing:
            print("%s: missing %s" % (name, ", ".join(missing)))
            ok = False
            continue
        first = read(copies[0])
        different = [c for c in copies[1:] if read(c) != first]
        if different:
            print("%s: %s differ from %s" % (name, ", ".join(different), copies[0]))
            ok = False
    print("shared headers: %s" % ("identical" if ok else "DIFFERENT"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
