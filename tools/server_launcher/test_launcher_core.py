"""Tests of launcher_core: python -m unittest discover -s tools/server_launcher

With HD2_GAME_DIR set to an installed game's folder, the game's own Default.cfg, mpmaplist.txt and
ServerLauncher.dat are read too.
"""
import os
import socket
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import launcher_core as core  # noqa: E402

# ServerConfigs/Default.cfg as the original launcher wrote it (an occupation's defaults).
ORIGINAL_DEFAULT_CFG = """sessionname "H&D 2 SERVER"
style occupation
maxclients 32
pointlimit 0
roundlimit 30
roundcount 3
allowrespawn 1
respawntime 30
spawnprotection 5
friendlyfire 1
inversedamage 100
warmup 10
autoteambalance 1
3rdpersonview 0
fallingdmg 1
domain internet
port 11001
allowvehicles 1
maxping 0
maxfreq 0
maxinactivity 0
voicechat none
autorestart 0
coopdifficulty 3
cooplives -1
allowcrosshair 1
teamlives 1
dedicated 1
server
"""

GAME_DIR = os.environ.get("HD2_GAME_DIR")


class ConfigFormat(unittest.TestCase):
    def test_default_matches_original(self):
        self.assertEqual(core.format_config(core.default_config(core.OCCUPATION)), ORIGINAL_DEFAULT_CFG)

    def test_round_trip(self):
        config, unknown = core.parse_config(ORIGINAL_DEFAULT_CFG)
        self.assertEqual(unknown, [])
        self.assertEqual(core.format_config(config), ORIGINAL_DEFAULT_CFG)

    def test_full_config(self):
        c = core.default_config(core.DEATHMATCH)
        c.maps = ["Africa1", "Poland"]
        c.domain = core.LAN
        c.password, c.adminlogin, c.adminpass = "pw", "admin", "secret"
        c.voicechat = core.VOICE_CODECS.index("gsm")
        text = core.format_config(c)
        lines = text.splitlines()
        self.assertEqual(lines[:4], ['sessionname "H&D 2 SERVER"', "style deathmatch", "mapname Africa1",
                                     "mapname Poland"])
        self.assertNotIn("port 11001", lines)           # a LAN server's port is not written
        self.assertIn('password "pw"', lines)
        self.assertIn('adminlogin "admin"', lines)
        self.assertIn('adminpass "secret"', lines)
        self.assertIn("voicechat gsm", lines)
        self.assertEqual(lines[-2:], ["dedicated 1", "server"])
        back, _ = core.parse_config(text)
        self.assertEqual(back, c)

    def test_reader_details(self):
        c, unknown = core.parse_config(
            '; a comment\n  SessionName "My server"  \nSTYLE Cooperative\nmapname "Brest"\nmaxclients 0x6\n'
            "cooplives -1\nfriendlyfire 5\nspawnonstart 1\nrpctoken \"abc\"\nstyle nonsense\n")
        self.assertEqual(c.sessionname, "My server")
        self.assertEqual(c.style, core.COOPERATIVE)
        self.assertEqual(c.maps, ["Brest"])
        self.assertEqual(c.maxclients, 6)
        self.assertEqual(c.cooplives, -1)
        self.assertTrue(c.friendlyfire)
        self.assertEqual(unknown, ["spawnonstart", "rpctoken"])
        # The port's keywords kept, before `dedicated` / `server`.
        lines = core.format_config(c).splitlines()
        self.assertEqual(lines[-4:], ["spawnonstart 1", 'rpctoken "abc"', "dedicated 1", "server"])

    def test_scan_int(self):
        self.assertEqual(core.scan_int("010"), 8)
        self.assertEqual(core.scan_int(" -5 x"), -5)
        self.assertEqual(core.scan_int("0x1F"), 31)
        self.assertIsNone(core.scan_int("abc"))

    def test_style_defaults(self):
        obj, occ, dm, coop = (core.default_config(s) for s in range(4))
        self.assertEqual((obj.roundlimit, obj.respawntime, obj.allowrespawn), (5, 0, False))
        self.assertEqual((dm.pointlimit, dm.friendlyfire, dm.autoteambalance), (20, False, False))
        self.assertEqual((coop.maxclients, coop.cooplives, coop.autoteambalance), (6, 30, False))
        self.assertEqual((occ.roundlimit, occ.respawntime), (30, 30))

    def test_files(self):
        with tempfile.TemporaryDirectory() as d:
            self.assertEqual(core.list_configs(d), [])
            core.ensure_default_config(d)
            self.assertEqual(core.list_configs(d), ["Default.cfg"])
            config, _ = core.read_config(core.config_path(d, "Default.cfg"))
            self.assertEqual(config, core.default_config())
            self.assertEqual(core.config_file_name(" New "), "New.cfg")


class MapList(unittest.TestCase):
    SAMPLE = """<MAP_LIST>
      <!-- <MAP name="Commented" dir="x"> -->
      <GAMESTYLE  type="deathmatch">
        <MAP  name="Africa1"  dir="Africa1_mp">
          <ALLOWEDITEMS  version="0.1"><ITEM  item_id="0"  item_num="1"  ammo_num="10"/></ALLOWEDITEMS>
        </MAP>
      </GAMESTYLE>
      <GAMESTYLE  type="teamplay"><MAP name="Africa2" dir="a2" mode="FRONTLINE"></MAP></GAMESTYLE>
      <GAMESTYLE  type="hd2multiplayer"><MAP name="Czech1" dir="c1"/></GAMESTYLE>
      <GAMESTYLE  type="cooperative"><MAP name="Brest" dir="Co_Brest" desc="17820"></MAP></GAMESTYLE>
    </MAP_LIST>"""

    def test_parse(self):
        maps = core.parse_maplist(self.SAMPLE)
        self.assertEqual(maps, {core.DEATHMATCH: ["Africa1"], core.OCCUPATION: ["Africa2"],
                                core.OBJECTIVES: ["Czech1"], core.COOPERATIVE: ["Brest"]})

    def test_errors(self):
        with self.assertRaises(core.MapListError):
            core.parse_maplist("<GAMESTYLE type='deathmatch'>")
        with self.assertRaises(core.MapListError):
            core.parse_maplist('<MAP_LIST><GAMESTYLE type="nonsense"></GAMESTYLE></MAP_LIST>')
        with self.assertRaises(core.MapListError):
            core.parse_maplist('<MAP_LIST><GAMESTYLE type="deathmatch"><MAP name="A"></MAP></GAMESTYLE></MAP_LIST>')

    def test_fallback(self):
        with tempfile.TemporaryDirectory() as d:
            maps, problem = core.load_maplist(d)
            self.assertIsNotNone(problem)
            self.assertEqual(maps[core.COOPERATIVE], core.DEFAULT_MAPS[core.COOPERATIVE])


class Checks(unittest.TestCase):
    def setUp(self):
        self.texts = core.Texts()
        self.maplist = {s: list(v) for s, v in core.DEFAULT_MAPS.items()}

    def test_check_config(self):
        c = core.default_config(core.DEATHMATCH)
        self.assertIn("No play maps", core.check_config(c, self.maplist, self.texts).text)
        c.maps = ["Africa2"]
        self.assertEqual(core.check_config(c, self.maplist, self.texts).text,
                         "Map 'Africa2' is not aviable for game style 'deathmatch'.")
        c.maps = ["africa1"]
        self.assertIsNone(core.check_config(c, self.maplist, self.texts))
        c.port = 1999
        self.assertEqual(core.check_config(c, self.maplist, self.texts).text,
                         "Port number allowed only in range <2000, 65531>.")
        c.domain = core.LAN
        self.assertIsNone(core.check_config(c, self.maplist, self.texts))
        c.sessionname = ""
        self.assertEqual(core.check_config(c, self.maplist, self.texts).text, "No session name.")

    def test_original_server(self):
        c = core.default_config(core.COOPERATIVE)
        self.assertEqual([p.text for p in core.check_original_server(c, self.texts)],
                         ["Coop mode is not supported by original server."])
        c = core.default_config(core.OCCUPATION)
        c.maps = ["Normandy2B", "Normandy4", "Alps3"]
        self.assertEqual([p.text for p in core.check_original_server(c, self.texts)], [
            "Map 'Alps3' is not supported by original server for current game style.",
            "Map 'Normandy4' is not supported by original server for current game style."])

    def test_busy_port(self):
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.bind(("", 0))
        port = s.getsockname()[1]
        try:
            self.assertEqual(core.busy_port(port, 1), port)
        finally:
            s.close()

    def test_session_running(self):
        name = "hd2 launcher test %d" % os.getpid()
        self.assertFalse(core.session_running(name))
        if core.IS_WINDOWS:
            import ctypes
            kernel32 = ctypes.WinDLL("kernel32")
            kernel32.CreateMutexA.restype = ctypes.c_void_p
            handle = kernel32.CreateMutexA(None, False, name.encode())
            try:
                self.assertTrue(core.session_running(name))
            finally:
                kernel32.CloseHandle(ctypes.c_void_p(handle))
        else:
            import fcntl
            fd = os.open(core.lock_path(name), os.O_RDWR | os.O_CREAT, 0o600)
            fcntl.flock(fd, fcntl.LOCK_EX)
            try:
                self.assertTrue(core.session_running(name))
            finally:
                os.close(fd)
                os.remove(core.lock_path(name))
        self.assertFalse(core.session_running(name))


class Launch(unittest.TestCase):
    def test_plan(self):
        with tempfile.TemporaryDirectory() as d:
            port = core.KIND_BY_KEY["port"]
            exe = os.path.join(d, port.names[0])
            plan = core.plan_launch(d, exe, "My Config.cfg", port, terminal=False)
            if core.IS_WINDOWS:
                self.assertEqual(plan.args, '"%s" -cmd -exec %s' % (
                    exe, os.path.join(os.path.abspath(d), "ServerConfigs", "My Config.cfg")))
            else:
                self.assertEqual(plan.args, [exe, "-cmd", "-exec", "ServerConfigs/My", "Config.cfg"])
                hd2 = core.KIND_BY_KEY["hd2"]
                plan = core.plan_launch(d, os.path.join(d, "HD2DS.exe"), "a.cfg", hd2, wine="wine")
                self.assertEqual(plan.args[0], "wine")
                self.assertEqual(plan.args[-3:], ["-cmd", "-exec", "ServerConfigs\\a.cfg"])

    def test_texts(self):
        self.assertEqual(core.c_format("Version %i.%.2i", 1, 0), "Version 1.00")
        texts = core.parse_texts('; c\n1001 "Error"\n1067 "Reason: \'%s\' or \'%s\'.";\n')
        self.assertEqual(texts, {1001: "Error", 1067: "Reason: '%s' or '%s'."})


@unittest.skipUnless(GAME_DIR, "HD2_GAME_DIR not set")
class GameFolder(unittest.TestCase):
    def test_game_files(self):
        texts = core.Texts(os.path.join(GAME_DIR, core.LOCALIZATION_FILE))
        self.assertIsNone(texts.error)
        self.assertEqual(texts(2009), "Start Server")
        maps, problem = core.load_maplist(GAME_DIR)
        self.assertIsNone(problem)
        self.assertIn("Brest", maps[core.COOPERATIVE])
        path = core.config_path(GAME_DIR, core.DEFAULT_CONFIG)
        if os.path.exists(path):
            config, unknown = core.read_config(path)
            self.assertEqual(unknown, [])
            with open(path, "r", encoding=core.ANSI_ENCODING) as f:
                self.assertEqual(core.format_config(config), f.read())


if __name__ == "__main__":
    unittest.main()
