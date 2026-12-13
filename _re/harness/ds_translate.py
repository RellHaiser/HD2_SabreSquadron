"""Runs a client suite against the dedicated server's original (the server review's harness mode).

The suites call the client's original (HD2_SabreSquadron_unpacked.exe) by its addresses, written as literals all over
the harness sources (OriginalAt, RedirectOriginal, raw globals, IAT slots, patch points inside functions). This copies
src/ and _re/harness/ to a work folder, rewrites every client address in the harness copy to the server's, adds
-DHD2_DEDICATED to the suite's g++ lines (the port side compiled as the server: LS3DRF's slots from src/ls3d), and runs
the suite with HD2_ORIGINAL_EXE set to HD2DS_SabreSquadron.exe (which imports LS3DRF.dll).

Address map (from _re/tools/ds_compare.py's ds_pairs.json):
  function starts     the pair map, else a function of the same shape, else one between the neighbours' pairs;
  inside a function   the same instruction index in the server's copy (pairs whose instruction counts are equal);
  IAT slots           by DLL and import name;
  globals             the data map voted by ds_compare.py; an address without a vote takes the delta of the nearest
                      voted address below it when the nearest above (within 0x400 bytes) has the same delta.
Anything else in the client's image range is left as it is and listed (it may be a plain number).

The suite's functions are listed with their ds_compare verdicts: a suite of "same" functions must pass unchanged; one
that calls server versions (length / code) shows where the server's original differs.

Usage: python ds_translate.py BAT [--work DIR] [--run] [--keep]
  BAT    the suite's build script, relative to _re/harness (e.g. net/build_bits.bat)
"""
import argparse
import ast
import bisect
import collections
import difflib
import glob
import json
import os
import re
import shutil
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "_re", "tools"))
import ds_compare  # noqa: E402
import ds_vtslots  # noqa: E402  (here: the harness folder is the script's own)

DS_EXE = r"H:\Other HD2 Files\HD2DS_SabreSquadron.exe"
CL_EXE = r"H:\Other HD2 Files\HD2_SabreSquadron_unpacked.exe"
LITERAL = re.compile(r"(?<!DS_ONLY\()(?<!DS )\b0x00(?!7[fF]{5})([4-9a-bA-B][0-9a-fA-F]{5})(?=[uUlL]*\b)")    # (0x00773ef0u too)
# (0x007FFFFF is a float's mantissa, never an address. DS_ONLY(0x...) and comments' "DS 0x...": server addresses in a harness file, left as they are.)
HEX = re.compile(r"0x([0-9a-fA-F]+)")
# A fake scene's field by its LS3DF.dll offset (part 4d): "scene + 0x1F8", "W().scene, 0x15C", "g_gameScene) + 0x15C",
# "g_scenes[0], 0x1F8", "scene, uint32_t(0x244 + ...": the active camera, the primary / backdrop / omni sectors, the
# first-person root, the viewport. (Not the camera module's m_sceneCamera, +0x244 there.)
SCENE_FIELD = re.compile(r"(?i)(scene(?!\w*camera)\w*(?:\(\))?(?:\.\w+)?(?:\[[^\]]*\])?\)?\s*[+,]\s*(?:uint32_t\()?)0x(15C|1F8|1FC|200|204|244)\b")
SCRATCH_FIRST, SCRATCH_END = 0xA20000, 0xA4A000      # original_exe.h's kAbsentDataFirst / End
DATA_SECTIONS = (".rdata", ".data", ".tls", ".bss")
# Pairs read by hand where ds_compare.py's are wrong or missing (part 4c): client -> server.
PAIR_FIXES = {
    0x007D35D0: (0x0080C4A0, 1, "C_MenuSoldier::Render"),   # (empty)
    # (Part 4f: the server's empty versions, found by comparing the paired vtables slot by slot.)
    0x00436820: (0x0045B0D0, 3, "C_SoundModule::Tick"),
    0x004368D0: (0x0045B130, 3, "C_SoundModule::Update"),
    0x00436840: (0x0045B110, 3, "C_SoundModule::SetDopplerWobble"),
    0x00436F60: (0x0045B260, 3, "C_SoundModule::PlayMusic"),
    0x004370F0: (0x0045B280, 3, "C_SoundModule::SetBackgroundMusic"),
    0x00443F30: (0x004641B0, 3, "C_ParticlesModule::StartMission"),
    0x00443FE0: (0x004641D0, 3, "C_ParticlesModule::StopMission"),
    0x00444110: (0x004641F0, 3, "C_ParticlesModule::LoadMissionData"),
    0x00444130: (0x00464210, 3, "C_ParticlesModule::FreeMissionData"),
    0x004455A0: (0x00464290, 3, "C_ParticlesModule::Tick"),
    0x004455B0: (0x004642B0, 3, "C_ParticlesModule::Update"),
    0x00447730: (0x00464230, 3, "C_ParticlesModule::RestartMission"),
    0x0051BD50: (0x004BD8B0, 5, "OpenSound"),
    0x0069BB40: (0x006DC840, 1, "C_game::Render"),
    0x00724740: (0x0077BCC0, 3, "StartVoiceClient"),    # the server's is empty (ret 4), not StartVoiceServer's
    0x00724720: (0x0077BC90, 25, "StopVoiceServer"),    # (+0x10 deleted) unpaired
    0x0072D590: (0x00786EB0, 0, "the replication's factory"),       # (C_NetGame::MakeReplication's +0xE4)
    0x0072D5C0: (0x00786EF0, 0, "the replication's state reader"),  # (+0xE0)
    # (Part 4d: functions the index does not start, inside its FUN_00635710 / RenameProfileName; their callers' server
    # copies, "same", name them through thunks 0x0040a614 / 0x0040c7b1.)
    0x00635980: (0x00668C60, 0, "IgnoreServer"),
    0x006AEF40: (0x006F0030, 152, "DeleteProfile"),
    # (The learned pair put it on ApplyMouse's, DS 0x006f58e0, an empty ret on the server; its copy is the one before.)
    0x006B35F0: (0x006F58B0, 32, "ApplyMusicVolume"),
    # (Part 4e: the application core, read by hand from WinMain's calls; the server's lack the window, sound and input.)
    0x006DB440: (0x00724800, 286, "InitGraphics"),
    0x006DB650: (0x00724970, 52, "SetWindowTitle"),
    0x006DB700: (0x007249C0, 1, "InitSound"),
    0x006DC390: (0x00725690, 171, "InitGame"),
    0x006DC770: (0x00725770, 465, "ShutdownGame"),
    0x006DCEB0: (0x00725C80, 1311, "RunGame"),
    0x006DB430: (0x007247E0, 1, "IgnoreEngineError"),   # (passed as the thunk 0x00404368)
    0x006E1AD0: (0x0072B7E0, 470, "OnFatalError"),      # (0x0040a92f)
    0x006C2410: (0x00708230, 2853, "C_GameApp::UpdateClient"),
    0x006C5320: (0x0071BA70, 14, "the shadow cache's names' begin"),
    0x007E2060: (0x0081E620, 6, "CoUninitialize"),      # (import jumps)
    0x007E5374: (0x008218E6, 6, "TEV"),
    0x007E53B6: (0x00821922, 6, "dtaCreate"),
    # (Part 4f: changed functions, each the only unpaired one between its neighbours' pairs, or called at its callers' place.)
    0x00720710: (0x00776940, 1430, "the console variables' command line"),
    0x00787080: (0x007F5FE0, 536, "OnModelChanged"),
    0x006C1210: (0x00706BD0, 1108, "C_GameApp::StartStep"),
    0x0044F4D0: (0x0046A750, 3, "C_ShotManager::SprayBlood"),       # (an empty ret 8)
    0x00445800: (0x0043E010, 3, "the particles' Destroy"),          # (an empty ret)
    0x00782CD0: (0x007F0D70, 22, "C_HumanMorph::Reset"),
    # (Part 4f: lined up with the absent callee in the pairs' call lists, two or more callers or a body alike.)
    0x004922A0: (0x004A7860, 1, "C_FirstPersonView::Refresh"),      # (an empty ret)
    0x00481080: (0x0049F810, 0, "S_VolumetricCone's constructor"),
    0x00501CB0: (0x004F52F0, 3, "C_Vehicle::UpdateLamps"),          # (an empty ret 4)
    0x006A88E0: (0x006EC250, 0, "C_KeyBindings::ApplyMode"),
    0x006A8940: (0x006EC270, 32, "C_KeyBindings::SetMode"),
    0x006C0FC0: (0x00706BB0, 11, "C_GameApp::StartIntro"),          # (no movie)
    0x006C95B0: (0x0070DA40, 5, "GameRenderCallback"),              # (only returns 0)
    0x006C23E0: (0x00708210, 14, "C_GameApp::EndClientUpdate"),     # (no command posted)
    0x006C57C0: (0x00723C20, 14, "FUN_006c57c0"),
    0x006E9170: (0x00733350, 304, "DeleteTree"),                    # (not in the index)
    # (Part 4h: the vehicle's small getters, paired by position one function off; read by hand.)
    0x004F4C50: (0x004E6B70, 30, "C_Vehicle::GetEngineRpm"),
    0x004F4C70: (0x004E6BA0, 12, "C_Vehicle::FUN_004f4c70"),         # (the +0x600 flag's bit 3)
    0x004F4C80: (0x004E6BC0, 23, "C_Vehicle::GetSize"),
    0x004F4CA0: (0x004E6BF0, 23, "C_Vehicle::FUN_004f4ca0"),
    # (2026-12-13: the server's emptied StartSwimSound, its sound request's Init only; nothing calls it, and
    # ds_compare.py pairs dead server copies only when they are the same code.)
    0x00770A40: (0x007DA670, 22, "C_HumanLocomotion::StartSwimSound"),
    0x004F4CC0: (0x004E6C20, 296, "C_Vehicle::FUN_004f4cc0"),
    0x004FBB40: (0x004EE6A0, 3, "empty_function_4fbb40"),           # (an empty ret 8, as 0x004fbb30)
}
# Data paired by hand: vtables the server's StartStep and UpdateClient store at the client's places, off by one
# neighbour in the alignment.
DATA_FIXES = {
    0x00815BFC: 0x008558C4,     # C_VideoState's
    0x00815BC8: 0x00855BDC,     # C_MovieState's
}
# Learned pairs that are wrong: the client function is not in the server.
PAIR_WRONG = {
    0x0049F020,     # C_Interface::ShowScores: the same code as DS 0x005f0160, another class's; the server has no interface
    0x0079D530,     # C_HumanWeaponPose::Reset, on C_HumanMorph::Reset (the movement's Reset drops the first)
}


class AddressMap:
    def __init__(self, work):
        j = json.load(open(os.path.join(work, "ds_pairs.json")))
        self.pairs = {int(c, 16): (int(r["server"], 16), r) for c, r in j["pairs"].items()}
        self.dropped = self.drop_wrong_pairs()
        for c in PAIR_WRONG:
            self.dropped[c] = self.pairs.pop(c, None)
        for c, (s, size, name) in PAIR_FIXES.items():
            self.pairs[c] = (s, {"server": "%08x" % s, "name": name, "source": "by hand", "verdict": "differs",
                                 "size": [0, size]})
        self.data = {int(c, 16): int(s, 16) for c, s in j["data_map"].items()}
        self.data.update(DATA_FIXES)
        self.data_keys = sorted(self.data)
        self.cl = ds_compare.Image(CL_EXE, work, "cl")
        self.ds = ds_compare.Image(DS_EXE, work, "ds")
        self.imports = {v: k for k, v in self.ds.imports.items()}
        index = json.load(open(os.path.join(ROOT, "_re", "index.json")))
        self.csize = {int(k, 16): v["size"] for k, v in index.items()}
        self.cstarts = sorted(self.csize)
        sizes = json.load(open(os.path.join(work, "ds_sizes.json")))
        self.dsize = {int(k, 16): v for k, v in sizes.items()}
        self.names = {int(k, 16): v.get("name", "") for k, v in index.items()}
        self.absent = {}        # client function -> its sentinel (original_exe.h's kAbsentLimit), data -> scratch()
        self.sentinels, self.scratch_pages = 0, {}
        self.resync(work)

    def resync(self, work):
        """The listing is one sweep over .text: a jump table's bytes can swallow the start of the function after it (97
        client functions, C_SoldierAI::IsSurrendered). Those are disassembled again from their own starts."""
        starts = self.cstarts
        lost = [(c, self.csize[c]) for c in starts if c not in self.cl.ins and self.csize[c] > 0]
        path = os.path.join(work, "cl_resync.asm")
        if not os.path.exists(path):
            with open(path, "w") as f:
                for c, size in lost:
                    out = subprocess.run([ds_compare.OBJDUMP, "-d", "-M", "intel", "--no-show-raw-insn",
                                          "--start-address=0x%x" % c, "--stop-address=0x%x" % (c + size), self.cl.path],
                                         stdout=subprocess.PIPE, check=True, universal_newlines=True).stdout
                    f.write(out)
        for c, size in lost:
            for a in range(c, c + size):
                self.cl.ins.pop(a, None)
        for line in open(path):
            g = re.match(r"^\s+([0-9a-f]+):\t(\S+)\s*(.*)$", line)
            if g:
                self.cl.ins[int(g.group(1), 16)] = (g.group(2), g.group(3).split("#")[0].strip())
        self.cl.addrs = sorted(self.cl.ins)

    def drop_wrong_pairs(self):
        """ds_compare.py's learned pairs that cannot be right: another client function owns the same server function
        with the verdict "same" and this one, of another size, does not (ShowSquadMember, 186 bytes, on the server's
        GetGame, 6 bytes: a redirect of it replaced GetGame), or the two share no code and their sizes differ more
        than twice. (The linker's folded copies, several client functions of one size on one server function, stay.)"""
        owners = collections.defaultdict(list)
        for c, (s, r) in self.pairs.items():
            owners[s].append(c)
        dropped, verdicts = {}, {c: r.get("verdict") for c, (s, r) in self.pairs.items()}
        for c, (s, r) in list(self.pairs.items()):
            if r.get("source") != "learned" or r.get("verdict") == "same":
                continue
            size = r.get("size") or [0, 0]
            shared = size[0] != size[1] and any(verdicts[o] == "same" for o in owners[s] if o != c)
            unlike = r.get("hunks", {}).get("ratio") == 0.0 and min(size) and max(size) > 2 * min(size)
            if shared or unlike:
                dropped[c] = self.pairs.pop(c)
        return dropped

    def through_ilt(self, d):
        """A server incremental-link thunk (JMP rel32 below 0x41a010) -> the function it jumps to."""
        ins = self.ds.ins.get(d)
        if d < 0x41a010 and ins and ins[0] == "jmp" and "[" not in ins[1]:
            h = HEX.findall(ins[1])
            if len(h) == 1:
                return int(h[0], 16)
        return d

    def known(self, c):
        """A client address's server address by the pair map, the voted data or (a function the static initialisers
        jump to: StaticInit_CheckpointDirections, jmp InitCheckpointDirections) by_shape; else None."""
        if c in self.pairs:
            return self.pairs[c][0]
        if c in self.data:
            return self.data[c]
        if c in self.csize:
            return self.by_shape(c)
        return None

    def by_shape(self, a):
        if not hasattr(self, "_shapes"):
            self._shapes = {}
        if a not in self._shapes:
            self._shapes[a] = None          # (a guard while it is being found)
            self._shapes[a] = self.shape_of(a)
        return self._shapes[a]

    def shape_of(self, a):
        """An unpaired client function (a static initialiser such as InitHumanJointNames, 0x007830e0): the one place
        in the server's code with the same instructions (mnemonics, at least 8), wherever its function was never
        made (the server's 0x7f12e0 is reached only through a jump)."""
        if not hasattr(self, "_ds_text"):
            addrs = sorted(self.ds.ins)
            self._ds_addrs = addrs
            parts, self._ds_line_at = [], {}
            pos = 1
            for x in addrs:
                self._ds_line_at[pos] = x
                mn = self.ds.ins[x][0]
                parts.append(mn)
                pos += len(mn) + 1
            self._ds_text = "\n" + "\n".join(parts) + "\n"
        body = self.cl.body(a, self.csize[a])
        if not body:
            return None
        # A short body (a static initialiser: mov ecx, G / jmp the constructor, 0x006d5030) only counts when every
        # function it names can be checked. Several places with the same mnemonics (InitCheckpointDirections and
        # InitSquadCompass, one shape): the operands pick the one place, if any operand can be checked.
        short = len(body) < 8
        if short:
            for x in body:
                for h in HEX.findall(self.cl.ins[x][1]):
                    c = int(h, 16)
                    if self.cl.section(c) == ".text" and self.known(c) is None:
                        return None
        pattern = "\n" + "\n".join(self.cl.ins[x][0] for x in body) + "\n"
        found, first = [], self._ds_text.find(pattern)
        while first >= 0 and len(found) < 10 ** 6:
            found.append(first)
            first = self._ds_text.find(pattern, first + 1)
        hits = []
        for first in found:
            s = self._ds_line_at.get(first + 1)
            if s is None or s % 16:         # (a function's start: MSVC aligns them; else a piece of another)
                continue
            # The operands that can be checked agree: functions name their server functions, data its server address
            # (voted, or near a voted one); the rest of a short body's numbers are equal, or both data.
            i = bisect.bisect_left(self._ds_addrs, s)
            ok, checked = True, 0
            for x, y in zip(body, self._ds_addrs[i:i + len(body)]):
                cn = [int(h, 16) for h in HEX.findall(self.cl.ins[x][1])]
                sn = [int(h, 16) for h in HEX.findall(self.ds.ins[y][1])]
                if len(cn) != len(sn):
                    ok = False
                    break
                for c, d in zip(cn, sn):
                    want = self.known(c) if short else self.pairs[c][0] if c in self.pairs else self.data.get(c)
                    if want is None and self.cl.section(c) in DATA_SECTIONS:
                        want = self.data_near(c)
                    if want is not None:
                        checked += 1
                        if want != d and want != self.through_ilt(d):
                            ok = False
                    elif short and c != d and not (self.cl.section(c) in DATA_SECTIONS and
                                                   self.ds.section(d) in DATA_SECTIONS):
                        ok = False
                if not ok:
                    break
            if ok and (checked or len(found) == 1):
                hits.append(s)
        return hits[0] if len(hits) == 1 else None

    def padded_body(self, img, keys, a, size):
        """The instructions from a (a function's start): `size` bytes, or without a size up to the padding."""
        i = bisect.bisect_left(keys, a)
        if i >= len(keys) or keys[i] != a:
            return ()
        out = []
        while i < len(keys) and len(out) < 4000:
            mn = img.ins[keys[i]][0]
            if size and keys[i] >= a + size:
                break
            if not size and out and mn in ("nop", "int3") and out[-1] in ("ret", "jmp", "nop"):
                break
            out.append(mn)
            i += 1
        return tuple(out)

    def starts_between(self, img, keys, sizes, lo, hi):
        """The places between two functions where one may start: aligned, known or after padding or a return."""
        found = []
        for x in range((lo + 16) & ~15, hi, 16):
            if x in img.ins:
                before = img.ins[keys[bisect.bisect_left(keys, x) - 1]][0]
                if x in sizes or before in ("int3", "nop", "ret", "jmp"):
                    found.append(x)
        return found

    def by_neighbours(self, a):
        """An unpaired client function (also one the index does not start, ReportError 0x00723cf0): the functions of one
        source file keep their order, so it is looked for between the server functions of the paired ones before and
        after it. Its instructions' mnemonics must be the server function's, and where several in the gap look alike
        there must be as many on both sides (then: in order). Of 600 known pairs tried so (part 4f), it found 520, none
        wrong."""
        if not hasattr(self, "_paired"):
            self._paired = sorted(self.pairs)
            self._taken = {v[0] for v in self.pairs.values()}
            self._cl_keys, self._ds_keys = sorted(self.cl.ins), sorted(self.ds.ins)
        i = bisect.bisect_left(self._paired, a)
        if i == 0 or i >= len(self._paired) or a % 16:
            return None
        before, after = self._paired[i - 1], self._paired[i]
        lo, hi = self.pairs[before][0], self.pairs[after][0]
        if not (lo < hi < lo + 0x6000 and after < before + 0x6000):
            return None
        shape = self.padded_body(self.cl, self._cl_keys, a, self.csize.get(a))
        if not shape:
            return None
        there = [x for x in self.starts_between(self.ds, self._ds_keys, self.dsize, lo, hi) if x not in self._taken and
                 self.padded_body(self.ds, self._ds_keys, x, self.dsize.get(x)) == shape]
        here = [x for x in self.starts_between(self.cl, self._cl_keys, self.csize, before, after) if
                self.padded_body(self.cl, self._cl_keys, x, self.csize.get(x)) == shape]
        return there[here.index(a)] if len(here) == len(there) and a in here else None

    def sentinel(self, a):
        if a not in self.absent:
            self.absent[a] = 0x1000 + 0x10 * self.sentinels
            self.sentinels += 1
            assert self.absent[a] < 0x10000
        return self.absent[a]

    def scratch(self, a):
        """A client variable or import slot the server does not have: its place in original_exe.h's scratch range (the
        server image's .reloc), neighbours kept together, so that a suite may set it. A room per 4 KB, 8 KB long."""
        page = a >> 12
        if page not in self.scratch_pages:
            self.scratch_pages[page] = SCRATCH_FIRST + 0x2000 * len(self.scratch_pages)
            assert self.scratch_pages[page] + 0x2000 <= SCRATCH_END
        at = self.scratch_pages[page] + (a & 0xFFF)
        self.absent[a] = at
        return at

    def code_inside(self, a):
        i = bisect.bisect_right(self.cstarts, a) - 1
        if i < 0:
            return None
        c = self.cstarts[i]
        if not (c < a < c + self.csize[c]) or c not in self.pairs:
            return None
        d, r = self.pairs[c]
        bc = self.cl.body(c, self.csize[c])
        bd = self.ds.body(d, self.dsize.get(d) or r["size"][1] or 0)
        i = bisect.bisect_right(bc, a) - 1
        if i < 0 or not bd:
            return None
        if bc[i] == a and len(bc) == len(bd):
            return bd[i], c
        # (Part 4f.) The bodies differ: the same instruction in the server's copy, inside a run of at least four alike;
        # a place in an instruction (its operand, 0x0043e4ef) goes with it; a jump table behind the code (0x00724704) by
        # the instruction that names it.
        same = self.aligned(c, bc, d, bd)
        if i + 1 < len(bc) and a < bc[i + 1]:
            y = same.get(bc[i])
            if y is not None:
                k = bisect.bisect_right(bd, y)
                if a == bc[i] or (k < len(bd) and bd[k] - y == bc[i + 1] - bc[i]):
                    return y + a - bc[i], c
            return None
        for x in bc:
            cn = [int(h, 16) for h in HEX.findall(self.cl.ins[x][1])]
            if a in cn and x in same:
                sn = [int(h, 16) for h in HEX.findall(self.ds.ins[same[x]][1])]
                if len(sn) == len(cn) and self.ds.section(sn[cn.index(a)]) == ".text":
                    return sn[cn.index(a)], c
        return None

    def aligned(self, c, bc, d, bd):
        """The instructions of two bodies that go together (mnemonic and operand shapes, runs of four or more)."""
        if not hasattr(self, "_aligned"):
            self._aligned = {}
        if c not in self._aligned:
            def shape(img, x):
                return img.ins[x][0] + " " + HEX.sub("N", img.ins[x][1])
            blocks = difflib.SequenceMatcher(None, [shape(self.cl, x) for x in bc], [shape(self.ds, y) for y in bd],
                                             autojunk=False).get_matching_blocks()
            self._aligned[c] = {bc[b.a + k]: bd[b.b + k] for b in blocks if b.size >= 4 for k in range(b.size)}
        return self._aligned[c]

    def data_near(self, a):
        i = bisect.bisect_right(self.data_keys, a) - 1
        if i < 0:
            return None
        lo = self.data_keys[i]
        if a - lo > 0x400:
            return None
        delta = self.data[lo] - lo
        if i + 1 < len(self.data_keys):
            hi = self.data_keys[i + 1]
            if hi - a <= 0x400 and self.data[hi] - hi != delta:
                return None
        return a + delta

    def operand_index(self):
        """Client data addresses -> the client instructions that name them (built once)."""
        if not hasattr(self, "_operands"):
            self._operands = collections.defaultdict(list)
            for x, (_, ops) in self.cl.ins.items():
                for h in HEX.findall(ops):
                    v = int(h, 16)
                    if 0x80f000 <= v < 0xb5a000:
                        self._operands[v].append(x)
            self._operand_keys = sorted(self._operands)
        return self._operands

    def data_by_alignment(self, a):
        """An unvoted global: the instructions naming it in paired functions, aligned with the server's copy (difflib
        on the mnemonics); the delta their server operands show, if they agree. No instruction names it: its
        neighbours, nearest first (0x10, then 0x40 bytes)."""
        for reach in (0, 0x10, 0x40):
            votes = self.alignment_votes(a, reach)
            if len(votes) == 1:
                return a + next(iter(votes))
            if votes:
                return None
        return None

    def data_by_vtable(self, a):
        """An unvoted vtable (or a place in one: C_Screen's 0x00815540, part 4d): its slots, the client functions,
        read until one is not code; the one place in the server's .rdata whose words name the same functions (a
        server thunk read through), every slot with a pair agreeing and at least two of them."""
        cl_code = [(lo, hi) for name, lo, hi, raw, rsize in self.cl.sections if name == ".text"]
        slots = []
        while len(slots) < 128:
            w = self.cl.read(a + 4 * len(slots), 4)
            if len(w) < 4:
                break
            f = struct.unpack("<I", w)[0]
            if not any(lo <= f < hi for lo, hi in cl_code):
                break
            slots.append(f)
        want = [(i, self.pairs[f][0]) for i, f in enumerate(slots) if f in self.pairs]
        if len(want) < 2:
            return None
        if not hasattr(self, "_ds_words"):
            self._ds_words = collections.defaultdict(list)
            for name, lo, hi, raw, rsize in self.ds.sections:
                if name == ".rdata":
                    blob = self.ds.read(lo, hi - lo)
                    for o in range(0, len(blob) - 3, 4):
                        self._ds_words[self.through_ilt(struct.unpack_from("<I", blob, o)[0])].append(lo + o)
        i0, f0 = want[0]
        found = []
        for at in self._ds_words.get(f0, ()):
            start = at - 4 * i0
            if all(start + 4 * i in self._ds_words.get(f, ()) for i, f in want[1:]):
                found.append(start)
        return found[0] if len(found) == 1 else None

    def alignment_votes(self, a, reach):
        ops = self.operand_index()
        keys = self._operand_keys
        votes = collections.Counter()
        for v in keys[bisect.bisect_left(keys, a - reach):bisect.bisect_right(keys, a + reach)]:
            for x in ops[v]:
                i = bisect.bisect_right(self.cstarts, x) - 1
                if i < 0 or self.cstarts[i] not in self.pairs:
                    continue
                c = self.cstarts[i]
                d, r = self.pairs[c]
                bc = self.cl.body(c, self.csize[c])
                bd = self.ds.body(d, self.dsize.get(d) or r["size"][1] or 0)
                if x not in bc or not bd:
                    continue
                k = bc.index(x)
                sm = difflib.SequenceMatcher(None, [self.cl.ins[y][0] for y in bc], [self.ds.ins[y][0] for y in bd],
                                             autojunk=False)
                for blk in sm.get_matching_blocks():
                    if blk.a <= k < blk.a + blk.size:
                        y = bd[blk.b + k - blk.a]
                        cn = [int(h, 16) for h in HEX.findall(self.cl.ins[x][1])]
                        sn = [int(h, 16) for h in HEX.findall(self.ds.ins[y][1])]
                        # (Only a server operand in the server's data counts: a matched instruction may carry an
                        # immediate there, which once gave 0x17C and 0x-6 for the copy protection's tables.)
                        if len(cn) == len(sn) and v in cn and \
                                self.ds.section(sn[cn.index(v)]) in (".rdata", ".data", ".tls", ".bss"):
                            votes[sn[cn.index(v)] - v] += 1
                        break
        return votes

    def translate(self, a):
        """(server address, kind, client function) or (None, why, None)."""
        if a in self.pairs:
            return self.pairs[a][0], "function", a
        if a in self.cl.imports:
            name = self.cl.imports[a]
            if name in self.imports:
                return self.imports[name], "import " + name, None
            return self.scratch(a), "absent import " + name, None
        sec = self.cl.section(a)
        if sec == ".text":
            if a in PAIR_WRONG:
                return self.sentinel(a), "absent function", None
            if a in self.csize:     # a client function with no server counterpart
                s = self.by_shape(a)
                if s is not None:
                    return s, "function by shape", None
                s = self.by_neighbours(a)
                if s is not None:
                    return s, "function by neighbours", None
                return self.sentinel(a), "absent function", None
            r = self.code_inside(a)
            if r:
                return r[0], "inside", r[1]
            s = self.by_neighbours(a)
            if s is not None:
                return s, "function by neighbours", None
            # (A function the index does not start there, its container unpaired: IgnoreServer 0x00635980 inside
            # FUN_00635710. Left as it was, a redirect patched whatever server code is at the client's address.)
            return self.sentinel(a), "absent code with no pair", None
        if sec in (".rdata", ".data", ".tls", ".bss"):
            if a in self.data:
                return self.data[a], "data", None
            n = self.data_near(a)
            if n is not None:
                return n, "data near", None
            n = self.data_by_alignment(a)
            if n is not None:
                return n, "data aligned", None
            n = self.data_by_vtable(a)
            if n is not None:
                return n, "vtable", None
            return self.scratch(a), "absent data", None
        if sec in (".psbf", ".dogui"):      # (the client's copy protection: its import slot 0x00a59000)
            return self.scratch(a), "absent data", None
        return None, "outside the sections (" + str(sec) + ")", None


def harness_files(tree):
    for root, _, files in os.walk(os.path.join(tree, "_re", "harness")):
        for fn in files:
            if fn.endswith((".cpp", ".inc", ".h", ".hpp")):
                yield os.path.join(root, fn)


def suite_files(bat, bat_text):
    """The harness sources a bat names, and the .inc / .h files they include."""
    bat_dir = os.path.dirname(bat)
    named = set()
    for m in re.finditer(r"[\w.\\/-]+\.(?:cpp|inc)", bat_text):
        p = os.path.normpath(os.path.join(bat_dir, m.group(0)))
        if os.path.exists(p) and os.sep + "_re" + os.sep + "harness" + os.sep in p:
            named.add(p)
    for p in list(named):
        for m in re.finditer(r'#include\s+"([^"]+\.(?:inc|h))"', open(p, errors="replace").read()):
            q = os.path.normpath(os.path.join(os.path.dirname(p), m.group(1)))
            if os.path.exists(q):
                named.add(q)
    return named


def translate_tree(tree, amap, smap, slot_counts):
    """Rewrites every harness file of the copy; per file: {"kinds", "unmapped", "used"}. smap: ds_vtslots.slot_map,
    for the fake engine vtables' slots."""
    info = {}
    for path in harness_files(tree):
        text = open(path, newline="", errors="replace").read()
        if "HD2DS_SabreSquadron.exe" in text:
            continue        # (already the server's addresses: net/autorestart_diff.cpp)
        rec = {"kinds": collections.Counter(), "unmapped": collections.defaultdict(list), "used": {}, "absent": set()}

        def sub(m):
            a = int(m.group(0), 16)
            s, kind, fn = amap.translate(a)
            rec["kinds"][kind.split(" ")[0] if s else "unmapped: " + kind] += 1
            if s is None:
                line = text.count("\n", 0, m.start()) + 1
                rec["unmapped"][(a, kind)].append("%s:%d" % (os.path.relpath(path, tree), line))
                return m.group(0)
            if fn is not None:
                rec["used"][fn] = amap.pairs[fn][1]
            if kind.startswith("absent"):
                rec["absent"].add(a)
            return "0x%08X" % s

        new = LITERAL.sub(sub, text)
        # The server imports LS3DRF.dll (the same exports by name, fewer) where the client imports LS3DF.dll.
        new = new.replace('"LS3DF.dll"', '"LS3DRF.dll"')
        # LS3DRF.dll's interfaces lack the render slots: the fake engine vtables' later slots move down.
        new = ds_vtslots.rewrite(new, smap, slot_counts)
        # LS3DRF.dll's scene has no render fields: the camera on (+0x15C) is 0x20 lower (i3d.h's HD2_DEDICATED part).
        new = SCENE_FIELD.sub(lambda m: m.group(1) + "0x%X" % (int(m.group(2), 16) - 0x20), new)
        if new != text:
            open(path, "w", newline="").write(new)
        info[path] = rec
    return info


def client_only():
    """hd2ds_sabresquadron/build.py's CLIENT_ONLY: the game's files the server build leaves out."""
    text = open(os.path.join(ROOT, "hd2ds_sabresquadron", "build.py")).read()
    return ast.literal_eval(re.search(r"CLIENT_ONLY = (\[.*?\])", text, re.S).group(1))


# Suites that test only code the server does not have (part 4b): --all leaves them out and lists them.
OUT_OF_SCOPE = {
    "human.base": "the ragdoll (human_pose_ragdoll.cpp; not in the server build)",
    "human.ik": "the pose's IK (human_pose_ik.cpp): none of its marked functions is in the server",
    "human.weapon": "the weapon pose solver (human_pose_weapon.cpp; the server's 0x24-byte pose instead)",
    "human.body": "the body pose (human_pose_body.cpp; client-only)",
    "human.dead": "the dead pose (human_pose_dead.cpp; client-only)",
    "human.core": "the weapon pose's core (human_weapon_pose.cpp; client-only)",
    "human.save": "the weapon pose's saves (human_weapon_pose.cpp; the server's pose saves nothing)",
    "stains": "the stains (human_stains.cpp; client-only)",
    "human.stains": "the stains (human_stains.cpp; client-only)",
    "car_effects": "the car effects (car_effects.cpp; client-only)",
    "human.interface_overlays": "the interface (interface_overlays.cpp; client-only)",
    "human.interface_signals": "the interface (interface_signals.cpp; client-only)",
    "human.interface_ui": "the interface (interface.cpp; client-only)",
    "human.interface_compass": "the interface (interface.cpp; client-only)",
    "human.interface_command": "the interface (interface.cpp; client-only)",
    "human.interface_commandb": "the interface (interface.cpp; client-only)",
    "human.interface_commandc": "the interface (interface.cpp; client-only)",
    "human.interface_messages": "the interface (interface_messages.cpp: none of its functions is in the server)",
    "human.interface_members": "the interface (interface_members.cpp: none of its functions is in the server)",
    "human.interface_status": "the interface (interface_status.cpp: none of its functions is in the server)",
    "human.interface_crosshair": "the interface (interface_status.cpp: none of its functions is in the server)",
    "human.interface_selectors": "the interface (interface_selectors.cpp; client-only)",
    "human.interface_info": "the interface (interface_info.cpp: none of its functions is in the server)",
    "human.interface_map": "the interface (interface_map.cpp; client-only)",
    "human.interface_rollmenu": "the interface (interface_rollmenu.cpp: none of its functions is in the server)",
    "human.interface_scrollbar": "the interface (interface_inventory.cpp; client-only)",
    "human.interface_inventory": "the interface (interface_inventory.cpp; client-only)",
    "human.first_person_view": "the first-person view (first_person_view.cpp: none of its functions is in the server)",
    "surface_marks": "the surface marks (surface_marks.cpp: none of its functions is in the server)",
    "controls": "port only, the client's input expected (input_controls.cpp: none of its functions is in the server)",
    "human.controls": "the input (input_controls.cpp: none of its functions is in the server)",
    "shots": "port only, the client's sounds and effects expected; the server's shots are group B, for phase 2",
    "equipment": "port only, the client's sounds and effects expected; the server's are compared by the human suites",
    "items": "port only, the client's sounds and effects expected; the server's items are group B, for phase 2",
    "human.controls_movie": "the movie control (the server's Create only returns false: none is ever made; its FindArea, FitRect "
                            "and stream are gone)",
    "particles": "the particles (the module's Tick, CreateAt, Draw, loads: none in the server; its Destroy / Finish / SaveGame empty)",
    "menu_font": "the fonts (the server's AddGdiFont / AddMapFont / AddTextureFont are empty: it has no font to test)",
    "menu_video": "the videos (C_VideoState and OpenStream not in the server, its Start empty)",
    "vehicle": "port only, no original called (the car code against the server's: vehicle.orig, car.orig)",
    "vehicle.seat_weapon": "port only, no original called (the car code against the server's: vehicle.orig, car.orig)",
    "vehicle.route": "port only, no original called (the car code against the server's: vehicle.orig, car.orig)",
    "vehicle.rigid": "port only, no original called (the car code against the server's: vehicle.orig, car.orig)",
    "vehicle.rigid_step": "port only, no original called (the car code against the server's: vehicle.orig, car.orig)",
    "vehicle.item": "port only, no original called (the car code against the server's: vehicle.orig, car.orig)",
    "vehicle.world": "port only, no original called (the car code against the server's: vehicle.orig, car.orig)",
    "vehicle.camera": "port only, no original called (the car code against the server's: vehicle.orig, car.orig)",
    "vehicle.text": "port only, no original called (the car code against the server's: vehicle.orig, car.orig)",
    "vehicle.factory": "port only, no original called (the car code against the server's: vehicle.orig, car.orig)",
    "vehicle.cursor": "port only, no original called (the car code against the server's: vehicle.orig, car.orig)",
    "speech": "port only, the speech slots (as speech_slots; the server's functions are empty)",
    "speech_slots": "the speech slots (their play / attach / update not in the server, the rest empty; LoadMaterialTables stays, for phase 2)",
    "menu_cursor": "the menus' cursor (cursor.cpp; the server's is cursor.h's inline no-op, part 4d)",
    "geffects": "the game effects (geffects.cpp: the server's module is stubs under HD2_DEDICATED; their returns checked by hand against DS, part 4d)",
}


def server_sources(tree, bat, text):
    """The suite's g++ lines build what the server build builds: a client-only file's server stand-in
    (hd2ds_sabresquadron/src/X_ds.cpp) in its place, or nothing where the server build has none (human_pose_ragdoll.cpp,
    human_pose_hold.cpp). A suite that then fails to link tests client-only code."""
    lines = text.split("\n")
    for i, line in enumerate(lines):
        if "g++" not in line:
            continue
        for f in client_only():
            name = os.path.basename(f)
            stub = os.path.join(tree, "hd2ds_sabresquadron", "src", name.replace(".cpp", "_ds.cpp"))
            pattern = r"[^\s\"]*[\\/]game[\\/]" + re.escape(name) + r"(?=[\s\"]|$)"
            if os.path.exists(stub):
                rel = os.path.relpath(stub, os.path.dirname(bat)).replace("/", "\\")
                line = re.sub(pattern, lambda m: rel, line)
            else:
                line = re.sub(r" ?" + pattern, "", line)
        lines[i] = line
    return "\n".join(lines)


def patch_bat(tree, bat):
    """The port side as the server (-DHD2_DEDICATED, the server-only stand-ins); the server exe as the original."""
    bat_text = open(bat, errors="replace").read()
    if "g++" not in bat_text:
        return bat_text
    stubs = os.path.relpath(os.path.join(tree, "_re", "harness", "ds_server_stubs.cpp"), os.path.dirname(bat))
    extra = "" if "net_autorestart.cpp" in bat_text else stubs.replace("/", "\\") + " "
    new_bat = re.sub(r"(?m)^(\s*g\+\+ )(?!.*\s-c\s)", lambda m: m.group(1) + "-DHD2_DEDICATED " + extra, bat_text)
    new_bat = re.sub(r"(?m)^(\s*g\+\+ )(?=.*\s-c\s)", r"\1-DHD2_DEDICATED ", new_bat)   # compile-only lines
    new_bat = server_sources(tree, bat, new_bat)
    if "set PATH=" in new_bat:
        new_bat = new_bat.replace("set PATH=", "set HD2_ORIGINAL_EXE=%s\nset PATH=" % DS_EXE, 1)
    else:
        new_bat = new_bat.replace("@echo off", "@echo off\nset HD2_ORIGINAL_EXE=%s" % DS_EXE, 1)
    open(bat, "w", newline="").write(new_bat)
    return bat_text


def summary(info, named):
    kinds, unmapped, used, absent = collections.Counter(), collections.defaultdict(list), {}, set()
    for p in named:
        rec = info.get(p)
        if not rec:
            continue
        kinds.update(rec["kinds"])
        for k, v in rec["unmapped"].items():
            unmapped[k] += v
        used.update(rec["used"])
        absent |= rec["absent"]
    return kinds, unmapped, used, absent


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("bat", nargs="?")
    ap.add_argument("--all", action="store_true", help="translate the whole harness and run every suite "
                                                       "(the copy's run_suites.py; report in WORK/ds_suites.json)")
    ap.add_argument("--work", default=r"T:\mutwork\dsh")
    ap.add_argument("--pairs", default=r"T:\mutwork\ds0")
    ap.add_argument("--run", action="store_true")
    ap.add_argument("--jobs", default="4")
    ap.add_argument("--coverage", action="store_true", help="with --all: run_suites.py --coverage (gcov of the "
                                                             "port side; WORK/OUT/coverage)")
    ap.add_argument("--suites", help="with --all: only these suites (names, comma separated), reported in "
                                     "WORK/suites_some, the last full report kept")
    args = ap.parse_args()
    tree = os.path.join(args.work, "tree")
    if os.path.exists(tree):
        shutil.rmtree(tree)
    shutil.copytree(os.path.join(ROOT, "src"), os.path.join(tree, "src"))
    for d in ("ls3df", "ls3drf", "rw_data", "ijoy"):     # (the DLL ports some suites build from)
        if os.path.isdir(os.path.join(ROOT, d)):
            shutil.copytree(os.path.join(ROOT, d), os.path.join(tree, d),
                            ignore=shutil.ignore_patterns("*.exe", "*.o", "*.obj", "*.pdb", "*.ilk", "__pycache__"))
    os.makedirs(os.path.join(tree, "tools"), exist_ok=True)     # (export_cars.py's model readers: the vehicle suites' input)
    for f in glob.glob(os.path.join(ROOT, "tools", "*.py")):
        shutil.copy(f, os.path.join(tree, "tools"))
    shutil.copytree(os.path.join(ROOT, "hd2ds_sabresquadron", "src"), os.path.join(tree, "hd2ds_sabresquadron", "src"))
    shutil.copytree(os.path.join(ROOT, "_re", "harness"), os.path.join(tree, "_re", "harness"),
                    ignore=shutil.ignore_patterns("*.exe", "*.o", "log.txt", "__pycache__"))
    amap = AddressMap(args.pairs)
    slot_counts = collections.Counter()
    info = translate_tree(tree, amap, ds_vtslots.slot_map(os.path.join(ROOT, "src")), slot_counts)
    print("fake engine vtable slots:", ", ".join("%s %s %d" % (c, k, n) for (c, k), n in sorted(slot_counts.items())))
    hdir = os.path.join(tree, "_re", "harness")
    bats = [args.bat] if not args.all else sorted(
        os.path.relpath(os.path.join(r, f), hdir).replace(os.sep, "/")
        for r, _, fs in os.walk(hdir) for f in fs if f.endswith(".bat"))
    per_bat = {}
    for b in bats:
        bat = os.path.join(hdir, *b.split("/"))
        original = patch_bat(tree, bat)
        kinds, unmapped, used, absent = summary(info, suite_files(bat, original))
        per_bat[b] = {"kinds": dict(kinds),
                      "absent": ["%08x %s" % (a, amap.names.get(a) or amap.cl.imports.get(a, "")) for a in sorted(absent)],
                      "unmapped": {"%08x %s" % k: v[:3] for k, v in unmapped.items()},
                      "functions": len(used),
                      "verdicts": dict(collections.Counter(r["verdict"] for r in used.values())),
                      "server_differs": {"%08x" % fn: r["name"] for fn, r in used.items()
                                         if r["verdict"] not in ("same", "offsets")}}
    json.dump({"%04x" % s: "%08x %s" % (a, amap.names.get(a) or amap.cl.imports.get(a, ""))
               for a, s in sorted(amap.absent.items(), key=lambda x: x[1])},
              open(os.path.join(args.work, "absent.json"), "w"), indent=1)
    if not args.all:
        b = per_bat[args.bat]
        print("absent from the server (sentinels):", len(b["absent"]))
        print("suite", args.bat, "| literals in its sources:", b["kinds"])
        print("its original functions:", b["functions"], b["verdicts"])
        for fn, name in sorted(b["server_differs"].items()):
            print("   server differs: %s %s" % (fn, name))
        for k, where in sorted(b["unmapped"].items()):
            print("   unmapped %s at %s" % (k, ", ".join(where)))
        if args.run:
            env = dict(os.environ, HD2_ORIGINAL_EXE=DS_EXE)
            r = subprocess.run(["cmd", "/c", os.path.join(hdir, *args.bat.split("/"))], capture_output=True,
                               text=True, errors="replace", env=env)
            print("\n".join((r.stdout + r.stderr).splitlines()[-25:]))
            print("exit", r.returncode)
        return
    json.dump(per_bat, open(os.path.join(args.work, "ds_bats.json"), "w"), indent=1)
    env = dict(os.environ, HD2_ORIGINAL_EXE=DS_EXE)
    listed = subprocess.run([sys.executable, os.path.join(hdir, "run_suites.py"), "--list"], capture_output=True,
                            text=True, cwd=hdir).stdout.split("\n")
    names = [line.split()[0] for line in listed if line.strip()]
    out = "suites"
    if args.suites:
        names, out = [n for n in names if n in args.suites.split(",")], "suites_some"
    for n in sorted(OUT_OF_SCOPE):
        print("out of scope: %s (%s)" % (n, OUT_OF_SCOPE[n]))
    r = subprocess.run([sys.executable, os.path.join(hdir, "run_suites.py"), "--work", os.path.join(args.work, out),
                        "--jobs", args.jobs] + (["--coverage"] if args.coverage else []) +
                       [n for n in names if n not in OUT_OF_SCOPE], env=env, cwd=hdir)
    print("run_suites exit", r.returncode, "| report:", os.path.join(args.work, out, "report.md"))


if __name__ == "__main__":
    main()
