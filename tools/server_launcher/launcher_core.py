"""The server launcher's model: everything ServerLauncher.exe does that is not a window.

Reconstructed from the game's ServerLauncher.exe (241,664 bytes, 13 October 2004, image base 0x00400000); the
original's addresses are given as (SL 0x...). The window is server_launcher.py.

- A configuration is a file of console commands, <game>/ServerConfigs/*.cfg, written in a fixed order and ended by
  `server`, which the dedicated server runs with `-cmd -exec <file>`.
- The maps of each game style come from <game>/mpmaplist.txt, or from the launcher's own lists when it cannot be read.
- The servers: HD2DS.exe (HD2 original), HD2DS_SabreSquadron.exe (the Sabre Squadron datadisk) and the port's
  dedicated server (HD2DS_Port.exe; hd2ds_sabresquadron or HD2DS_Port off Windows). Off Windows the two original
  servers run under Wine.
"""
from __future__ import annotations

import dataclasses
import os
import re
import shlex
import shutil
import socket
import subprocess
from typing import Callable

IS_WINDOWS = os.name == "nt"

# ---------------------------------------------------------------------------------------------------------- tables

# The game styles in the launcher's order: its style index, the `style` keyword's table (0x00429298).
STYLES = ("objectives", "occupation", "deathmatch", "cooperative")
OBJECTIVES, OCCUPATION, DEATHMATCH, COOPERATIVE = range(4)
# mpmaplist.txt's GAMESTYLE type of each style (SL 0x004042d0).
MAPLIST_TYPES = ("hd2multiplayer", "teamplay", "deathmatch", "cooperative")
# `domain` (0x004292a8), by the config's domain index.
DOMAINS = ("internet", "local")
INTERNET, LAN = range(2)
# `voicechat` (0x004292b0), the Advanced tab's codecs in this order.
VOICE_CODECS = ("none", "vr12", "sc03", "sc06", "truespeech", "gsm", "adpcm", "pcm")

# Each style's maps when mpmaplist.txt cannot be read (SL 0x00403cd0, the tables at 0x004290a8).
DEFAULT_MAPS = {
    DEATHMATCH: ["Africa1", "Africa3", "Africa5", "Arctic1", "Arctic2", "Burgundy3", "Burma1", "Czech3", "Libye1",
                 "Normandy", "Poland"],
    OCCUPATION: ["Africa2", "Africa5", "Alps1", "Alps3", "Arctic4", "Ardens2", "Burma1", "Czech2", "Czech4", "Czech5",
                 "Czech6", "Normandy2", "Normandy2B", "Normandy3", "Normandy4"],
    OBJECTIVES: ["Africa1", "Africa3", "Africa4", "Alps3", "Arctic1", "Arctic3", "Ardens1", "Burma1", "Burma2",
                 "Czech1", "Czech2", "Czech3"],
    COOPERATIVE: ["Burgundy2", "Burgundy3", "Libya1", "Libya3", "Sicily2"],
}
# The maps HD2DS.exe (the original game's server) has, by style; it has no cooperative mode (SL 0x00404010).
ORIGINAL_SERVER_MAPS = {
    DEATHMATCH: ["Africa1", "Africa3", "Africa5", "Arctic1", "Arctic2", "Burma1", "Czech3", "Normandy"],
    OCCUPATION: ["Africa2", "Africa5", "Alps1", "Arctic4", "Burma1", "Czech2", "Czech4", "Czech5", "Czech6",
                 "Normandy2", "Normandy2b", "Normandy3"],
    OBJECTIVES: ["Africa1", "Africa3", "Africa4", "Arctic1", "Arctic3", "Burma1", "Burma2", "Czech1", "Czech2",
                 "Czech3"],
    COOPERATIVE: [],
}

# The sliders' ranges (SL 0x00406430, the table at 0x004291e8). Max players is 2..6 in cooperative (SL 0x0040a1c0).
RANGES = {
    "maxclients": (2, 32),
    "pointlimit": (0, 200),
    "roundlimit": (0, 180),       # minutes
    "roundcount": (0, 20),
    "warmup": (0, 120),           # seconds
    "respawntime": (0, 600),      # seconds
    "spawnprotection": (0, 30),   # seconds
    "inversedamage": (0, 200),    # percent
    "cooplives": (-1, 99),
}
COOP_MAX_CLIENTS = 6
PORT_RANGE = (2000, 0xFFFB)       # the port base, the three after it its too (message 1057)
PORT_COUNT = 4
# The edit boxes' length limits (SL 0x00409ba0).
TEXT_LIMITS = {"sessionname": 200, "password": 60, "adminlogin": 60, "adminpass": 60, "port": 5, "maxping": 4,
               "maxfreq": 3, "maxinactivity": 5}

CONFIG_DIR = "ServerConfigs"
DEFAULT_CONFIG = "Default.cfg"
MAPLIST_FILE = "mpmaplist.txt"
LOCALIZATION_FILE = "ServerLauncher.dat"
DEFAULT_SESSION_NAME = "H&D 2 SERVER"
DEFAULT_PORT = 11001
VERSION = (1, 0)

# ------------------------------------------------------------------------------------------------- localization

# The texts of ServerLauncher.dat by id, used where the game folder's file has none.
DEFAULT_TEXTS = {
    1001: "Error", 1002: "About", 1003: "Enter configuration name:", 1004: "File exist. Enter new name.",
    1005: "Warning",
    1051: "Reading config failed.", 1052: "No session name.",
    1053: "No play maps selected.", 1054: "Running server on path '%s' failed.", 1055: "Reason: %s",
    1056: "Map '%s' is not aviable for game style '%s'.", 1057: "Port number allowed only in range <%i, %i>.",
    1058: "Invalid config selection.", 1059: "Failed to create directory: %s",
    1060: "Loading maps from maplist failed, using default set.", 1061: "Reason: %s.",
    1062: "Autorestart require unique session name.", 1063: "Server with session name (%s) already running.",
    1064: "Port '%i' is not free, can't be used. (range %i - %i)", 1066: "Cannot run ServerLauncher.",
    1067: "Reason: Failed to find file '%s' or '%s'.",
    1068: "ServerLauncher must reside in same directory as dedicated server executable.",
    1069: "Application will exit.", 1070: "Change style? Settings will be reset to default.",
    1071: "Do you want to delete config?", 1072: "Can not find config file.", 1073: "Failed to delete config file.",
    1086: "Failed to parse '%s'. (%s)", 1087: "MAP_LIST tag not found.", 1088: "Unknown GAMESTYLE type.",
    1089: "MAP out of MAP_LIST tag.", 1090: "MAP name is empty.", 1091: "MAP dir is empty.",
    1093: "Coop mode is not supported by original server.",
    1094: "Map '%s' is not supported by original server for current game style.",
    2000: "Maps", 2001: "General", 2002: "Advanced", 2003: "Coop",
    2006: "New config", 2007: "Delete", 2008: "Duplicate", 2009: "Start Server", 2010: "No limit",
    2011: "Version %i.%.2i", 2012: "Copyright (C) 2004 Illusionsoftworks", 2013: "Session name", 2014: "Game style",
    2015: "Available maps", 2016: "Play maps", 2017: "Domain", 2018: "Internet", 2019: "LAN", 2020: "Max players",
    2021: "Point limit", 2022: "Round time limit", 2023: "Round count", 2024: "Friendly fire",
    2025: "Auto team balance", 2026: "Allow 3rd person view", 2027: "Falling damage", 2028: "Allow respawn",
    2029: "Allow vehicles", 2030: "Respawn time", 2031: "Spawn protection", 2032: "Warmup", 2033: "Inverse damage",
    2034: "Password", 2035: "Port base", 2036: "Max ping", 2037: "Max frequency", 2038: "Max inactivity",
    2039: "Voicechat", 2040: "Autorestart", 2041: "Admin login", 2042: "Admin password", 2043: "Dificulty",
    2044: "Team Respawn", 2045: "Respawn Number", 2046: "Allow Crosshair", 2047: "HD2 Original",
    2048: "HD2 Datadisk",
    2100: "objectives", 2101: "occupation", 2102: "deathmatch", 2103: "cooperative",
    2120: "EASY", 2121: "NORMAL", 2122: "HARD", 2123: "VERY HARD",
    2140: "DON'T USED", 2141: "KODEK - 1.2 Kbps", 2142: "KODEK - 3.2 Kbps", 2143: "KODEK - 6.4 Kbps",
    2144: "KODEK - 8.0 Kbps", 2145: "KODEK - 13.0 Kbps", 2146: "KODEK - 32.0 Kbps", 2147: "KODEK - 64.0 Kbps",
    # The launcher's own texts (no id of ServerLauncher.dat's; a file may still give them).
    9000: "Port server", 9001: "Server", 9002: "Wine command", 9003: "Run the port's server in a terminal",
    9004: "Failed to find the server '%s' in '%s'.", 9005: "Settings", 9006: "Select the game folder",
    9007: "Unknown keywords kept: %s", 9008: "Started: %s", 9009: "Game folder", 9010: "Browse...",
    9011: "Server executable (empty: found in the game folder)", 9012: "Shared lives", 9013: "Number of Lives",
    9014: "Difficulty", 9015: "Up", 9016: "Down", 9017: "Server ended with code %i: %s", 9018: "Settings...",
    9019: "Python/tkinter re-implementation of the HD2 Server Launcher, for the original and ported servers.",
}


class Texts:
    """The launcher's texts: ServerLauncher.dat (`<id> "<text>"` lines, `;` comments, UTF-16) over the defaults."""

    def __init__(self, path: str | None = None):
        self.texts = dict(DEFAULT_TEXTS)
        self.error = None
        if path and os.path.isfile(path):
            try:
                self.texts.update(parse_texts(read_text_file(path)))
            except (OSError, ValueError) as e:
                self.error = str(e)

    def __call__(self, text_id: int, *args) -> str:
        text = self.texts.get(text_id, "<undefined text>")
        if not args:
            return text
        try:
            return c_format(text, *args)
        except (IndexError, TypeError, ValueError):
            return text + " " + " ".join(str(a) for a in args)


def read_text_file(path: str) -> str:
    """A text file read as the original read its localization: UTF-16 with a BOM, else the ANSI code page."""
    with open(path, "rb") as f:
        data = f.read()
    if data[:2] in (b"\xff\xfe", b"\xfe\xff"):
        return data.decode("utf-16")
    if data[:3] == b"\xef\xbb\xbf":
        return data[3:].decode("utf-8")
    return data.decode(ANSI_ENCODING, errors="replace")


def parse_texts(content: str) -> dict[int, str]:
    """ServerLauncher.dat's lines: an id, then the text between its first and last quote."""
    texts: dict[int, str] = {}
    for line in content.splitlines():
        line = line.strip()
        if not line or line.startswith(";"):
            continue
        m = re.match(r"(\d+)\s*(.*)$", line)
        if not m:
            raise ValueError("Invalid line: '%s'. Reason: Failed read text id" % line)
        rest = m.group(2)
        first, last = rest.find('"'), rest.rfind('"')
        if first < 0 or last <= first:
            raise ValueError("Invalid line: '%s'. Reason: Failed find enclosing quotes." % line)
        texts[int(m.group(1))] = rest[first + 1:last]
    return texts


def c_format(fmt: str, *args) -> str:
    """printf's %i, %d, %s and %.2i, as the texts use them."""
    out, pos, n = [], 0, 0
    for m in re.finditer(r"%(\.\d+)?([isd%])", fmt):
        out.append(fmt[pos:m.start()])
        pos = m.end()
        if m.group(2) == "%":
            out.append("%")
            continue
        value = args[n]
        n += 1
        if m.group(2) == "s":
            out.append(str(value))
        else:
            out.append(str(int(value)).zfill(int(m.group(1)[1:]) if m.group(1) else 0))
    out.append(fmt[pos:])
    return "".join(out)


# ---------------------------------------------------------------------------------------------------- the config

# The game's files are in the ANSI code page; a session name goes to the clients as its bytes.
ANSI_ENCODING = "mbcs" if IS_WINDOWS else "cp1252"


@dataclasses.dataclass
class ServerConfig:
    """A configuration (the launcher's struct at this + 0x48; the keywords' names)."""
    style: int = OCCUPATION
    maxclients: int = 32
    pointlimit: int = 0
    roundlimit: int = 30
    roundcount: int = 3
    warmup: int = 10
    respawntime: int = 30
    spawnprotection: int = 5
    inversedamage: int = 100
    domain: int = INTERNET
    voicechat: int = 0
    port: int = DEFAULT_PORT
    maxping: int = 0
    maxfreq: int = 0
    maxinactivity: int = 0
    fallingdmg: bool = True
    allowvehicles: bool = True
    autorestart: bool = False
    allowrespawn: bool = True
    friendlyfire: bool = True
    autoteambalance: bool = True
    thirdpersonview: bool = False
    allowcrosshair: bool = True
    teamlives: bool = True
    cooplives: int = -1
    coopdifficulty: int = 3
    sessionname: str = DEFAULT_SESSION_NAME
    password: str = ""
    adminlogin: str = ""
    adminpass: str = ""
    maps: list[str] = dataclasses.field(default_factory=list)
    # Lines whose keyword the launcher does not know (the port's spawnonstart, rpctoken, ...): kept as they were read
    # and written back before `dedicated`. (The original showed "Unknown keyword: " and dropped them.)
    extra: list[str] = dataclasses.field(default_factory=list)

    def copy(self) -> "ServerConfig":
        return dataclasses.replace(self, maps=list(self.maps), extra=list(self.extra))


def default_config(style: int = OCCUPATION) -> ServerConfig:
    """A configuration of a style's defaults (SL 0x00411500 with 0x0040cc90 / 0x0040ccf0 / 0x0040cc30 / 0x0040cd50):
    the session "H&D 2 SERVER" on the internet at port 11001, no maps, no passwords, no voice."""
    c = ServerConfig(style=style)
    if style == OBJECTIVES:
        c.roundlimit, c.respawntime, c.allowrespawn = 5, 0, False
    elif style == OCCUPATION:
        c.roundlimit, c.respawntime, c.allowrespawn = 30, 30, True
    elif style == DEATHMATCH:
        c.pointlimit, c.roundlimit, c.respawntime, c.allowrespawn = 20, 0, 5, True
        c.friendlyfire, c.autoteambalance = False, False
    else:
        c.maxclients, c.roundlimit, c.respawntime, c.allowrespawn = COOP_MAX_CLIENTS, 5, 5, True
        c.autoteambalance, c.cooplives = False, 30
    return c


# The keywords and the field each sets (SL 0x00411f50).
_INT_KEYS = {k: k for k in ("maxclients", "pointlimit", "roundlimit", "roundcount", "warmup", "respawntime",
                            "spawnprotection", "inversedamage", "port", "maxping", "maxfreq", "maxinactivity",
                            "coopdifficulty", "cooplives")}
_BOOL_KEYS = {"friendlyfire": "friendlyfire", "autoteambalance": "autoteambalance",
              "3rdpersonview": "thirdpersonview", "fallingdmg": "fallingdmg", "allowvehicles": "allowvehicles",
              "allowrespawn": "allowrespawn", "autorestart": "autorestart", "allowcrosshair": "allowcrosshair",
              "teamlives": "teamlives"}
_STRING_KEYS = ("sessionname", "password", "adminlogin", "adminpass")
_TABLE_KEYS = {"style": STYLES, "domain": DOMAINS, "voicechat": VOICE_CODECS}
_IGNORED_KEYS = ("dedicated", "server")
KNOWN_KEYWORDS = frozenset(_INT_KEYS) | frozenset(_BOOL_KEYS) | frozenset(_STRING_KEYS) | frozenset(_TABLE_KEYS) \
    | frozenset(_IGNORED_KEYS) | {"mapname"}


def scan_int(text: str) -> int | None:
    """sscanf's %i: a sign, then 0x hex, 0 octal or decimal, as a 32-bit int; None when there is no number."""
    m = re.match(r"\s*([+-]?)(0[xX][0-9a-fA-F]+|0[0-7]*|[1-9][0-9]*)", text)
    if not m:
        return None
    digits = m.group(2)
    value = int(digits, 16) if digits[:2].lower() == "0x" else int(digits, 8) if digits[0] == "0" else int(digits)
    value = (-value if m.group(1) == "-" else value) & 0xFFFFFFFF
    return value - (1 << 32) if value & 0x80000000 else value


def unquote(text: str) -> str:
    """A value between its first and last quote (SL 0x00410ef0); one without quotes as it is."""
    text = text.strip()
    first, last = text.find('"'), text.rfind('"')
    return text[first + 1:last] if first >= 0 and last > first else text


def apply_keyword(config: ServerConfig, keyword: str, value: str) -> bool:
    """One line of a config (SL 0x00411f50); keywords compare without case. False for a value that cannot be read,
    which leaves the setting as it was, and for a keyword the launcher does not know."""
    key = keyword.lower()
    if key in _INT_KEYS or key in _BOOL_KEYS:
        number = scan_int(value)
        if number is None:
            return False
        if key in _INT_KEYS:
            setattr(config, _INT_KEYS[key], number)
        else:
            setattr(config, _BOOL_KEYS[key], number != 0)
        return True
    if key in _STRING_KEYS:
        setattr(config, key, unquote(value))
        return True
    if key in _TABLE_KEYS:
        words = value.split()
        word = words[0].lower() if words else ""
        for index, name in enumerate(_TABLE_KEYS[key]):
            if word == name:
                setattr(config, key, index)
                return True
        return False
    if key == "mapname":
        name = unquote(value)
        if name:
            config.maps.append(name)
        return bool(name)
    return key in _IGNORED_KEYS


def parse_config(content: str) -> tuple[ServerConfig, list[str]]:
    """A config's text (SL 0x00412720): an occupation's defaults, then each line's keyword and value (`;` begins a
    comment line). The configuration and the keywords the launcher does not know, whose lines go to its `extra`."""
    config = default_config(OCCUPATION)
    unknown = []
    for raw in content.splitlines():
        line = raw.strip()
        if not line or line.startswith(";"):
            continue
        keyword = line.split(None, 1)[0][:256]
        value = line[len(keyword):].lstrip()
        if keyword.lower() not in KNOWN_KEYWORDS:
            unknown.append(keyword)
            config.extra.append(line)
        else:
            apply_keyword(config, keyword, value)
    return config, unknown


def read_config(path: str) -> tuple[ServerConfig, list[str]]:
    with open(path, "r", encoding=ANSI_ENCODING, errors="replace") as f:
        return parse_config(f.read())


def format_config(config: ServerConfig) -> str:
    """A config's text in the original's order and form (SL 0x00411600): the session name, password and admin login
    and password quoted, the maps not; the port only for an internet server; the passwords only when set."""
    c = config
    lines = ['sessionname "%s"' % c.sessionname, "style %s" % STYLES[c.style]]
    lines += ["mapname %s" % m for m in c.maps]
    lines += [
        "maxclients %d" % c.maxclients, "pointlimit %d" % c.pointlimit, "roundlimit %d" % c.roundlimit,
        "roundcount %d" % c.roundcount, "allowrespawn %d" % c.allowrespawn, "respawntime %d" % c.respawntime,
        "spawnprotection %d" % c.spawnprotection, "friendlyfire %d" % c.friendlyfire,
        "inversedamage %d" % c.inversedamage, "warmup %d" % c.warmup, "autoteambalance %d" % c.autoteambalance,
        "3rdpersonview %d" % c.thirdpersonview, "fallingdmg %d" % c.fallingdmg, "domain %s" % DOMAINS[c.domain],
    ]
    if c.domain == INTERNET:
        lines.append("port %d" % c.port)
    lines += ["allowvehicles %d" % c.allowvehicles, "maxping %d" % c.maxping, "maxfreq %d" % c.maxfreq,
              "maxinactivity %d" % c.maxinactivity, "voicechat %s" % VOICE_CODECS[c.voicechat]]
    lines += ['%s "%s"' % (key, getattr(c, key)) for key in ("password", "adminlogin", "adminpass")
              if getattr(c, key)]
    lines += ["autorestart %d" % c.autorestart, "coopdifficulty %d" % c.coopdifficulty,
              "cooplives %d" % c.cooplives, "allowcrosshair %d" % c.allowcrosshair, "teamlives %d" % c.teamlives]
    lines += c.extra
    lines += ["dedicated 1", "server"]
    return "\n".join(lines) + "\n"


def write_config(config: ServerConfig, path: str) -> None:
    os.makedirs(os.path.dirname(path) or ".", exist_ok=True)
    # Text mode: CRLF on Windows, as the original's ofstream wrote.
    with open(path, "w", encoding=ANSI_ENCODING, errors="replace") as f:
        f.write(format_config(config))


def list_configs(game_dir: str) -> list[str]:
    """The configs' file names, ServerConfigs\\*.cfg (SL 0x0040bf20), sorted as the list box sorts them."""
    folder = os.path.join(game_dir, CONFIG_DIR)
    if not os.path.isdir(folder):
        return []
    names = [n for n in os.listdir(folder)
             if n.lower().endswith(".cfg") and os.path.isfile(os.path.join(folder, n))]
    return sorted(names, key=str.lower)


def config_path(game_dir: str, name: str) -> str:
    """A config's path (SL 0x004075c0: <dir>\\ServerConfigs\\<name>)."""
    return os.path.join(game_dir, CONFIG_DIR, name)


def config_file_name(name: str) -> str:
    """A name typed for a config, as its file's name (".cfg" added when it has none)."""
    name = name.strip()
    return name if name.lower().endswith(".cfg") else name + ".cfg"


def ensure_default_config(game_dir: str) -> None:
    """With no config, ServerConfigs\\Default.cfg with an occupation's defaults (SL 0x0040c330, 0x0040aa90).
    Raises OSError when it cannot be made."""
    path = config_path(game_dir, DEFAULT_CONFIG)
    if not os.path.exists(path):
        write_config(default_config(OCCUPATION), path)


# ------------------------------------------------------------------------------------------------- the map lists

class MapListError(Exception):
    pass


_TAG = re.compile(r"<(/?)\s*([A-Za-z_][A-Za-z0-9_]*)([^>]*?)/?>", re.S)
_ATTR = re.compile(r'([A-Za-z_][A-Za-z0-9_]*)\s*=\s*"([^"]*)"')


def parse_maplist(content: str) -> dict[int, list[str]]:
    """mpmaplist.txt (SL 0x004042d0): <MAP_LIST>, in it a <GAMESTYLE type="..."> per style and in that a
    <MAP name="..." dir="..."> per map. The maps' names by style."""
    content = re.sub(r"<!--.*?-->", "", content, flags=re.S)
    if not re.search(r"<\s*MAP_LIST\b", content):
        raise MapListError(DEFAULT_TEXTS[1087])
    maps: dict[int, list[str]] = {s: [] for s in range(4)}
    in_list = False
    current: list[str] | None = None
    for m in _TAG.finditer(content):
        closing, tag, attrs = bool(m.group(1)), m.group(2), dict(_ATTR.findall(m.group(3)))
        if tag == "MAP_LIST":
            in_list = not closing
        elif tag == "GAMESTYLE":
            if closing:
                current = None
                continue
            kind = attrs.get("type", "")
            if kind not in MAPLIST_TYPES:
                raise MapListError(DEFAULT_TEXTS[1088])
            current = maps[MAPLIST_TYPES.index(kind)]
        elif tag == "MAP" and not closing:
            if not in_list or current is None:
                raise MapListError(DEFAULT_TEXTS[1089])
            if not attrs.get("name"):
                raise MapListError(DEFAULT_TEXTS[1090])
            if not attrs.get("dir"):
                raise MapListError(DEFAULT_TEXTS[1091])
            current.append(attrs["name"])
    return maps


def load_maplist(game_dir: str) -> tuple[dict[int, list[str]], str | None]:
    """The maps of each style: mpmaplist.txt's, or the launcher's own and why (SL 0x00408710)."""
    path = os.path.join(game_dir, MAPLIST_FILE)
    try:
        with open(path, "r", encoding=ANSI_ENCODING, errors="replace") as f:
            return parse_maplist(f.read()), None
    except (OSError, MapListError) as e:
        reason = e.strerror if isinstance(e, OSError) and e.strerror else str(e)
        return {s: list(v) for s, v in DEFAULT_MAPS.items()}, DEFAULT_TEXTS[1086] % (path, reason)


def contains_map(maps: list[str], name: str) -> bool:
    return any(m.lower() == name.lower() for m in maps)


# ---------------------------------------------------------------------------------------------------- the servers

@dataclasses.dataclass(frozen=True)
class ServerKind:
    key: str
    text_id: int                 # its name in the launcher's list
    names: tuple[str, ...]       # its executable's names in the game folder, the first found used
    original_hd2: bool = False   # HD2DS.exe: no cooperative, fewer maps (SL 0x00408460)
    windows_program: bool = True  # off Windows: run under Wine


SERVER_KINDS = (
    ServerKind("hd2", 2047, ("HD2DS.exe",), original_hd2=True),
    ServerKind("datadisk", 2048, ("HD2DS_SabreSquadron.exe",)),
    ServerKind("port", 9000, ("HD2DS_Port.exe",) if IS_WINDOWS else ("hd2ds_sabresquadron", "HD2DS_Port"),
               windows_program=IS_WINDOWS),
)
KIND_BY_KEY = {k.key: k for k in SERVER_KINDS}


def find_file(folder: str, name: str) -> str | None:
    """A file of a folder by its name, whatever its case (game folders on Linux and under Wine vary)."""
    path = os.path.join(folder, name)
    if os.path.isfile(path):
        return path
    try:
        for entry in os.listdir(folder):
            if entry.lower() == name.lower() and os.path.isfile(os.path.join(folder, entry)):
                return os.path.join(folder, entry)
    except OSError:
        pass
    return None


def find_server(game_dir: str, kind: ServerKind, override: str | None = None) -> str | None:
    """The server's executable: the one set for it, else the first of its names found in the game folder."""
    if override:
        return override if os.path.isfile(override) else None
    for name in kind.names:
        path = find_file(game_dir, name)
        if path:
            return path
    return None


def default_kind(game_dir: str) -> ServerKind:
    """The server selected at the start: the datadisk's when the folder has it, else HD2's (SL 0x00409ae0)."""
    return KIND_BY_KEY["datadisk"] if find_server(game_dir, KIND_BY_KEY["datadisk"]) else KIND_BY_KEY["hd2"]


def is_game_dir(folder: str) -> bool:
    """A folder with a dedicated server (the original insisted on HD2DS.exe or HD2DS_SabreSquadron.exe beside it,
    SL 0x00408b90)."""
    return bool(folder) and os.path.isdir(folder) and any(find_server(folder, k) for k in SERVER_KINDS)


# ------------------------------------------------------------------------------------------------- the checks

@dataclasses.dataclass
class Problem:
    """A check's result: an error stops the start; a warning asks whether to go on."""
    text: str
    warning: bool = False


def check_config(config: ServerConfig, maplist: dict[int, list[str]], texts: Texts) -> Problem | None:
    """The settings (SL 0x00408130): a session name, a map, each map one of the style's, an internet server's port
    in its range."""
    if not config.sessionname:
        return Problem(texts(1052))
    if not config.maps:
        return Problem(texts(1053))
    # (The original went through the maps from the last.)
    for name in reversed(config.maps):
        if not contains_map(maplist.get(config.style, []), name):
            return Problem(texts(1056, name, texts(2100 + config.style)))
    if config.domain == INTERNET and not PORT_RANGE[0] <= config.port <= PORT_RANGE[1]:
        return Problem(texts(1057, *PORT_RANGE))
    return None


def lock_path(session: str) -> str:
    """The port's lock file for a session off Windows: $TMPDIR/hd2ds_<name>, characters other than letters and
    digits as '_' (src/net/net_autorestart.cpp, TempPath)."""
    folder = os.environ.get("TMPDIR") or "/tmp"
    safe = "".join(ch if ch.isascii() and ch.isalnum() else "_" for ch in session)
    return os.path.join(folder, "hd2ds_" + safe + ".lock")


def session_running(session: str) -> bool:
    """Whether a server of this session name runs: the named mutex the servers take (SL 0x00408980); off Windows
    the port's stand-in for it, a lock on lock_path(session)."""
    if IS_WINDOWS:
        import ctypes
        from ctypes import wintypes
        kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
        kernel32.CreateMutexA.restype = wintypes.HANDLE
        kernel32.CreateMutexA.argtypes = (ctypes.c_void_p, wintypes.BOOL, ctypes.c_char_p)
        kernel32.CloseHandle.argtypes = (wintypes.HANDLE,)
        handle = kernel32.CreateMutexA(None, False, session.encode(ANSI_ENCODING, errors="replace"))
        error = ctypes.get_last_error()
        if handle:
            kernel32.CloseHandle(handle)
        return error in (183, 5)   # ERROR_ALREADY_EXISTS, ERROR_ACCESS_DENIED
    import fcntl
    try:
        fd = os.open(lock_path(session), os.O_RDWR | os.O_CREAT | getattr(os, "O_CLOEXEC", 0), 0o600)
    except OSError:
        return True
    try:
        fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
        return False
    except OSError:
        return True
    finally:
        os.close(fd)


def busy_port(base: int, count: int = PORT_COUNT) -> int | None:
    """The first of the ports base .. base + count - 1 a UDP socket cannot be bound to (SL 0x00406030)."""
    for port in range(base, base + count):
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        try:
            s.bind(("", port))
        except OSError:
            return port
        finally:
            s.close()
    return None


def check_running(config: ServerConfig, texts: Texts) -> Problem | None:
    """No server of the session name running, an internet server's ports free (SL 0x00408980)."""
    if session_running(config.sessionname):
        return Problem(texts(1063, config.sessionname) + "\n" + texts(1062))
    if config.domain == INTERNET:
        port = busy_port(config.port)
        if port is not None:
            return Problem(texts(1064, port, config.port, config.port + PORT_COUNT - 1))
    return None


def check_original_server(config: ServerConfig, texts: Texts) -> list[Problem]:
    """HD2DS.exe's limits, warnings each (SL 0x00408460): no cooperative mode; the maps it does not have."""
    if config.style == COOPERATIVE:
        return [Problem(texts(1093), warning=True)]
    allowed = ORIGINAL_SERVER_MAPS[config.style]
    return [Problem(texts(1094, name), warning=True)
            for name in reversed(config.maps) if not contains_map(allowed, name)]


# --------------------------------------------------------------------------------------------------- the launch

TERMINALS = ("x-terminal-emulator", "gnome-terminal", "konsole", "xfce4-terminal", "mate-terminal", "lxterminal",
             "kitty", "alacritty", "foot", "xterm")


def terminal_command() -> list[str] | None:
    """A terminal emulator to give the port's server a console, with the option after which its command comes."""
    names = ([os.environ["TERMINAL"]] if os.environ.get("TERMINAL") else []) + list(TERMINALS)
    for name in names:
        path = shutil.which(name)
        if not path:
            continue
        base = os.path.basename(path)
        if base == "gnome-terminal":
            return [path, "--"]
        if base in ("kitty", "foot"):
            return [path]
        return [path, "-e"]
    return None


def exec_words(path: str) -> list[str]:
    """`-exec`'s file as argument words for a program that sees its arguments joined by spaces, those with a space
    quoted (the port off Windows, src/common/win_shim.h; a program under Wine): split at its spaces, so that joined
    they give the path again, which the console reads to the line's end."""
    return path.split(" ")


@dataclasses.dataclass
class LaunchPlan:
    """How a server is started: its arguments (on Windows a command line) and folder."""
    args: list[str] | str
    cwd: str
    creationflags: int = 0

    def describe(self) -> str:
        return self.args if isinstance(self.args, str) else " ".join(shlex.quote(a) for a in self.args)


def plan_launch(game_dir: str, exe: str, cfg_name: str, kind: ServerKind, wine: str = "wine",
                terminal: bool = True) -> LaunchPlan:
    """The original ran <exe> with the command line " -cmd -exec <dir>\\ServerConfigs\\<name>" in the game folder
    (SL 0x00407d50). On Windows the same, with the program's name first. Off Windows the port's server runs as
    `<exe> -cmd -exec ServerConfigs/<name>` (in a terminal, for its console), the original servers under Wine."""
    game_dir = os.path.abspath(game_dir)
    exe = os.path.abspath(exe)
    if IS_WINDOWS:
        command = '"%s" -cmd -exec %s' % (exe, os.path.join(game_dir, CONFIG_DIR, cfg_name))
        # The port's server opens a console when it is given none: a new one, not the launcher's.
        flags = 0 if kind.key != "port" else subprocess.CREATE_NEW_CONSOLE
        return LaunchPlan(command, game_dir, flags)
    if kind.windows_program:
        args = shlex.split(wine) + [exe, "-cmd", "-exec"] + exec_words(CONFIG_DIR + "\\" + cfg_name)
        return LaunchPlan(args, game_dir)
    args = [exe, "-cmd", "-exec"] + exec_words(CONFIG_DIR + "/" + cfg_name)
    term = terminal_command() if terminal else None
    return LaunchPlan((term or []) + args, game_dir)


def launch(plan: LaunchPlan, popen: Callable[..., subprocess.Popen] = subprocess.Popen) -> subprocess.Popen:
    """The server started; it goes on running when the launcher ends."""
    if IS_WINDOWS:
        return popen(plan.args, cwd=plan.cwd, close_fds=True,
                     creationflags=plan.creationflags | subprocess.CREATE_NEW_PROCESS_GROUP)
    return popen(plan.args, cwd=plan.cwd, start_new_session=True)
