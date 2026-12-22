"""Builds and runs every harness suite under _re/harness and writes a baseline report.

    python _re/harness/run_suites.py [--work DIR] [--data DIR] [--jobs N] [--list] [NAME ...]

NAME: suite names or fnmatch patterns (default: all). --work: the inputs, logs and report
(default %TEMP%\\hd2_suites). --data: the unpacked game (default H:\\HD2_Unpacked; env HD2_UNPACKED).
--mp-data: mp_setup's map lists and profiles (not part of the game data; skipped without it).
--coverage: also measure the production sources' lines, functions and branches with gcov (MinGW
suites; crash.msvc is MSVC and not measured). Each build script runs from a temporary copy whose g++
line has `--coverage -dumpdir <notes>` added; every run (each vehicle chunk apart) writes its .gcda
to its own folder through GCOV_PREFIX; gcov reads each folder, and the counts of every source under
src/ (not the tests' own files) are added up per suite and over all suites: coverage/coverage.md,
coverage/coverage.json.gz in the work folder.

Each suite ends in one status:
  pass                  built from the current sources, ran, and every check passed
  fail                  ran, and a check failed (or a checker could not read the output)
  build-failed          the executable was not produced (it is deleted first: a stale one never runs)
  timeout               a run passed its time limit (killed)
  crashed               a run exited non-zero without a parsable result
  missing-prerequisite  a compiler, game data or input set is not there (named in the report)

The report (report.json, report.md in the work folder) records the source revision, uncommitted
changes, the compilers, the data folder, and per suite: the status, the counts parsed from its
output, the time, the executable's hash and the log. Output is bounded (the tail of each run is
kept) so a runaway test cannot exhaust memory.

The manifest (SUITES below) is the inventory of the harnesses: build script, executable, inputs,
how a result is judged. Add an entry with every new build script; `--list` prints it.

On Linux, macOS and FreeBSD the same manifest runs natively (64-bit): each build script is translated by
posix_bat.py (its set/cd/g++/run lines; Windows libraries and link options dropped) and built with the
host's g++ (env CXX). The suites that call the original 32-bit executable in-process (needs original_exe)
and the MSVC build cannot run there: they report missing-prerequisite. --portable chooses the others.
Defaults there: --work $TEMP/hd2_suites (TEMP else the system's temporary folder plus hd2_harness),
--data $HD2_UNPACKED else ~/HD2_Unpacked.
"""
import argparse
import concurrent.futures
import datetime
import fnmatch
import glob
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
POSIX = os.name != "nt"
if POSIX:
    import signal
    import tempfile
    TEMP = os.environ.get("TEMP") or os.path.join(tempfile.gettempdir(), "hd2_harness")
    os.makedirs(TEMP, exist_ok=True)
    os.environ["TEMP"] = TEMP           # (the build scripts' %TEMP%, and the tests' own)
    MINGW = shutil.which(os.environ.get("CXX", "g++")) or "g++"
else:
    TEMP = os.environ.get("TEMP", os.environ.get("TMP", r"C:\Temp"))
    MINGW = r"C:\nim-2.2.6\dist\mingw32\bin\g++.exe"
DEFAULT_DATA = os.environ.get("HD2_UNPACKED", os.path.expanduser("~/HD2_Unpacked") if POSIX else r"H:\HD2_Unpacked")
VCVARS = r"T:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars32.bat"
TAIL = 256 * 1024

CARS, MISSIONS, CARBINS = "cars", "missions", "carbins"
# The equipment suite's save made with the original game (not in the repository): env EQUIPMENT_SAVE, else this (in
# %TEMP%, or in the user's own temp folder when TEMP points elsewhere for the builds).
_EQ_SAVES = [os.path.join(d, "eq_saves", "original_SMCAM_quick.sav")
             for d in (TEMP, os.path.join(os.environ.get("LOCALAPPDATA", ""), "Temp"))]
EQUIPMENT_SAVE = os.environ.get("EQUIPMENT_SAVE", next((p for p in _EQ_SAVES if os.path.isfile(p)), _EQ_SAVES[0]))
# The items suite's table: the items.sav the original game read when that save was made (env ITEMS_SAV).
ITEMS_SAV = os.environ.get("ITEMS_SAV", r"G:\Hidden & Dangerous 2\Tables\items.sav")
# (The tests read both from the environment, the save else from %TEMP%: passed on, so the one found above is used.)
os.environ["EQUIPMENT_SAVE"] = EQUIPMENT_SAVE
os.environ["ITEMS_SAV"] = ITEMS_SAV
# The original game executable, unpacked (the collision suites call its functions: collision/original_exe.h).
ORIGINAL_EXE = os.environ.get("HD2_ORIGINAL_EXE", r"H:\Other HD2 Files\HD2_SabreSquadron_unpacked.exe")
FACTORY_CHECKS = ["campaignscreens", "description", "equipmentdesc", "equipmentpanel", "equipmentscreen", "factory",
                  "gamemenu", "herostats", "loadout", "mainmenu", "menu", "menurun", "menusoldier", "mpsettings",
                  "options", "player", "replication", "screen", "storelist"]


def suite(name, bat, exe, kind, needs=(), **kw):
    return dict(name=name, bat=bat, exe=exe, kind=kind, needs=list(needs), **kw)


def V(name, bat, exe, inputs, checks, needs=(), once=False, timeout=1800):
    """A vehicle_setup build: build only, then run on an input set in chunks and check each output."""
    return suite(name, "vehicle_setup/" + bat, "vehicle_setup/" + exe, "inputs", ["mingw", "data", inputs, *needs],
                 inputs=inputs, checks=["vehicle_setup/" + c for c in checks], once=once, timeout=timeout)


def T(name, bat, exe, summary=r"(\d+) checks, (\d+) failures", needs=("mingw",), timeout=600, **kw):
    """A build script that builds and runs one test executable printing a summary line."""
    return suite(name, bat, exe, "selfrun", needs, summary=summary, timeout=timeout, **kw)


TMP = "%TEMP%"
SUITES = [
    # The vehicle harness (vehicle_setup/harness.cpp) in its builds, plus the two standalone tests there.
    V("vehicle", "build.bat", "harness.exe", CARS, ["check.py"]),
    V("vehicle.seat_weapon", "build_sw.bat", "harness_sw.exe", CARS, ["check_sw.py"]),
    V("vehicle.route", "build_route.bat", "harness_route.exe", CARS, ["check_route.py"]),
    V("vehicle.rigid", "build_rigid.bat", "harness_rigid.exe", CARS, ["check_rigid.py"]),
    V("vehicle.rigid_step", "build_rigid_step.bat", "harness_rigid_step.exe", CARS, ["check_rigid_step.py"]),
    V("vehicle.item", "build_item.bat", "harness_item.exe", CARS, ["check_item.py"]),
    V("vehicle.world", "build_world.bat", "harness_world.exe", MISSIONS, ["check_world.py"]),
    V("vehicle.camera", "build_camera.bat", "harness_camera.exe", MISSIONS, ["check_camera.py"]),
    V("vehicle.text", "build_text.bat", "harness_text.exe", MISSIONS, ["check_text.py"]),
    V("vehicle.factory", "build_factory.bat", "harness_factory.exe", MISSIONS,
      ["check_%s.py" % c for c in FACTORY_CHECKS]),
    V("vehicle.cursor", "build_cursor.bat", "harness_cursor.exe", MISSIONS, ["check_cursor.py"], once=True),
    V("vehicle.game_texts", "build_texts.bat", "harness_texts.exe", MISSIONS, ["check_gametexts.py"], once=True),
    # Builds that run their own test.
    T("net.replication", "net/build.bat", TMP + r"\net_test.exe", tree_copy="net/net_test.exe"),
    T("net.session", "net/build_session.bat", TMP + r"\netsession_test.exe", tree_copy="net/netsession_test.exe"),
    T("net.messages", "net/build_messages.bat", TMP + r"\netmessages_test.exe", tree_copy="net/netmessages_test.exe"),
    T("net.commands", "net/build_commands.bat", TMP + r"\netcommands_test.exe", tree_copy="net/netcommands_test.exe"),
    T("net.game", "net/build_game.bat", TMP + r"\netgame_test.exe", tree_copy="net/netgame_test.exe"),
    T("net.console", "net/build_console.bat", TMP + r"\console_test.exe", tree_copy="net/console_test.exe"),
    T("net.firewall", "net/build_firewall.bat", TMP + r"\firewall_test.exe", tree_copy="net/firewall_test.exe"),
    T("net.gamespy", "net/build_gamespy.bat", TMP + r"\gamespy_test.exe", tree_copy="net/gamespy_test.exe"),
    # (Net part 1: the bit streams against the original executable, net/bits_diff.cpp.)
    T("net.bits", "net/build_bits.bat", TMP + r"\bits_diff.exe", needs=("mingw", "original_exe")),
    # (Net part 2: the replicated values against the original executable, net/track_diff.cpp.)
    T("net.track", "net/build_track.bat", TMP + r"\track_diff.exe", needs=("mingw", "original_exe")),
    # (Net part 3: the packets, pools, channels and messages against the original executable, net/chan_diff.cpp.)
    T("net.chan", "net/build_chan.bat", TMP + r"\chan_diff.exe", needs=("mingw", "original_exe")),
    # (Net part 4a: the UDP socket against the original executable, its system calls faked, net/sock_diff.cpp.)
    T("net.sock", "net/build_sock.bat", TMP + r"\sock_diff.exe", needs=("mingw", "original_exe")),
    # (Net part 4b: the connections and the transport against the original executable, net/trans_diff.cpp.)
    T("net.trans", "net/build_trans.bat", TMP + r"\trans_diff.exe", needs=("mingw", "original_exe")),
    # (Net part 5: the console's command processor against the original executable, net/cons_diff.cpp.)
    T("net.cons", "net/build_cons.bat", TMP + r"\cons_diff.exe", needs=("mingw", "original_exe")),
    # (Net part 6: the game's console commands and variables against the original executable, net/cvar_diff.cpp.)
    T("net.cvar", "net/build_cvar.bat", TMP + r"\cvar_diff.exe", needs=("mingw", "original_exe")),
    # (Net part 7: the players, teams and scores against the original executable, net/players_diff.cpp.)
    T("net.players", "net/build_players.bat", TMP + r"\players_diff.exe", needs=("mingw", "original_exe")),
    # (Net part 8: the replicated objects against the original executable, net/repl_diff.cpp.)
    T("net.repl", "net/build_repl.bat", TMP + r"\repl_diff.exe", needs=("mingw", "original_exe")),
    # (Branch net-forwarded-messages: forwarded object messages cleared by force, deleted once; net/fwd_test.cpp.)
    T("net.fwd", "net/build_fwd.bat", TMP + r"\fwd_test.exe", needs=("mingw",), summary=r"fwd: (\d+) checks, (\d+) failures"),
    # (Net part 9: the messages against the original executable, net/msgs_diff.cpp.)
    T("net.msgs", "net/build_msgs.bat", TMP + r"\msgs_diff.exe", needs=("mingw", "original_exe")),
    # (Net part 10: the game commands against the original executable, net/cmds_diff.cpp.)
    T("net.cmds", "net/build_cmds.bat", TMP + r"\cmds_diff.exe", needs=("mingw", "original_exe")),
    # (Net part 11a: the network game's core against the original executable, net/ng_diff.cpp.)
    T("net.ng", "net/build_ng.bat", TMP + r"\ng_diff.exe", needs=("mingw", "original_exe")),
    # (Net part 11b: the DirectPlay session against the original executable, net/sess_diff.cpp.)
    T("net.sess", "net/build_sess.bat", TMP + r"\sess_diff.exe", needs=("mingw", "original_exe")),
    # (Net part 12a: the voice chat's wrapper against the original executable, net/voice_diff.cpp.)
    T("net.voice", "net/build_voice.bat", TMP + r"\voice_diff.exe", needs=("mingw", "original_exe")),
    # (Net part 12b: the firewall against the original executable, net/fw_diff.cpp.)
    T("net.fw", "net/build_fw.bat", TMP + r"\fw_diff.exe", needs=("mingw", "original_exe")),
    # (Net part 12c: the LAN search, reporting and CD-key checks against the original executable, net/search_diff.cpp.)
    T("net.search", "net/build_search.bat", TMP + r"\search_diff.exe", needs=("mingw", "original_exe")),
    # (Net part 13a: the GameSpy SDK's utilities against the original executable, net/gsutil_diff.cpp.)
    T("net.gsutil", "net/build_gsutil.bat", TMP + r"\gsutil_diff.exe", needs=("mingw", "original_exe")),
    # (Net part 13b: GameSpy's CD key client and server against the original executable, net/gcd_diff.cpp.)
    T("net.gcd", "net/build_gcd.bat", TMP + r"\gcd_diff.exe", needs=("mingw", "original_exe")),
    # (Net part 13c: GameSpy's query & reporting against the original executable, net/qr2_diff.cpp.)
    T("net.qr2", "net/build_qr2.bat", TMP + r"\qr2_diff.exe", needs=("mingw", "original_exe")),
    # (Net part 13d: GameSpy's server browser against the original executable, net/browser_diff.cpp.)
    T("net.browser", "net/build_browser.bat", TMP + r"\browser_diff.exe", needs=("mingw", "original_exe")),
    # (Net part 14: the loading progress, the CD key and the GUIDs against the original executable, net/misc_diff.cpp.)
    T("net.misc", "net/build_misc.bat", TMP + r"\misc_diff.exe", needs=("mingw", "original_exe")),
    T("script_module", "script_module/build.bat", TMP + r"\script_module_test.exe",
      tree_copy="script_module/script_module_test.exe"),
    T("controls", "script_module/build_controls.bat", TMP + r"\controls_test.exe",
      tree_copy="script_module/controls_test.exe"),
    T("crash", "script_module/build_crash.bat", TMP + r"\crash_test.exe"),
    T("crash.msvc", "script_module/build_crash_msvc.bat", TMP + r"\crash_msvc\crash_test.exe", needs=("msvc",)),
    T("crowd", "script_module/build_crowd.bat", TMP + r"\crowd_test.exe"),
    T("explosion", "script_module/build_explosion.bat", TMP + r"\explosion_test.exe"),
    T("formation", "script_module/build_formation.bat", TMP + r"\formation_test.exe"),
    T("protection", "script_module/build_protection.bat", TMP + r"\protection_test.exe",
      tree_copy="script_module/protection_test.exe"),
    T("quick_messages", "script_module/build_quick_messages.bat", TMP + r"\quick_messages_test.exe"),
    T("speech", "script_module/build_speech.bat", TMP + r"\speech_test.exe", tree_copy="script_module/speech_test.exe"),
    T("stains", "script_module/build_stains.bat", TMP + r"\stains_test.exe"),
    T("shots", "shots/build.bat", TMP + r"\shots_test.exe"),
    # (Its save round trip reads equipment chunks from a quick save of the original: EQUIPMENT_SAVE above.)
    T("equipment", "equipment/build.bat", TMP + r"\equipment_test.exe", needs=("mingw", "equipment_save")),
    T("items", "items/build.bat", TMP + r"\items_test.exe", needs=("mingw", "equipment_save", "items_sav")),
    # (The human's side of the items: items_test.cpp built with HUMAN_ITEMS_TEST, game/human_items.cpp linked.)
    T("items.human", "items/build_human.bat", TMP + r"\human_items_test.exe", needs=("mingw", "equipment_save", "items_sav")),
    T("actors", "actors/build.bat", TMP + r"\actors_test.exe", needs=("mingw",)),
    # (The levels' collision files: MISSIONS_DIR, the unpacked missions; the sweeps are also compared with the
    # original executable's, HD2_ORIGINAL_EXE, and the game's DLLs, HD2_GAME_DIR: without them, with my own only.)
    T("collision", "collision/build.bat", TMP + r"\collision_test.exe", needs=("mingw", "missions")),
    # (The sphere sweeps against one shape, against the original's functions.)
    T("collision.sweepdiff", "collision/sweep_diff.bat", TMP + r"\sweep_diff.exe", needs=("mingw", "original_exe")),
    # (Physics objects on the real collision world; their steps also against the original executable's.)
    T("physics", "physics/build.bat", TMP + r"\physics_test.exe", needs=("mingw",)),
    # (The human's movement, every call against the original executable's.)
    T("human", "human/build.bat", TMP + r"\human_test.exe", needs=("mingw", "original_exe")),
    # (The movement base and the ragdoll, the same way: human/build_base.bat, HUMAN_BASE.)
    T("human.base", "human/build_base.bat", TMP + r"\human_base_test.exe", needs=("mingw", "original_exe")),
    # (The movement itself, game/human_movement.cpp: human/build_move.bat, HUMAN_MOVE.)
    T("human.move", "human/build_move.bat", TMP + r"\human_move_test.exe", needs=("mingw", "original_exe")),
    # (The animation mixer, game/human_anim_mixer.cpp: human/build_mixer.bat, HUMAN_MIXER.)
    T("human.mixer", "human/build_mixer.bat", TMP + r"\human_mixer_test.exe", needs=("mingw", "original_exe")),
    # (The animation player, game/human_anim_player.cpp through player_statics.cpp: human/build_player.bat, HUMAN_PLAYER.)
    T("human.player", "human/build_player.bat", TMP + r"\human_player_test.exe", needs=("mingw", "original_exe")),
    # (The special moves, game/human_special_moves.cpp: human/build_special.bat, HUMAN_SPECIAL.)
    T("human.special", "human/build_special.bat", TMP + r"\human_special_test.exe", needs=("mingw", "original_exe")),
    # (The idle and the interactions, game/human_idle.cpp: human/build_idle.bat, HUMAN_IDLE.)
    T("human.idle", "human/build_idle.bat", TMP + r"\human_idle_test.exe", needs=("mingw", "original_exe")),
    # (The visual, game/human_visual.cpp: human/build_visual.bat, HUMAN_VISUAL.)
    T("human.visual", "human/build_visual.bat", TMP + r"\human_visual_test.exe", needs=("mingw", "original_exe")),
    # (The lighting, game/human_lighting.cpp: human/build_lighting.bat, HUMAN_LIGHTING.)
    T("human.lighting", "human/build_lighting.bat", TMP + r"\human_lighting_test.exe", needs=("mingw", "original_exe")),
    # (The morph, game/human_morph.cpp through morph_statics.cpp: human/build_morph.bat, HUMAN_MORPH.)
    T("human.morph", "human/build_morph.bat", TMP + r"\human_morph_test.exe", needs=("mingw", "original_exe")),
    # (The work, game/human_work.cpp: human/build_work.bat, HUMAN_WORK.)
    T("human.work", "human/build_work.bat", TMP + r"\human_work_test.exe", needs=("mingw", "original_exe")),
    # (The weapon pose's skeleton and chains, game/human_pose_ik.cpp: human/build_ik.bat, HUMAN_IK.)
    T("human.ik", "human/build_ik.bat", TMP + r"\human_ik_test.exe", needs=("mingw", "original_exe")),
    # (The weapon in the hands and its holds, game/human_pose_weapon.cpp and _hold.cpp: human/build_weapon.bat, HUMAN_WEAPON.)
    T("human.weapon", "human/build_weapon.bat", TMP + r"\human_weapon_test.exe", needs=("mingw", "original_exe")),
    # (The prone body, the head and the seats, game/human_pose_body.cpp and _seats.cpp: human/build_body.bat, HUMAN_BODY.)
    T("human.body", "human/build_body.bat", TMP + r"\human_body_test.exe", needs=("mingw", "original_exe")),
    # (The dead body, game/human_pose_dead.cpp: human/build_dead.bat, HUMAN_DEAD.)
    T("human.dead", "human/build_dead.bat", TMP + r"\human_dead_test.exe", needs=("mingw", "original_exe")),
    # (The weapon pose's core, game/human_weapon_pose.cpp: human/build_core.bat, HUMAN_CORE.)
    T("human.core", "human/build_core.bat", TMP + r"\human_core_test.exe", needs=("mingw", "original_exe")),
    # (The weapon pose's saved games, game/human_weapon_pose.cpp: human/build_save.bat, HUMAN_SAVE.)
    T("human.save", "human/build_save.bat", TMP + r"\human_save_test.exe", needs=("mingw", "original_exe")),
    # (The human itself, game/human.cpp: human/build_human.bat, HUMAN_SELF.)
    T("human.self", "human/build_human.bat", TMP + r"\human_self_test.exe", needs=("mingw", "original_exe")),
    # (The human's combat, game/human_combat.cpp: human/build_combat.bat, HUMAN_COMBAT.)
    T("human.combat", "human/build_combat.bat", TMP + r"\human_combat_test.exe", needs=("mingw", "original_exe")),
    # (The human's control functions, game/human_control.cpp: human/build_control.bat, HUMAN_CONTROL.)
    T("human.control", "human/build_control.bat", TMP + r"\human_control_test.exe", needs=("mingw", "original_exe")),
    # (The controllers' base, game/human_controller.cpp: human/build_controller.bat, HUMAN_CONTROLLER.)
    T("human.controller", "human/build_controller.bat", TMP + r"\human_controller_test.exe", needs=("mingw", "original_exe")),
    # (The human's senses and events, game/human_senses.cpp, human_events.cpp: human/build_senses.bat, HUMAN_SENSES.)
    T("human.senses", "human/build_senses.bat", TMP + r"\human_senses_test.exe", needs=("mingw", "original_exe")),
    # (The humans keeping out of each other's way, game/human_crowd.cpp: human/build_crowd.bat, HUMAN_CROWD.)
    T("human.crowd", "human/build_crowd.bat", TMP + r"\human_crowd_test.exe", needs=("mingw", "original_exe")),
    # (The body forwarding to the human's work, movement and equipment, game/human_body.cpp: human/build_bodywrap.bat,
    # HUMAN_BODYWRAP.)
    T("human.bodywrap", "human/build_bodywrap.bat", TMP + r"\human_bodywrap_test.exe", needs=("mingw", "original_exe")),
    # (The human's state for a joining client, game/human_net.cpp: human/build_netstate.bat, HUMAN_NETSTATE.)
    T("human.netstate", "human/build_netstate.bat", TMP + r"\human_netstate_test.exe", needs=("mingw", "original_exe")),
    # (The speech sets and sound codes, game/human_speech.cpp: human/build_speechsets.bat, HUMAN_SPEECHSETS.)
    T("human.speechsets", "human/build_speechsets.bat", TMP + r"\human_speechsets_test.exe", needs=("mingw", "original_exe")),
    # (The humans' animation tables, game/human_anim_tables.cpp: human/build_animtables.bat, HUMAN_ANIMTABLES.)
    T("human.animtables", "human/build_animtables.bat", TMP + r"\human_animtables_test.exe", needs=("mingw", "original_exe")),
    # (The blood stains, game/human_stains.cpp: human/build_stains.bat, HUMAN_STAINS.)
    T("human.stains", "human/build_stains.bat", TMP + r"\human_stains_test.exe", needs=("mingw", "original_exe")),
    # (The controllers' network messages, game/controller_messages.cpp: human/build_ctrlmsg.bat, HUMAN_CTRLMSG.)
    T("human.ctrlmsg", "human/build_ctrlmsg.bat", TMP + r"\human_ctrlmsg_test.exe", needs=("mingw", "original_exe")),
    # (The AI controllers' parts, game/ai_parts.cpp: human/build_aiparts.bat, HUMAN_AIPARTS.)
    T("human.aiparts", "human/build_aiparts.bat", TMP + r"\human_aiparts_test.exe", needs=("mingw", "original_exe")),
    # (The AI controllers' base, game/ai_controller.cpp: human/build_aictl.bat, HUMAN_AICTL on the controller build.)
    T("human.aictl", "human/build_aictl.bat", TMP + r"\human_aictl_test.exe", needs=("mingw", "original_exe")),
    # (The network clients' controller of other players' humans, game/remote_controller.cpp: human/build_remote.bat.)
    T("human.remote", "human/build_remote.bat", TMP + r"\human_remote_test.exe", needs=("mingw", "original_exe")),
    T("human.aisenses", "human/build_aisenses.bat", TMP + r"\human_aisenses_test.exe", needs=("mingw", "original_exe")),
    T("human.aicombat", "human/build_aicombat.bat", TMP + r"\human_aicombat_test.exe", needs=("mingw", "original_exe")),
    T("human.mtai", "human/build_mtai.bat", TMP + r"\human_mtai_test.exe", needs=("mingw", "original_exe")),
    T("human.sniper", "human/build_sniper.bat", TMP + r"\human_sniper_test.exe", needs=("mingw", "original_exe")),
    T("human.scripted", "human/build_scripted.bat", TMP + r"\human_scripted_test.exe", needs=("mingw", "original_exe")),
    T("human.playerctl", "human/build_playerctl.bat", TMP + r"\human_playerctl_test.exe", needs=("mingw", "original_exe")),
    T("human.playerwpn", "human/build_playerwpn.bat", TMP + r"\human_playerwpn_test.exe", needs=("mingw", "original_exe")),
    T("human.playernet", "human/build_playernet.bat", TMP + r"\human_playernet_test.exe", needs=("mingw", "original_exe")),
    T("human.enemy", "human/build_enemy.bat", TMP + r"\human_enemy_test.exe", needs=("mingw", "original_exe")),
    T("human.squad", "human/build_squad.bat", TMP + r"\human_squad_test.exe", needs=("mingw", "original_exe")),
    T("human.commander", "human/build_commander.bat", TMP + r"\human_commander_test.exe", needs=("mingw", "original_exe")),
    T("human.aimove", "human/build_aimove.bat", TMP + r"\human_aimove_test.exe", needs=("mingw", "original_exe")),
    # (Human part 47: the controls, game/input_controls.cpp, against the original's.)
    T("human.controls", "controls/build_diff.bat", TMP + r"\controls_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="controls/controls_diff.exe"),
    # (Human part 48: the controls' base, game/control.cpp, against the original's.)
    T("human.control_base", "controls/build_base.bat", TMP + r"\control_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="controls/control_diff.exe"),
    # (Human part 49 on: game/controls.cpp's controls against the original's, controls/controls_kit.inc.)
    T("human.controls_small", "controls/build_small.bat", TMP + r"\small_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="controls/small_diff.exe"),
    T("human.controls_medium", "controls/build_medium.bat", TMP + r"\medium_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="controls/medium_diff.exe"),
    T("human.controls_check", "controls/build_check.bat", TMP + r"\check_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="controls/check_diff.exe"),
    T("human.controls_edit", "controls/build_edit.bat", TMP + r"\edit_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="controls/edit_diff.exe"),
    T("human.controls_group", "controls/build_group.bat", TMP + r"\group_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="controls/group_diff.exe"),
    T("human.controls_skill", "controls/build_skill.bat", TMP + r"\skill_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="controls/skill_diff.exe"),
    T("human.controls_info", "controls/build_info.bat", TMP + r"\info_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="controls/info_diff.exe"),
    T("human.controls_list", "controls/build_list.bat", TMP + r"\list_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="controls/list_diff.exe"),
    T("human.controls_bar", "controls/build_bar.bat", TMP + r"\bar_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="controls/bar_diff.exe"),
    T("human.controls_hide", "controls/build_hide.bat", TMP + r"\hide_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="controls/hide_diff.exe"),
    T("human.controls_server", "controls/build_server.bat", TMP + r"\server_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="controls/server_diff.exe"),
    T("human.controls_hotkey", "controls/build_hotkey.bat", TMP + r"\hotkey_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="controls/hotkey_diff.exe"),
    T("human.controls_pictures", "controls/build_pictures.bat", TMP + r"\pictures_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="controls/pictures_diff.exe"),
    T("human.controls_players", "controls/build_players.bat", TMP + r"\players_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="controls/players_diff.exe"),
    T("human.controls_movie", "controls/build_movie.bat", TMP + r"\movie_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="controls/movie_diff.exe"),
    T("human.interface_compass", "interface/build_compass.bat", TMP + r"\compass_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="interface/compass_diff.exe"),
    T("human.interface_messages", "interface/build_messages.bat", TMP + r"\messages_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="interface/messages_diff.exe"),
    T("human.interface_members", "interface/build_members.bat", TMP + r"\members_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="interface/members_diff.exe"),
    T("human.interface_status", "interface/build_status.bat", TMP + r"\status_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="interface/status_diff.exe"),
    T("human.interface_crosshair", "interface/build_crosshair.bat", TMP + r"\crosshair_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="interface/crosshair_diff.exe"),
    T("human.interface_overlays", "interface/build_overlays.bat", TMP + r"\overlays_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="interface/overlays_diff.exe"),
    T("human.interface_selectors", "interface/build_selectors.bat", TMP + r"\selectors_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="interface/selectors_diff.exe"),
    T("human.interface_info", "interface/build_info.bat", TMP + r"\info_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="interface/info_diff.exe"),
    T("human.interface_signals", "interface/build_signals.bat", TMP + r"\signals_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="interface/signals_diff.exe"),
    T("human.interface_map", "interface/build_map.bat", TMP + r"\map_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="interface/map_diff.exe"),
    T("human.interface_rollmenu", "interface/build_rollmenu.bat", TMP + r"\rollmenu_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="interface/rollmenu_diff.exe"),
    T("human.interface_scrollbar", "interface/build_scrollbar.bat", TMP + r"\scrollbar_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="interface/scrollbar_diff.exe"),
    T("human.interface_inventory", "interface/build_inventory.bat", TMP + r"\inventory_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="interface/inventory_diff.exe"),
    T("human.interface_command", "interface/build_command.bat", TMP + r"\command_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="interface/command_diff.exe"),
    T("human.interface_commandb", "interface/build_commandb.bat", TMP + r"\commandb_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="interface/commandb_diff.exe"),
    T("human.interface_commandc", "interface/build_commandc.bat", TMP + r"\commandc_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="interface/commandc_diff.exe"),
    T("human.interface_ui", "interface/build_ui.bat", TMP + r"\ui_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="interface/ui_diff.exe"),
    T("human.first_person_view", "interface/build_fpv.bat", TMP + r"\fpv_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="interface/fpv_diff.exe"),
    T("human.team", "team/build_team.bat", TMP + r"\team_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="team/team_diff.exe"),
    T("human.campaign", "campaign/build_campaign.bat", TMP + r"\campaign_diff.exe", needs=("mingw", "original_exe", "data"),
      tree_copy="campaign/campaign_diff.exe"),
    T("human.game_save", "game_save/build_game_save.bat", TMP + r"\game_save_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="game_save/game_save_diff.exe"),
    T("human.game", "game_save/build_game_diff.bat", TMP + r"\game_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="game_save/game_diff.exe"),
    T("human.core_files", "core/build_core_diff.bat", TMP + r"\core_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="core/core_diff.exe"),
    T("human.small_files", "core/build_small_diff.bat", TMP + r"\small_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="core/small_diff.exe"),
    T("net.autorestart", "net/build_autorestart_diff.bat", TMP + r"\autorestart_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="net/autorestart_diff.exe"),
    T("human.mtmix", "melee_tracker/build_mtmix.bat", TMP + r"\mtmix_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="melee_tracker/mtmix_diff.exe"),
    T("human.mtmove", "melee_tracker/build_mtmove.bat", TMP + r"\mtmove_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="melee_tracker/mtmove_diff.exe"),
    T("human.mt", "melee_tracker/build_mt.bat", TMP + r"\mt_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="melee_tracker/mt_diff.exe"),
    T("script.compiler", "script/build_sc.bat", TMP + r"\sc_diff.exe", needs=("mingw", "original_exe", "data"),
      tree_copy="script/sc_diff.exe"),
    T("script.interpreter", "script/build_vm.bat", TMP + r"\vm_diff.exe", needs=("mingw", "original_exe", "data"),
      tree_copy="script/vm_diff.exe"),
    T("script.commands", "script/build_cmd.bat", TMP + r"\cmd_diff.exe", needs=("mingw", "original_exe", "data"),
      tree_copy="script/cmd_diff.exe"),
    T("script.module", "script/build_mod.bat", TMP + r"\mod_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/mod_diff.exe"),
    T("camera.module", "script/build_cam.bat", TMP + r"\cam_diff.exe", needs=("mingw", "original_exe", "data"),
      tree_copy="script/cam_diff.exe"),
    # (Mission loader part 1: the mission's loading against the original executable, script/ml_diff.cpp.)
    T("mission.loader", "script/build_ml.bat", TMP + r"\ml_diff.exe", needs=("mingw", "original_exe", "data"),
      tree_copy="script/ml_diff.exe"),
    # (Junkers part 1: the Junkers 88 bomber against the original executable, script/jk_diff.cpp.)
    T("junkers", "script/build_jk.bat", TMP + r"\jk_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/jk_diff.exe"),
    # (Air attack part 1: the strafing fighter planes against the original executable, script/aa_diff.cpp.)
    T("air.attack", "script/build_aa.bat", TMP + r"\aa_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/aa_diff.exe"),
    # (Heavy fire support part 1: the air attacks and artillery strikes against the original executable, script/hf_diff.cpp.)
    T("heavy.fire", "script/build_hf.bat", TMP + r"\hf_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/hf_diff.exe"),
    # (Submarine part 1: the submarines against the original executable, script/sb_diff.cpp.)
    T("submarine", "script/build_sb.bat", TMP + r"\sb_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/sb_diff.exe"),
    # (Train part 1: the trains and their track player against the original executable, script/tr_diff.cpp.)
    T("train", "script/build_tr.bat", TMP + r"\tr_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/tr_diff.exe"),
    # (Seat weapon part 1: the weapons at vehicles' seats against the original executable, script/sw_diff.cpp; a part of
    # the cases on the shipped cars' rigs, the vehicle suites' exported models, handed over as HD2_SW_CARS.)
    T("seat.weapon.orig", "script/build_sw.bat", TMP + r"\sw_diff.exe", needs=("mingw", "original_exe", CARS),
      tree_copy="script/sw_diff.exe"),
    # (Static weapon part 1: the guns on mounts against the original executable, script/st_diff.cpp.)
    T("static.weapon.orig", "script/build_st.bat", TMP + r"\st_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/st_diff.exe"),
    # (Sight part 1: the sight module against the original executable, script/sg_diff.cpp.)
    T("sight.orig", "script/build_sg.bat", TMP + r"\sg_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/sg_diff.exe"),
    # (Track part 1: the track module and its spline players against the original executable, script/tk_diff.cpp;
    # the game missions' tracks.dat.)
    T("track", "script/build_tk.bat", TMP + r"\tk_diff.exe", needs=("mingw", "original_exe", "data"),
      tree_copy="script/tk_diff.exe"),
    # (Mine part 1: the mines against the original executable, script/mn_diff.cpp.)
    T("mine", "script/build_mn.bat", TMP + r"\mn_diff.exe", needs=("mingw", "original_exe"), tree_copy="script/mn_diff.exe"),
    # (Server review phase 2 part 3: the shots against the original executable, script/sh_diff.cpp; the server's
    # in ds_translate mode.)
    T("shots_diff", "script/build_sh.bat", TMP + r"\sh_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/sh_diff.exe"),
    # (Ladder part 1: the ladders against the original executable, script/ld_diff.cpp.)
    T("ladder", "script/build_ld.bat", TMP + r"\ld_diff.exe", needs=("mingw", "original_exe"), tree_copy="script/ld_diff.exe"),
    # (Explosive place part 1: the explosive places against the original executable, script/ep_diff.cpp.)
    T("explosive_place", "script/build_ep.bat", TMP + r"\ep_diff.exe", needs=("mingw", "original_exe"), tree_copy="script/ep_diff.exe"),
    # (Barrel part 1: the barrels against the original executable, script/br_diff.cpp.)
    T("barrel", "script/build_br.bat", TMP + r"\br_diff.exe", needs=("mingw", "original_exe"), tree_copy="script/br_diff.exe"),
    # (Fish part 1: the schools of fish against the original executable, script/fs_diff.cpp.)
    T("fish", "script/build_fs.bat", TMP + r"\fs_diff.exe", needs=("mingw", "original_exe"), tree_copy="script/fs_diff.exe"),
    # (Bike part 1: the bicycles against the original executable, script/bk_diff.cpp.)
    T("bike", "script/build_bk.bat", TMP + r"\bk_diff.exe", needs=("mingw", "original_exe"), tree_copy="script/bk_diff.exe"),
    # (Door part 1: the doors against the original executable, script/dr_diff.cpp.)
    T("door", "script/build_dr.bat", TMP + r"\dr_diff.exe", needs=("mingw", "original_exe"), tree_copy="script/dr_diff.exe"),
    # (Supply box part 1: the supply boxes against the original executable, script/su_diff.cpp.)
    T("supply_box", "script/build_su.bat", TMP + r"\su_diff.exe", needs=("mingw", "original_exe"), tree_copy="script/su_diff.exe"),
    # (Formation part 1: the formations' shapes against the original executable, script/fm_diff.cpp.)
    T("formation_shape", "script/build_fm.bat", TMP + r"\fm_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/fm_diff.exe"),
    # (Checkpoint network part 1: the checkpoint networks, their points and loader against the original executable, on
    # the shipped missions' networks and the test's, script/cn_diff.cpp.)
    T("checkpoint_network", "script/build_cn.bat", TMP + r"\cn_diff.exe", needs=("mingw", "original_exe", "data"),
      tree_copy="script/cn_diff.exe"),
    # (Checkpoint search part 1: the networks' reachability queries, cover picking and path searches against the
    # original executable, script/cs_diff.cpp over cn_diff.cpp.)
    T("checkpoint_search", "script/build_cs.bat", TMP + r"\cs_diff.exe", needs=("mingw", "original_exe", "data"),
      tree_copy="script/cs_diff.exe"),
    # (Vehicle physics part 1: the rigid bodies against the original executable, script/rb_diff.cpp.)
    T("rigid_body", "script/build_rb.bat", TMP + r"\rb_diff.exe", needs=("mingw", "original_exe"), tree_copy="script/rb_diff.exe"),
    # (Vehicle physics part 2 on: the vehicles against the original executable, script/vh_diff.cpp, on the shipped cars'
    # rigs and parameter blocks.)
    T("vehicle.orig", "script/build_vh.bat", TMP + r"\vh_diff.exe", needs=("mingw", "original_exe", "data", CARS, CARBINS),
      tree_copy="script/vh_diff.exe", timeout=1200),
    # (Car part 1 on: the car actor against the original executable, script/cr_diff.cpp over vh_diff.cpp's rigs.)
    T("car.orig", "script/build_cr.bat", TMP + r"\cr_diff.exe", needs=("mingw", "original_exe", "data", CARS, CARBINS),
      tree_copy="script/cr_diff.exe", timeout=2400),
    # (Animation actor part 1 on: the destructible scene objects against the original executable, script/an_diff.cpp.)
    T("animation_actor", "script/build_an.bat", TMP + r"\an_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/an_diff.exe"),
    # (Item actor part 1 on: the items lying in the scene against the original executable, script/it_diff.cpp.)
    T("item_actor", "script/build_it.bat", TMP + r"\it_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/it_diff.exe"),
    # (Spawn point part 1 on: the spawn points against the original executable, script/sp_diff.cpp.)
    T("spawn_point", "script/build_sp.bat", TMP + r"\sp_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/sp_diff.exe"),
    # (MP zone part 1 on: the multiplayer zones against the original executable, script/mz_diff.cpp.)
    T("mp_zone", "script/build_mz.bat", TMP + r"\mz_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/mz_diff.exe"),
    # (Pike part 1 on: the pikes against the original executable, script/pk_diff.cpp.)
    T("pike", "script/build_pk.bat", TMP + r"\pk_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/pk_diff.exe"),
    # (Fowl generator part 1 on: the flocks of birds against the original executable, script/fg_diff.cpp.)
    T("fowl_generator", "script/build_fg.bat", TMP + r"\fg_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/fg_diff.exe"),
    # (TS explosion part 1 on: the timed scripted explosions against the original executable, script/tx_diff.cpp.)
    T("ts_explosion", "script/build_tx.bat", TMP + r"\tx_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/tx_diff.exe"),
    # (Document place part 1 on: the places documents are delivered to against the original executable,
    # script/dp_diff.cpp.)
    T("document_place", "script/build_dp.bat", TMP + r"\dp_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/dp_diff.exe"),
    # (Switch part 1 on: the switches against the original executable, script/sx_diff.cpp.)
    T("switch_actor", "script/build_sx.bat", TMP + r"\sx_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/sx_diff.exe"),
    # (Radio part 1 on: the radios against the original executable, script/ro_diff.cpp.)
    T("radio", "script/build_ro.bat", TMP + r"\ro_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/ro_diff.exe"),
    # (Wire cut part 1 on: the breakable fences against the original executable, script/wc_diff.cpp.)
    T("wire_cut", "script/build_wc.bat", TMP + r"\wc_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/wc_diff.exe"),
    # (Clock part 1 on: the clocks against the original executable, script/ck_diff.cpp.)
    T("clock", "script/build_ck.bat", TMP + r"\ck_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/ck_diff.exe"),
    # (Photo place part 1 on: the places to photograph against the original executable, script/pp_diff.cpp.)
    T("photo_place", "script/build_pp.bat", TMP + r"\pp_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/pp_diff.exe"),
    # (Debris part 1 on: the thrown-off parts against the original executable, script/de_diff.cpp.)
    T("debris", "script/build_de.bat", TMP + r"\de_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/de_diff.exe"),
    # (Null actor part 1 on: the actors that do nothing against the original executable, script/nl_diff.cpp.)
    T("null_actor", "script/build_nl.bat", TMP + r"\nl_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/nl_diff.exe"),
    # (Birds part 1 on: the birds of the mission against the original executable, script/bd_diff.cpp.)
    T("birds", "script/build_bd.bat", TMP + r"\bd_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/bd_diff.exe"),
    # (Path points part 1 on: an order's path on the command map against the original executable, script/pt_diff.cpp.)
    T("path_points", "script/build_pt.bat", TMP + r"\pt_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/pt_diff.exe"),
    # (Explosion wave part 1 on: an explosion spreading through the world against the original executable,
    # script/ew_diff.cpp.)
    T("explosion_wave", "script/build_ew.bat", TMP + r"\ew_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/ew_diff.exe"),
    T("periodic_links", "script/build_pl.bat", TMP + r"\pl_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/pl_diff.exe"),
    T("melee_tracker_route", "script/build_rt.bat", TMP + r"\rt_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/rt_diff.exe"),
    T("vertex_anim", "script/build_va.bat", TMP + r"\va_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/va_diff.exe"),
    T("surface_marks", "script/build_sm.bat", TMP + r"\sm_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/sm_diff.exe"),
    T("volumetrics", "script/build_vo.bat", TMP + r"\vo_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/vo_diff.exe"),
    T("decorators", "script/build_dc.bat", TMP + r"\dc_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/dc_diff.exe"),
    # (Parts 1 to 3: the particle, the emitter, the module; three summaries.)
    T("particles", "script/build_px.bat", TMP + r"\px_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/px_diff.exe", runs=3),
    # (GEffects parts 1 and 2: the graphic effects module against the original executable, script/ge_diff.cpp; two
    # summaries.)
    T("geffects", "script/build_ge.bat", TMP + r"\ge_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/ge_diff.exe", runs=2),
    # (Car effects: the vehicles' particle effects and their emitter pool, script/ce_diff.cpp.)
    T("car_effects", "script/build_ce.bat", TMP + r"\ce_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/ce_diff.exe"),
    # (Versions: the destructible objects, script/vr_diff.cpp.)
    T("versions", "script/build_vr.bat", TMP + r"\vr_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/vr_diff.exe"),
    # (The application: the state machine, the save and load commands, script/ga_diff.cpp.)
    T("game_app", "script/build_ga.bat", TMP + r"\ga_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/ga_diff.exe"),
    T("sound_module", "script/build_sd.bat", TMP + r"\sd_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/sd_diff.exe"),
    T("speech_slots", "script/build_sl.bat", TMP + r"\sl_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="script/sl_diff.exe"),
    # (The profile group against the original executable: the soldier roster, the mission squad, the player, the keys,
    # the smaller objects, the profile itself.)
    T("profile_roster", "profile/build_roster_diff.bat", TMP + r"\roster_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="profile/roster_diff.exe"),
    T("profile_squad", "profile/build_squad_diff.bat", TMP + r"\squad_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="profile/squad_diff.exe"),
    T("profile_player", "profile/build_player_diff.bat", TMP + r"\player_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="profile/player_diff.exe"),
    T("profile_keys", "profile/build_keys_diff.bat", TMP + r"\keys_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="profile/keys_diff.exe"),
    T("profile_misc", "profile/build_misc_diff.bat", TMP + r"\misc_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="profile/misc_diff.exe"),
    T("profile_game", "profile/build_gprofile_diff.bat", TMP + r"\gprofile_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="profile/gprofile_diff.exe"),
    # (The small files beside them: the dialogue subtitles, the loadout presets, the multiplayer settings,
    # the equipment menus' store lists, the crash report.)
    T("quick_messages_diff", "profile/build_quick_diff.bat", TMP + r"\quick_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="profile/quick_diff.exe"),
    T("loadout_presets", "profile/build_presets_diff.bat", TMP + r"\presets_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="profile/presets_diff.exe"),
    T("mp_settings", "profile/build_mpset_diff.bat", TMP + r"\mpset_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="profile/mpset_diff.exe"),
    T("mp_game_setup", "profile/build_mpgame_diff.bat", TMP + r"\mpgame_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="profile/mpgame_diff.exe"),
    T("store_list", "profile/build_store_diff.bat", TMP + r"\store_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="profile/store_diff.exe"),
    # (The application core: the start, the main loop, the end, profile/app_diff.cpp.)
    T("app_diff", "profile/build_app_diff.bat", TMP + r"\app_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="profile/app_diff.exe"),
    # (The menus: the cursor, the screens, the menu state, the controls' factory, the XML files and text styles, the fonts.)
    T("menu_cursor", "menu/build_cursor_diff.bat", TMP + r"\cursor_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="menu/cursor_diff.exe"),
    T("menu_screen", "menu/build_screen_diff.bat", TMP + r"\screen_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="menu/screen_diff.exe"),
    T("menu_state", "menu/build_menu_state_diff.bat", TMP + r"\menu_state_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="menu/menu_state_diff.exe"),
    T("menu_factory", "menu/build_factory_diff.bat", TMP + r"\factory_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="menu/factory_diff.exe"),
    T("menu_xml", "menu/build_xml_diff.bat", TMP + r"\xml_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="menu/xml_diff.exe"),
    T("menu_font", "menu/build_font_diff.bat", TMP + r"\font_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="menu/font_diff.exe"),
    T("menu_text_box", "menu/build_text_box_diff.bat", TMP + r"\text_box_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="menu/text_box_diff.exe"),
    T("menu_loader", "menu/build_loader_diff.bat", TMP + r"\loader_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="menu/loader_diff.exe"),
    T("menu_video", "menu/build_video_diff.bat", TMP + r"\video_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="menu/video_diff.exe"),
    T("menu_small", "menu/build_small_diff.bat", TMP + r"\small_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="menu/small_diff.exe"),
    T("menu_debriefing", "menu/build_debriefing_diff.bat", TMP + r"\debriefing_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="menu/debriefing_diff.exe"),
    T("menu_options_handler", "menu/build_options_handler_diff.bat", TMP + r"\options_handler_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="menu/options_handler_diff.exe"),
    T("menu_soldier", "menu/build_soldier_diff.bat", TMP + r"\soldier_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="menu/soldier_diff.exe"),
    T("menu_panel", "menu/build_panel_diff.bat", TMP + r"\panel_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="menu/panel_diff.exe"),
    T("menu_game_menu", "menu/build_game_menu_diff.bat", TMP + r"\game_menu_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="menu/game_menu_diff.exe"),
    T("menu_squad_menu", "menu/build_squad_menu_diff.bat", TMP + r"\squad_menu_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="menu/squad_menu_diff.exe"),
    T("menu_equipment_screen", "menu/build_equipment_screen_diff.bat", TMP + r"\equipment_screen_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="menu/equipment_screen_diff.exe"),
    T("menu_main_menu", "menu/build_main_menu_diff.bat", TMP + r"\main_menu_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="menu/main_menu_diff.exe"),
    T("crash_report_diff", "profile/build_crash_diff.bat", TMP + r"\crash_diff.exe", needs=("mingw", "original_exe"),
      tree_copy="profile/crash_diff.exe"),
    # Builds that run on the game data with their own judging.
    T("checkpoints", "checkpoints/build.bat", "checkpoints/harness.exe", summary=r"(\d+) missions, (\d+) failures",
      needs=("mingw", "data"), hardcoded_data=True),
    T("profile", "profile/build.bat", "profile/harness.exe", summary=r"^(\d+) failures", runs=6,
      needs=("mingw", "data"), hardcoded_data=True,
      restores=["profile/run/profile1.sav", "profile/run/PlayersProfiles/Tester/profile.sav"]),
    # Build only here; run by this script.
    suite("net_quantization", "net_quantization/build.bat", "net_quantization/quant_test.exe", "run",
          ["mingw"], args=[], summary=r"(\d+) cases, (\d+) failures", timeout=600),
    suite("car_tables", "car_tables/build.bat", "car_tables/harness.exe", "car_tables", ["mingw", "data"], timeout=600),
    suite("vehicle_params", "vehicle_params/build.bat", "vehicle_params/harness.exe", "vehicle_params",
          ["mingw", "data"], timeout=600, also_built=["vehicle_params/apply.exe"],
          note="ORIG_DIR (origread.py's original-reader simulation) not run; apply.exe built, not run"),
    suite("mp_setup", "mp_setup/build.bat", "mp_setup/harness.exe", "mp_setup", ["mingw", "mp_data"], timeout=900),
]


# ---------------------------------------------------------------- helpers

def expand(path):
    path = path.replace("%TEMP%", TEMP)
    if POSIX:
        path = path.replace("\\", "/")
    return path if os.path.isabs(path) else os.path.join(HERE, path)


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def run_bounded(cmd, log, cwd=None, timeout=600, env=None):
    """Runs cmd, writing the output's tail (TAIL bytes) to log. Returns (exit code or 'timeout', tail text)."""
    with open(log, "wb") as out:
        p = subprocess.Popen(cmd, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env,
                             creationflags=getattr(subprocess, "CREATE_NEW_PROCESS_GROUP", 0),
                             start_new_session=POSIX)
        tail = bytearray()
        start = time.time()
        timed_out = False
        import threading

        def pump():
            for chunk in iter(lambda: p.stdout.read1(65536) if hasattr(p.stdout, "read1") else p.stdout.read(65536), b""):
                tail.extend(chunk)
                if len(tail) > TAIL:
                    del tail[:len(tail) - TAIL]

        t = threading.Thread(target=pump, daemon=True)
        t.start()
        while p.poll() is None:
            if time.time() - start > timeout:
                timed_out = True
                if POSIX:
                    try:
                        os.killpg(p.pid, signal.SIGKILL)
                    except OSError:
                        pass
                else:
                    subprocess.run(["taskkill", "/T", "/F", "/PID", str(p.pid)], capture_output=True)
                break
            time.sleep(0.2)
        p.wait()
        t.join(5)
        out.write(bytes(tail))
    text = bytes(tail).decode("latin-1")
    return ("timeout" if timed_out else p.returncode), text


def bat_cmd(bat, *args):
    if POSIX:
        return [sys.executable, os.path.join(HERE, "posix_bat.py"), expand(bat), *args]
    return ["cmd", "/d", "/c", "call", expand(bat), *args]


# ---------------------------------------------------------------- gcov

def covered(s):
    return "msvc" not in s["needs"]


def bat_for(s, ctx):
    """The build script to call: the suite's own, or with --coverage a copy beside it (its %~dp0 must
    stay the same) whose g++ line building the suite's executable has the coverage options."""
    bat = expand(s["bat"])
    cov = ctx and ctx.get("cov")
    if not cov or not covered(s):
        return bat
    if cov.get("bat"):
        return cov["bat"]
    text = open(bat, encoding="latin-1").read()
    joined = re.sub(r"\^[ \t]*\r?\n[ \t]*", " ", text)      # (continuation lines joined)
    exe = os.path.basename(s["exe"])
    lines, done = [], 0
    for line in joined.splitlines():
        m = re.match(r"(\s*)g\+\+ ", line)
        if m and exe in line:
            line = '%sg++ --coverage -dumpdir "%s\\\\" %s' % (m.group(1), cov["notes"], line[m.end():])
            done += 1
        lines.append(line)
    if not done:
        raise RuntimeError("no g++ line building %s in %s" % (exe, s["bat"]))
    path = os.path.join(os.path.dirname(bat), "zz_cov_%s.bat" % s["name"].replace(".", "_"))
    open(path, "w", encoding="latin-1", newline="\r\n").write("\n".join(lines) + "\n")
    cov["bat"] = path
    return path


def cov_env(ctx, tag):
    """With --coverage: the environment sending a run's .gcda files to its own folder."""
    cov = ctx and ctx.get("cov")
    if not cov or not cov.get("bat"):
        return None
    d = os.path.join(cov["dir"], "runs", tag)
    os.makedirs(d, exist_ok=True)
    notes = os.path.normpath(cov["notes"])
    strip = len([p for p in notes.split(os.sep) if p])
    return dict(os.environ, GCOV_PREFIX=d, GCOV_PREFIX_STRIP=str(strip))


def production_path(path, cwd):
    """A gcov source path as a repository path when it is a production source (src/, not tier1), else None."""
    full = os.path.normcase(os.path.normpath(os.path.join(cwd, path)))
    src = os.path.normcase(os.path.join(ROOT, "src")) + os.sep
    if not full.startswith(src) or (os.sep + "tier1" + os.sep) in full:
        return None
    return os.path.relpath(full, os.path.normcase(ROOT)).replace(os.sep, "/")


def gather_coverage(s, ctx):
    """gcov over every run folder of the suite; the production sources' counts added up:
    {file: {"lines": {n: count}, "functions": {name: [line, count, demangled]}, "branches": {"n:i": count}}}."""
    import gzip
    cov = ctx["cov"]
    notes = glob.glob(os.path.join(cov["notes"], "*.gcno"))
    runs = sorted(glob.glob(os.path.join(cov["dir"], "runs", "*")))
    cwd = os.path.dirname(expand(s["bat"]))
    gcov = (shutil.which("gcov") or "gcov") if POSIX else os.path.join(os.path.dirname(MINGW), "gcov.exe")
    total = {}
    for run in runs:
        for n in notes:
            shutil.copy2(n, run)
        subprocess.run([gcov, "--json-format", "-b", "-o", run] + [os.path.basename(n) for n in notes],
                       cwd=run, capture_output=True)
        for j in glob.glob(os.path.join(run, "*.gcov.json.gz")):
            for f in json.load(gzip.open(j))["files"]:
                rel = production_path(f["file"], cwd)
                if not rel:
                    continue
                t = total.setdefault(rel, {"lines": {}, "functions": {}, "branches": {}})
                for ln in f["lines"]:
                    no = str(ln["line_number"])
                    t["lines"][no] = t["lines"].get(no, 0) + ln["count"]
                    for i, b in enumerate(x for x in ln["branches"] if not x.get("throw")):
                        key = "%s:%d" % (no, i)
                        t["branches"][key] = t["branches"].get(key, 0) + b["count"]
                for fn in f["functions"]:
                    e = t["functions"].setdefault(fn["name"], [fn["start_line"], 0, fn.get("demangled_name", "")])
                    e[1] += fn["execution_count"]
    return total


def merge_coverage(into, part):
    for rel, t in part.items():
        m = into.setdefault(rel, {"lines": {}, "functions": {}, "branches": {}})
        for k in ("lines", "branches"):
            for key, c in t[k].items():
                m[k][key] = m[k].get(key, 0) + c
        for name, (line, c, dem) in t["functions"].items():
            e = m["functions"].setdefault(name, [line, 0, dem])
            e[1] += c


def coverage_counts(t):
    lines = t["lines"].values()
    fns = [c for _, c, _ in t["functions"].values()]
    br = t["branches"].values()
    return (sum(1 for c in lines if c), len(lines), sum(1 for c in fns if c), len(fns),
            sum(1 for c in br if c), len(br))


def write_coverage(ctx, ident, per_suite, merged):
    import gzip
    d = os.path.join(ctx["work"], "coverage")
    with gzip.open(os.path.join(d, "coverage.json.gz"), "wt") as f:
        json.dump(dict(identity=ident, suites={k: sorted(v) for k, v in per_suite.items()}, files=merged), f)

    def pct(a, b):
        return "%.1f" % (100.0 * a / b) if b else "-"

    tot = [0] * 6
    rows = []
    for rel in sorted(merged):
        c = coverage_counts(merged[rel])
        tot = [a + b for a, b in zip(tot, c)]
        rows.append("| %s | %d / %d | %d / %d | %d / %d (%s %%) |" % (rel, c[0], c[1], c[2], c[3], c[4], c[5],
                                                                      pct(c[4], c[5])))
    lines = ["# Harness coverage (gcov)", "",
             "- Revision: `%s`%s" % (ident["revision"], " plus %d uncommitted changes" % len(ident["uncommitted"])
                                      if ident["uncommitted"] else ""),
             "- Suites measured: %d (%s)" % (len(per_suite), ", ".join(sorted(per_suite))),
             "- Production sources: those under src/ that a measured suite compiles (its .gcno); the suites' own "
             "files and fakes are left out. Files no suite compiles are not in this table.",
             "- Branches: gcov's branch outcomes, exception edges left out; a header's inline code counts once per "
             "line however many objects include it.", "",
             "| | Lines | Functions | Branch outcomes taken |", "|---|---:|---:|---:|",
             "| **all %d files** | %d / %d (%s %%) | %d / %d (%s %%) | %d / %d (%s %%) |" % (
                 len(merged), tot[0], tot[1], pct(tot[0], tot[1]), tot[2], tot[3], pct(tot[2], tot[3]), tot[4],
                 tot[5], pct(tot[4], tot[5])), "",
             "| Source | Lines | Functions | Branch outcomes taken |", "|---|---:|---:|---:|"] + rows
    # The client's sources no measured suite compiles: outside the table above, not 0 % inside it.
    unmeasured = []
    for dp, dirs, fns in os.walk(os.path.join(ROOT, "src")):
        dirs[:] = [x for x in dirs if x != "tier1"]
        for f in fns:
            if f.endswith(".cpp"):
                rel = os.path.relpath(os.path.join(dp, f), ROOT).replace(os.sep, "/")
                if rel not in merged:
                    n = sum(1 for _ in open(os.path.join(dp, f), encoding="utf-8", errors="replace"))
                    unmeasured.append((rel, n))
    total_cpp = len(unmeasured) + sum(1 for r in merged if r.endswith(".cpp"))
    lines[4:4] = ["- Client .cpp files no suite compiles: %d of %d (%d source lines): listed at the end. The "
                  "percentages are of the measured files only." % (len(unmeasured), total_cpp,
                                                                  sum(n for _, n in unmeasured))]
    lines += ["", "## Client sources no suite compiles", "", "| Source | Source lines |", "|---|---:|"]
    lines += ["| %s | %d |" % u for u in sorted(unmeasured, key=lambda u: -u[1])]
    open(os.path.join(d, "coverage.md"), "w").write("\n".join(lines) + "\n")
    return tot


# ---------------------------------------------------------------- inputs

def prepare_cars(work, data):
    """export_cars.py's 37 car models (and the 176 damage models, "dm4ds" beside them)."""
    base = os.path.join(work, "inputs")
    cars, dms = os.path.join(base, "cars4ds"), os.path.join(base, "dm4ds")
    stamp = os.path.join(base, "cars.done")
    if not os.path.exists(stamp):
        for d in (cars, dms):
            shutil.rmtree(d, ignore_errors=True)
        exporter = os.path.join(HERE, "vehicle_setup", "export_cars.py")
        models = os.path.join(data, "MODELS")
        for args in ([models, cars], [models, dms, "--damage"]):
            r = subprocess.run([sys.executable, exporter, *args], capture_output=True, text=True)
            if r.returncode:
                raise RuntimeError("export_cars.py %s failed:\n%s" % (" ".join(args), r.stdout + r.stderr))
        open(stamp, "w").write(datetime.datetime.now().isoformat())
    return cars


def prepare_carbins(work):
    """The shipped missions' cars' parameter blocks (carparams.py's decoded blobs) for vh_diff.exe, apart from the
    vehicle_params suite's own (which it makes again each run)."""
    bins = os.path.join(work, "inputs", "vhbins")
    stamp = os.path.join(work, "inputs", "vhbins.done")
    if not os.path.exists(stamp):
        shutil.rmtree(bins, ignore_errors=True)
        r = subprocess.run([sys.executable, os.path.join(HERE, "vehicle_params", "carparams.py"), bins],
                           capture_output=True, text=True, cwd=os.path.join(HERE, "vehicle_params"))
        if r.returncode:
            raise RuntimeError("carparams.py failed: " + r.stdout + r.stderr)
        open(stamp, "w").write(datetime.datetime.now().isoformat())
    return bins


def prepare_missions(work, data):
    """The world build's mission list: every mission with a Vertanim.bin, and AFRICA2 without one."""
    d = os.path.join(work, "inputs", "missions")
    os.makedirs(d, exist_ok=True)
    names = sorted({os.path.basename(os.path.dirname(p)) for p in glob.glob(os.path.join(data, "MISSIONS", "*", "*"))
                    if os.path.basename(p).lower() == "vertanim.bin"} | {"AFRICA2"})
    for f in glob.glob(os.path.join(d, "*.txt")):
        os.remove(f)
    for n in names:
        open(os.path.join(d, n + ".txt"), "w", newline="\n").write("mission %s\n" % n)
    return d


# ---------------------------------------------------------------- suites

def judge_summary(text, pattern, runs=1):
    """Every summary line must report 0 failures, and there must be `runs` of them."""
    found = [(int(a), int(b)) for a, b in re.findall(pattern, text, re.M)] if pattern.count("(") == 2 else \
        [(None, int(b)) for b in re.findall(pattern, text, re.M)]
    counts = dict(summaries=len(found), checks=sum(a or 0 for a, _ in found), failures=sum(b for _, b in found))
    if len(found) < runs:
        return None, counts
    return counts["failures"] == 0, counts


def run_selfrun(s, ctx, log):
    code, text = run_bounded(bat_cmd(bat_for(s, ctx)), log, cwd=os.path.dirname(expand(s["bat"])), timeout=s["timeout"],
                             env=cov_env(ctx, "run"))
    if not os.path.exists(expand(s["exe"])):
        return "build-failed", {}, code
    if code == "timeout":
        return "timeout", {}, code
    ok, counts = judge_summary(text, s["summary"], s.get("runs", 1))
    if ok is None:
        return "crashed", counts, code
    return ("pass" if ok and code == 0 else "fail"), counts, code


def build(s, log, ctx=None):
    code, _ = run_bounded(bat_cmd(bat_for(s, ctx)), log, cwd=os.path.dirname(expand(s["bat"])), timeout=1800)
    return code, os.path.exists(expand(s["exe"]))


def run_inputs(s, ctx, log):
    code, built = build(s, log, ctx)
    if not built:
        return "build-failed", {}, code
    exe = expand(s["exe"])
    inputs = sorted(glob.glob(os.path.join(ctx[s["inputs"]], "*.txt")))
    if s["once"]:
        inputs = inputs[:1]
    jobs = 1 if s["once"] else min(ctx["jobs"], len(inputs))
    chunks = [inputs[i::jobs] for i in range(jobs)]
    stem = os.path.splitext(log)[0]

    def one(k):
        # Each chunk in its own folder: tests write scratch files to the current folder (mpdesc_test.txt).
        cwd = "%s.cwd%02d" % (stem, k)
        shutil.rmtree(cwd, ignore_errors=True)
        os.makedirs(cwd)
        result = run_bounded([exe, *chunks[k]], "%s.out%02d.txt" % (stem, k), cwd=cwd, timeout=s["timeout"],
                             env=cov_env(ctx, "c%02d" % k))
        shutil.rmtree(cwd, ignore_errors=True)
        return (k, *result)

    with concurrent.futures.ThreadPoolExecutor(jobs) as ex:
        results = sorted(ex.map(one, range(jobs)))
    merged = stem + ".out.txt"
    with open(merged, "w", encoding="latin-1", newline="") as f:
        for _, _, text in results:
            f.write(text)
    for k in range(jobs):
        os.remove("%s.out%02d.txt" % (stem, k))
    codes = [c for _, c, _ in results]
    counts = dict(inputs=len(inputs), chunks=jobs, checkers={})
    if "timeout" in codes:
        return "timeout", counts, codes
    status = "pass" if all(c == 0 for c in codes) else "crashed"
    with open(log, "a", encoding="latin-1") as lf:
        for c in s["checks"]:
            r = subprocess.run([sys.executable, expand(c), ctx[s["inputs"]], merged], capture_output=True, text=True,
                               cwd=os.path.dirname(expand(c)))
            lf.write("\n==== %s\n%s%s" % (c, r.stdout[-20000:], r.stderr[-5000:]))
            m = re.search(r"(\d+) models, (\d+) with differences", r.stdout)
            name = os.path.basename(c)
            if not m:
                counts["checkers"][name] = "unreadable"
                status = "fail" if status == "pass" else status
                continue
            n, bad = int(m.group(1)), int(m.group(2))
            counts["checkers"][name] = "%d of %d differ" % (bad, n)
            if bad or n != len(inputs):
                status = "fail" if status == "pass" else status
    return status, counts, codes


def run_plain(s, ctx, log):
    code, built = build(s, log, ctx)
    if not built:
        return "build-failed", {}, code
    exe = expand(s["exe"])
    code, text = run_bounded([exe, *s["args"]], log + ".run.txt", cwd=os.path.dirname(exe), timeout=s["timeout"],
                             env=cov_env(ctx, "run"))
    if code == "timeout":
        return "timeout", {}, code
    ok, counts = judge_summary(text, s["summary"])
    if ok is None:
        return "crashed", counts, code
    return ("pass" if ok and code == 0 else "fail"), counts, code


def run_car_tables(s, ctx, log):
    code, built = build(s, log, ctx)
    if not built:
        return "build-failed", {}, code
    exe = expand(s["exe"])
    scratch = os.path.join(ctx["work"], "car_tables_scratch")
    shutil.rmtree(scratch, ignore_errors=True)
    os.makedirs(scratch)
    out = log + ".run.txt"
    code, _ = run_bounded([exe, ctx["data"], scratch], out, cwd=os.path.dirname(exe), timeout=s["timeout"],
                          env=cov_env(ctx, "run"))
    if code == "timeout":
        return "timeout", {}, code
    r = subprocess.run([sys.executable, os.path.join(HERE, "car_tables", "check.py"), ctx["data"], out],
                       capture_output=True, text=True)
    with open(log, "a") as lf:
        lf.write("\n==== check.py\n" + r.stdout[-20000:] + r.stderr[-5000:])
    m = re.search(r"(\d+) lines, (\d+) differences", r.stdout)
    if not m:
        return "fail", {"checker": "unreadable"}, code
    counts = dict(lines=int(m.group(1)), differences=int(m.group(2)))
    return ("pass" if code == 0 and counts["differences"] == 0 else "fail"), counts, code


def run_vehicle_params(s, ctx, log):
    code, built = build(s, log, ctx)
    if not built or not all(os.path.exists(expand(e)) for e in s["also_built"]):
        return "build-failed", {}, code
    base = os.path.join(ctx["work"], "inputs")
    bins, props = os.path.join(base, "carbins"), os.path.join(base, "carprops")
    for d in (bins, props):
        shutil.rmtree(d, ignore_errors=True)
    env = dict(os.environ)
    r = subprocess.run([sys.executable, os.path.join(HERE, "vehicle_params", "carparams.py"), bins, props],
                       capture_output=True, text=True, cwd=os.path.join(HERE, "vehicle_params"), env=env)
    with open(log, "a") as lf:
        lf.write("\n==== carparams.py\n" + r.stdout[-20000:] + r.stderr[-5000:])
    if r.returncode or not os.path.isdir(props):
        return "fail", {"carparams.py": "failed"}, r.returncode
    exe = expand(s["exe"])
    code, text = run_bounded([exe, props, os.path.join(HERE, "vehicle_params", "params_map.txt")], log + ".run.txt",
                             cwd=os.path.dirname(exe), timeout=s["timeout"], env=cov_env(ctx, "run"))
    if code == "timeout":
        return "timeout", {}, code
    m = re.search(r"cars (\d+): repacked identical (\d+), read\+write identical (\d+), read\(write\(read\)\) same (\d+)",
                  text)
    if not m:
        return "crashed", {}, code
    cars, *same = map(int, m.groups())
    counts = dict(cars=cars, repacked=same[0], read_write=same[1], reread=same[2])
    return ("pass" if code == 0 and cars and all(x == cars for x in same) else "fail"), counts, code


def run_mp_setup(s, ctx, log):
    code, built = build(s, log, ctx)
    if not built:
        return "build-failed", {}, code
    exe = expand(s["exe"])
    code, text = run_bounded([sys.executable, os.path.join(HERE, "mp_setup", "run_tests.py"), exe, ctx["mp_data"]],
                             log + ".run.txt", cwd=os.path.join(HERE, "mp_setup"), timeout=s["timeout"],
                             env=cov_env(ctx, "run"))
    if code == "timeout":
        return "timeout", {}, code
    return ("pass" if code == 0 else "fail"), {}, code


RUNNERS = dict(selfrun=run_selfrun, inputs=run_inputs, run=run_plain, car_tables=run_car_tables,
               vehicle_params=run_vehicle_params, mp_setup=run_mp_setup)


# ---------------------------------------------------------------- main

def identity(ctx):
    def out(cmd, **kw):
        try:
            return subprocess.run(cmd, capture_output=True, text=True, **kw).stdout.strip()
        except OSError:
            return None

    gxx = out([MINGW, "--version"]) if os.path.exists(MINGW) else None
    if POSIX:
        u = os.uname()
        gxx = "%s (%s %s %s)" % ((gxx or "none").splitlines()[0], u.sysname, u.release, u.machine)
    return dict(
        date=datetime.datetime.now().isoformat(timespec="seconds"),
        revision=out(["git", "rev-parse", "HEAD"], cwd=ROOT),
        uncommitted=[l for l in (out(["git", "status", "--porcelain"], cwd=ROOT) or "").splitlines() if l],
        python=sys.version.split()[0],
        mingw=gxx.splitlines()[0] if gxx else None,
        msvc=VCVARS if os.path.exists(VCVARS) else None,
        data=ctx["data"], mp_data=ctx["mp_data"], jobs=ctx["jobs"])


def missing(s, ctx):
    have = dict(mingw=os.path.exists(MINGW), msvc=not POSIX and os.path.exists(VCVARS),
                data=os.path.isdir(os.path.join(ctx["data"], "MISSIONS")),
                mp_data=bool(ctx["mp_data"]) and os.path.isdir(ctx["mp_data"] or ""),
                cars=CARS in ctx, missions=MISSIONS in ctx, carbins=CARBINS in ctx, equipment_save=os.path.isfile(EQUIPMENT_SAVE), items_sav=os.path.isfile(ITEMS_SAV),
                original_exe=not POSIX and os.path.isfile(ORIGINAL_EXE))
    lost = [n for n in s["needs"] if not have.get(n, False)]
    if POSIX:
        lost = [n + " (Windows only)" if n in ("original_exe", "msvc") else n for n in lost]
    elif s.get("hardcoded_data") and os.path.normcase(os.path.normpath(ctx["data"])) != os.path.normcase(r"H:\HD2_Unpacked"):
        lost.append("data at H:\\HD2_Unpacked (hard-coded in %s)" % s["bat"])
    return lost


def write_report(ctx, ident, results):
    with open(os.path.join(ctx["work"], "report.json"), "w") as f:
        json.dump(dict(identity=ident, suites=results), f, indent=1)
    by = {}
    for r in results:
        by[r["status"]] = by.get(r["status"], 0) + 1
    lines = ["# Harness baseline", "",
             "- Revision: `%s`%s" % (ident["revision"],
                                     " plus %d uncommitted changes" % len(ident["uncommitted"]) if ident["uncommitted"] else ""),
             "- Date: %s; %s: %s; MSVC: %s" % (ident["date"], "g++" if POSIX else "MinGW", ident["mingw"],
                                               "yes" if ident["msvc"] else "no"),
             "- Game data: %s; mp_setup data: %s" % (ident["data"], ident["mp_data"] or "none"),
             "- Totals: " + ", ".join("%s %d" % kv for kv in sorted(by.items())), "",
             "| Suite | Status | Result | Seconds | Note |", "|---|---|---|---:|---|"]
    for r in results:
        c = r.get("counts") or {}
        if "checkers" in c:
            res = "%d inputs; " % c["inputs"] + "; ".join("%s %s" % kv for kv in c["checkers"].items())
        else:
            res = ", ".join("%s %s" % kv for kv in c.items())
        note = "; ".join(x for x in (r.get("missing"), r.get("note"), r.get("error")) if x)
        lines.append("| %s | %s | %s | %.0f | %s |" % (r["name"], r["status"], res, r.get("seconds", 0), note))
    open(os.path.join(ctx["work"], "report.md"), "w").write("\n".join(lines) + "\n")


def main():
    p = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    p.add_argument("names", nargs="*")
    p.add_argument("--work", default=os.path.join(TEMP, "hd2_suites"))
    p.add_argument("--data", default=DEFAULT_DATA)
    p.add_argument("--mp-data")
    p.add_argument("--jobs", type=int, default=12)
    p.add_argument("--list", action="store_true")
    p.add_argument("--coverage", action="store_true")
    p.add_argument("--portable", action="store_true", help="only the suites that need neither the original "
                   "executable nor MSVC (those that also run natively on Linux, macOS and FreeBSD)")
    a = p.parse_args()
    if POSIX:
        a.data = os.path.abspath(os.path.expanduser(a.data))
        os.environ["HD2_UNPACKED"] = a.data     # (posix_bat.py's H:\\HD2_Unpacked; the tests' data folder)

    chosen = [s for s in SUITES if not a.names or any(fnmatch.fnmatch(s["name"], n) for n in a.names)]
    if a.portable:
        chosen = [s for s in chosen if not {"original_exe", "msvc"} & set(s["needs"])]
    if a.list:
        for s in chosen:
            print("%-22s %-14s %-40s needs %s" % (s["name"], s["kind"], s["bat"], ", ".join(s["needs"])))
        return 0
    if not chosen:
        sys.exit("no suite matches %s" % a.names)

    os.makedirs(os.path.join(a.work, "logs"), exist_ok=True)
    ctx = dict(work=a.work, data=a.data, mp_data=a.mp_data, jobs=a.jobs)
    ident = identity(ctx)
    if os.path.isdir(os.path.join(a.data, "MISSIONS")):
        # (Each set apart: one that cannot be made is reported by its own suites, not by the others'.)
        def make(name, fn, *args):
            if any(name in s["needs"] for s in chosen):
                try:
                    ctx[name] = fn(*args)
                except Exception as e:
                    print("input preparation failed (%s): %s" % (name, e))
        make(CARS, prepare_cars, a.work, a.data)
        if CARS in ctx:
            os.environ["HD2_SW_CARS"] = ctx[CARS]      # (sw_diff.exe's real rigs)
            os.environ["HD2_VH_CARS"] = ctx[CARS]      # (vh_diff.exe's)
        make(CARBINS, prepare_carbins, a.work)
        if CARBINS in ctx:
            os.environ["HD2_VH_PARAMS"] = ctx[CARBINS]
        make(MISSIONS, prepare_missions, a.work, a.data)
    results = []
    per_suite, merged = {}, {}
    if a.coverage:
        shutil.rmtree(os.path.join(a.work, "coverage"), ignore_errors=True)
        os.makedirs(os.path.join(a.work, "coverage"))
    for s in chosen:
        r = dict(name=s["name"], bat=s["bat"], note=s.get("note"))
        lost = missing(s, ctx)
        if lost:
            r.update(status="missing-prerequisite", missing="missing: " + ", ".join(lost))
        else:
            for stale in [s["exe"], *s.get("also_built", []), *( [s["tree_copy"]] if s.get("tree_copy") else [])]:
                if os.path.exists(expand(stale)):
                    os.remove(expand(stale))
            log = os.path.join(a.work, "logs", s["name"] + ".log")
            start = time.time()
            if a.coverage and covered(s):
                d = os.path.join(a.work, "coverage", s["name"])
                ctx["cov"] = dict(dir=d, notes=os.path.join(d, "notes"))
                os.makedirs(ctx["cov"]["notes"])
            # (Tracked files a suite rewrites: put back afterwards.)
            kept = {f: open(expand(f), "rb").read() for f in s.get("restores", []) if os.path.exists(expand(f))}
            try:
                status, counts, code = RUNNERS[s["kind"]](s, ctx, log)
            except Exception as e:
                status, counts, code = "crashed", {}, None
                r["error"] = "runner: %r" % e
            for f, data in kept.items():
                open(expand(f), "wb").write(data)
            if ctx.get("cov"):
                if ctx["cov"].get("bat") and os.path.exists(ctx["cov"]["bat"]):
                    os.remove(ctx["cov"]["bat"])
                try:
                    part = gather_coverage(s, ctx)
                    per_suite[s["name"]] = part
                    merge_coverage(merged, part)
                    c = [sum(x) for x in zip(*(coverage_counts(v) for v in part.values()))] or [0] * 6
                    r["coverage"] = "lines %d/%d, functions %d/%d, branches %d/%d" % tuple(c)
                except Exception as e:
                    r["coverage"] = "gcov failed: %r" % e
                ctx["cov"] = None
            r.update(status=status, counts=counts, exit=code, seconds=time.time() - start, log=log)
            if os.path.exists(expand(s["exe"])):
                r["exe_sha256"] = sha256(expand(s["exe"]))
        results.append(r)
        print("%-22s %-20s %s%s" % (r["name"], r["status"], json.dumps(r.get("counts") or r.get("missing") or ""),
                                    ("  [%s]" % r["coverage"]) if r.get("coverage") else ""), flush=True)
        write_report(ctx, ident, results)
    if a.coverage:
        tot = write_coverage(ctx, ident, per_suite, merged)
        print("coverage: lines %d/%d, functions %d/%d, branch outcomes %d/%d over %d production files" % (
            *tot, len(merged)))
        print("coverage report:", os.path.join(a.work, "coverage", "coverage.md"))
    print("report:", os.path.join(a.work, "report.md"))
    return 0 if all(r["status"] == "pass" for r in results) else 1


if __name__ == "__main__":
    sys.exit(main())
