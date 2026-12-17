"""Runs a harness build script (.bat) on Linux, macOS or FreeBSD: its lines translated, not a shell.

    python3 _re/harness/posix_bat.py BAT [ARG ...]

The harness scripts use a small part of cmd.exe, and this is that part:
  rem, echo, @echo, setlocal, endlocal           ignored (echo prints)
  set NAME=VALUE                                 PATH is left alone (the Windows compiler's folder)
  cd [/d] DIR, pushd DIR, popd, mkdir/md DIR
  copy [/y] A B, del [/q] FILE ...
  if [/I] [not] "A"=="B" ...,  if [not] exist PATH ...,  ( ... ) blocks
  exit /b N, CMD || exit /b N, >nul 2>nul 2>&1   (redirections dropped)
  g++ / gcc ...                                  the host's compiler; Windows-only options dropped
  any other command                              run as a program (a test executable)
Anything else is an error: a script that needs more must say so, not be half-run.

%~dp0 is the script's folder (with a trailing /), %1..%9 the arguments, %NAME% the variables (the
environment's first). Backslashes become slashes; H:\\HD2_Unpacked (the unpacked game data, hard-coded
in some scripts) becomes $HD2_UNPACKED when that is set. The exit code is that of the last command, as
`cmd /c call` gives it. POSIX_BAT_CXXFLAGS adds options to every compiler line (-g, -fsanitize=address).
"""
import os
import re
import shlex
import shutil
import subprocess
import sys

# Options of the Windows (MinGW, 32-bit) builds that mean nothing, or the wrong thing, here.
WINDOWS_LIBS = {"ws2_32", "winmm", "dbghelp", "ole32", "oleaut32", "uuid", "gdi32", "user32", "kernel32", "advapi32",
                "shell32", "comdlg32", "imm32", "version", "dinput8", "dxguid", "ddraw", "dsound", "iphlpapi",
                "psapi", "shlwapi", "setupapi", "mswsock", "comctl32"}
DROP_PREFIXES = ("-Wl,--image-base", "-Wl,--enable-auto-image-base", "-Wl,--large-address-aware", "-static",
                 "-mwindows", "-mconsole", "-municode")

# What MinGW's compiler predefines and the tests' stubs rely on: the calling-convention keywords (empty here, as
# ls3d/win_types.h makes them; x86-64 has one convention).
MINGW_PREDEFINED = ["-D__stdcall=", "-D__cdecl=", "-D__thiscall=", "-D__fastcall="]


class BatError(Exception):
    pass


def logical_lines(text):
    """The script's lines, ^-continued ones joined."""
    text = re.sub(r"\^[ \t]*\r?\n[ \t]*", " ", text)
    return [l.strip() for l in text.splitlines()]


def compiler_args(toks):
    out = []
    i = 0
    while i < len(toks):
        t = toks[i]
        if t.startswith("-l") and t[2:].lower() in WINDOWS_LIBS:
            pass
        elif t == "-l" and i + 1 < len(toks) and toks[i + 1].lower() in WINDOWS_LIBS:
            i += 1
        elif t.startswith(DROP_PREFIXES):
            pass
        else:
            out.append(t)
        i += 1
    return out


class Script:
    def __init__(self, bat, args, env=None, out=None):
        self.bat = os.path.abspath(bat)
        self.here = os.path.dirname(self.bat) + "/"
        self.args = list(args)
        self.env = dict(os.environ if env is None else env)
        self.cwd = os.path.dirname(self.bat)
        self.stack = []
        self.code = 0
        self.out = out or sys.stdout

    # ---- text
    def var(self, name):
        for k, v in self.env.items():
            if k.upper() == name.upper():
                return v
        return None

    def sub(self, s):
        s = s.replace("%~dp0", self.here)
        s = re.sub(r"%~?(\d)", lambda m: self.arg(int(m.group(1))), s)

        def one(m):
            v = self.var(m.group(1))
            return m.group(0) if v is None else v
        s = re.sub(r"%([A-Za-z_][A-Za-z_0-9]*)%", one, s)
        data = self.var("HD2_UNPACKED")
        if data:
            s = re.sub(r"[Hh]:[\\/]HD2_Unpacked", lambda m: data.replace("\\", "/"), s)
        return s.replace("\\", "/")

    def arg(self, n):
        if n == 0:
            return self.bat
        return self.args[n - 1] if n <= len(self.args) else ""

    def path(self, p):
        p = p.strip().strip('"')
        return os.path.normpath(os.path.join(self.cwd, p))

    def say(self, text):
        self.out.write(text + "\n")
        self.out.flush()

    # ---- conditions
    def condition(self, rest):
        """`if` with its condition parsed: (true?, the command after it)."""
        m = re.match(r"(/I\s+)?(not\s+)?(.*)$", rest, re.I)
        icase, neg, rest = bool(m.group(1)), bool(m.group(2)), m.group(3)
        m = re.match(r'exist\s+("[^"]*"|\S+)\s*(.*)$', rest, re.I)
        if m:
            ok = os.path.exists(self.path(m.group(1)))
            return ok != neg, m.group(2)
        m = re.match(r'errorlevel\s+(\d+)\s*(.*)$', rest, re.I)
        if m:
            ok = self.code >= int(m.group(1))
            return ok != neg, m.group(2)
        m = re.match(r'("[^"]*"|\S+?)\s*==\s*("[^"]*"|\S+)\s*(.*)$', rest)
        if m:
            a, b = m.group(1).strip('"'), m.group(2).strip('"')
            ok = a.lower() == b.lower() if icase else a == b
            return ok != neg, m.group(3)
        raise BatError("unsupported if: if " + rest)

    # ---- running
    def run(self):
        lines = logical_lines(open(self.bat, encoding="latin-1").read())
        # Blocks: a line ending in "(" opens one, a line ")" (or ") else (") closes it.
        skip = []            # per open block: True when its body is skipped
        for raw in lines:
            line = raw
            if not line or line.startswith("::"):
                continue
            if line == ")":
                if not skip:
                    raise BatError("unbalanced )")
                skip.pop()
                continue
            if any(skip):
                if line.endswith("("):
                    skip.append(True)
                continue
            r = self.statement(line)
            if r == "open-true":
                skip.append(False)
            elif r == "open-false":
                skip.append(True)
            elif r == "exit":
                break
        return self.code

    def statement(self, line):
        """One line (or the command after an if). Returns 'exit', 'open-true', 'open-false' or None."""
        low = line.lower()
        word = low.split(None, 1)[0] if low else ""
        if word in ("rem", "@rem", "setlocal", "endlocal") or low.startswith("@echo") or low.startswith("echo off") \
                or low.startswith("echo on"):
            return None
        if word == "echo" or low.startswith("echo."):
            self.say(self.sub(line[5:]))
            return None
        if word == "if":
            ok, rest = self.condition(self.sub(line[2:].strip()))
            rest = rest.strip()
            if rest == "(":
                return "open-true" if ok else "open-false"
            if ok and rest:
                return self.statement(rest)
            return None
        # (Runs of `A || exit /b N`.)
        alt = None
        m = re.match(r"(.*?)\s*\|\|\s*(.*)$", line)
        if m:
            line, alt = m.group(1), m.group(2)
        r = self.simple(line)
        if alt is not None and self.code != 0:
            keep = self.code
            r = self.simple(alt)
            if self.code == 0 and alt.lower().startswith("exit"):
                self.code = keep
        return r

    def simple(self, line):
        line = re.sub(r"\s*\d?>\s*nul\b", "", line, flags=re.I)
        line = re.sub(r"\s*2>&1", "", line)
        low = line.lower()
        word = low.split(None, 1)[0] if low else ""
        rest = line[len(word):].strip()
        if word == "set":
            if rest.startswith("/"):
                raise BatError("unsupported set: " + line)
            name, _, value = rest.strip('"').partition("=")
            if name.strip().upper() != "PATH":
                self.env[name.strip()] = self.sub(value)
            return None
        if word in ("cd", "chdir"):
            d = re.sub(r"^/d\s+", "", rest, flags=re.I)
            self.cwd = self.path(self.sub(d))
            return None
        if word == "pushd":
            self.stack.append(self.cwd)
            self.cwd = self.path(self.sub(rest))
            return None
        if word == "popd":
            self.cwd = self.stack.pop() if self.stack else self.cwd
            return None
        if word in ("mkdir", "md"):
            for p in shlex.split(self.sub(rest)):
                os.makedirs(self.path(p), exist_ok=True)
            self.code = 0
            return None
        if word == "del" or word == "erase":
            for p in shlex.split(self.sub(rest)):
                if p.startswith("/"):
                    continue
                try:
                    os.remove(self.path(p))
                except FileNotFoundError:
                    pass
            self.code = 0
            return None
        if word == "copy":
            parts = [p for p in shlex.split(self.sub(rest)) if p.lower() not in ("/y", "/b", "/v")]
            if len(parts) != 2:
                raise BatError("unsupported copy: " + line)
            try:
                shutil.copyfile(self.path(parts[0]), self.path(parts[1]))
                self.code = 0
            except OSError as e:
                self.say("copy: %s" % e)
                self.code = 1
            return None
        if word == "exit":
            m = re.match(r"/b\s*(\d*)", rest, re.I)
            if not m:
                raise BatError("unsupported exit: " + line)
            self.code = int(m.group(1) or 0)
            return "exit"
        if word in ("goto", "call", "for", "start", "move", "xcopy", "robocopy", "shift") or word.startswith(":"):
            raise BatError("unsupported command: " + line)
        toks = shlex.split(self.sub(line))
        if not toks:
            return None
        exe = toks[0]
        if exe in ("g++", "gcc", "c++", "clang++", "clang"):
            compiler = os.environ.get("CXX" if exe.endswith("++") else "CC", exe)
            toks = shlex.split(compiler) + MINGW_PREDEFINED + compiler_args(toks[1:]) + \
                shlex.split(self.env.get("POSIX_BAT_CXXFLAGS", ""))
        elif "/" in exe:
            toks[0] = self.path(exe)
        self.out.flush()
        try:
            r = subprocess.run(toks, cwd=self.cwd, env=self.env)
            self.code = r.returncode
            if r.returncode < 0:
                self.say("posix_bat: %s ended by signal %d" % (os.path.basename(toks[0]), -r.returncode))
        except OSError as e:
            self.say("%s: %s" % (toks[0], e))
            self.code = 9009
        return None


def main(argv):
    if len(argv) < 2:
        sys.exit(__doc__)
    try:
        code = Script(argv[1], argv[2:]).run()
    except BatError as e:
        print("posix_bat: %s: %s" % (argv[1], e), flush=True)
        code = 2
    # (cmd's exit codes are 32-bit; a POSIX one is a byte, and a signal is negative here.)
    return code if 0 <= code < 256 else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
