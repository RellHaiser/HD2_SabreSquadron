"""Case-insensitive file names for the harness's Python checkers, as src/common/ci_path.h for the game.

The game's data names files the Windows way ("tables\\tyres.bin" for Tables/tyres.bin). resolve() turns such a
name into the one the file system uses: '\\' becomes '/', and each part that does not exist as written is looked
up in its directory without regard to case; the first part that matches nothing ends the lookup (it and the rest
are kept as written). On Windows the name is returned unchanged: the file system already does this.
"""
import os


def resolve(path):
    if os.name == "nt":
        return path
    path = path.replace("\\", "/")
    parts = [p for p in path.split("/") if p]
    out = "/" if path.startswith("/") else ""
    for k, part in enumerate(parts):
        here = os.path.join(out, part)
        if not os.path.exists(here):
            found = _match(out or ".", part)
            if not found:
                return os.path.join(out, *parts[k:])
            here = os.path.join(out, found)
        out = here
    return out


def _match(directory, name):
    try:
        names = sorted(os.listdir(directory))
    except OSError:
        return None
    low = name.lower()
    for n in names:
        if n.lower() == low:
            return n
    return None
