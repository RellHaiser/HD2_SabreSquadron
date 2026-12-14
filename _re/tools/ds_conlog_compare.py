"""Compares two ds_conlog.exe logs (the original server's and the port's): the console lines in order, without the
times, the tool's own lines (start, breakpoint, the console window's handle) and the echo of a typed command (the port's
AddLine is inlined into SubmitInputLine, so its echoes are not seen; the original's are). Exit 1 when they differ.

Usage: python ds_conlog_compare.py ORIGINAL.log PORT.log
"""
import difflib
import sys

TOOL = ("(start)", "(breakpoint)", "(timeout)")


def lines(path):
    out = []
    typed = None
    for raw in open(path, encoding="latin-1"):
        raw = raw.rstrip("\r\n")
        _, _, text = raw.partition(" ")
        if text.startswith(TOOL):
            continue
        if text.startswith("(typed) "):
            typed = text[len("(typed) "):]
        elif typed is not None and text == ">" + typed:
            typed = None
            continue
        out.append(text)
    return out


def main():
    a, b = lines(sys.argv[1]), lines(sys.argv[2])
    diff = list(difflib.unified_diff(a, b, "original", "port", lineterm="", n=2))
    if not diff:
        print("same: %d lines" % len(a))
        return 0
    print("\n".join(diff))
    return 1


if __name__ == "__main__":
    sys.exit(main())
