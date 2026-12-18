#!/usr/bin/env python3
"""HD2 server launcher: ServerLauncher.exe's window again, in tkinter, for Windows and Linux.

    python tools/server_launcher/server_launcher.py [--game-dir DIR]

It edits the configurations in <game>/ServerConfigs and starts a dedicated server on one: the original game's
(HD2DS.exe), the Sabre Squadron datadisk's (HD2DS_SabreSquadron.exe) or the port's (HD2DS_Port.exe; off Windows
hd2ds_sabresquadron or HD2DS_Port). Off Windows the two original servers run under Wine. The game folder is the one
given, else the working folder or this script's when it holds a server, else the one used last, else asked for.

The model (configs, map lists, checks, the command line) is launcher_core.py; this file is the window
(the original's dialogs 114 to 122: the config list and the Maps, General, Advanced and Coop tabs).
"""
from __future__ import annotations

import argparse
import json
import os
import subprocess
import sys
from typing import Callable
import tkinter as tk
from tkinter import filedialog, messagebox, simpledialog, ttk

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import launcher_core as core  # noqa: E402

TITLE = "HD2 server launcher"


# --------------------------------------------------------------------------------------------------- settings

def settings_path() -> str:
    if core.IS_WINDOWS:
        base = os.environ.get("APPDATA") or os.path.expanduser("~")
    else:
        base = os.environ.get("XDG_CONFIG_HOME") or os.path.join(os.path.expanduser("~"), ".config")
    return os.path.join(base, "hd2_server_launcher.json")


def load_settings() -> dict:
    try:
        with open(settings_path(), "r", encoding="utf-8") as f:
            data = json.load(f)
        return data if isinstance(data, dict) else {}
    except (OSError, ValueError):
        return {}


def save_settings(settings: dict) -> None:
    try:
        os.makedirs(os.path.dirname(settings_path()), exist_ok=True)
        with open(settings_path(), "w", encoding="utf-8") as f:
            json.dump(settings, f, indent=2)
    except OSError:
        pass


def find_game_dir(given: str | None, settings: dict) -> str | None:
    if given:
        return os.path.abspath(given)
    for folder in (os.getcwd(), os.path.dirname(os.path.abspath(__file__)), settings.get("game_dir")):
        if folder and core.is_game_dir(folder):
            return os.path.abspath(folder)
    return None


# ---------------------------------------------------------------------------------------- the slider's label

def seconds_text(value: int) -> str:
    """SL 0x00407720: "%is", "%im %is", "%ih %im %is"."""
    hours, minutes, seconds = value // 3600, value // 60 % 60, value % 60
    if hours:
        return "%ih %im %is" % (hours, minutes, seconds)
    return "%im %is" % (minutes, seconds) if minutes else "%is" % seconds


def minutes_text(value: int) -> str:
    """SL 0x004077b0: "%im", "%ih %im"."""
    return "%ih %im" % (value // 60, value % 60) if value // 60 else "%im" % value


class Slider:
    """A trackbar with its value beside it (SL 0x00407820): a number, a time or a percentage, and "No limit" at
    the value that means none."""

    def __init__(self, parent, row: int, label: str, key: str, fmt: Callable[[int], str] = str,
                 no_limit: int | None = None, texts: core.Texts | None = None, column: int = 0):
        self.key, self.fmt, self.no_limit = key, fmt, no_limit
        self.texts = texts or core.Texts()
        low, high = core.RANGES[key]
        self.var = tk.IntVar(value=low)
        self.label = ttk.Label(parent, text=label)
        self.label.grid(row=row, column=column, sticky="w", padx=(8, 4), pady=2)
        self.scale = ttk.Scale(parent, from_=low, to=high, orient="horizontal", length=230,
                               command=self._moved)
        self.scale.grid(row=row, column=column + 1, sticky="we", pady=2)
        self.value = ttk.Label(parent, width=12)
        self.value.grid(row=row, column=column + 2, sticky="w", padx=(6, 8))
        self.on_change = None

    def _moved(self, _=None):
        value = int(round(float(self.scale.get())))
        if value != self.var.get():
            self.var.set(value)
        self._show()
        if self.on_change:
            self.on_change()

    def _show(self):
        value = self.var.get()
        if self.no_limit is not None and value == self.no_limit:
            self.value.configure(text=self.texts(2010))
        else:
            self.value.configure(text=self.fmt(value))

    def set_range(self, low, high):
        self.scale.configure(from_=low, to=high)
        self.set(min(max(self.get(), low), high))

    def get(self) -> int:
        return self.var.get()

    def set(self, value: int):
        low, high = sorted((float(self.scale.cget("from")), float(self.scale.cget("to"))))
        value = int(min(max(value, low), high))
        self.var.set(value)
        self.scale.set(value)
        self._show()

    def enable(self, on: bool):
        state = "!disabled" if on else "disabled"
        for w in (self.label, self.scale, self.value):
            w.state([state])


def number_entry(parent, var, width, digits):
    """An edit box of digits only, at most `digits` of them (ES_NUMBER with the original's limits)."""
    check = parent.register(lambda text: text in ("", "-") or (text.lstrip("-").isdigit() and len(text) <= digits))
    return ttk.Entry(parent, textvariable=var, width=width, validate="key", validatecommand=(check, "%P"))


def text_entry(parent, var, width, limit, show=None):
    check = parent.register(lambda text: len(text) <= limit)
    return ttk.Entry(parent, textvariable=var, width=width, validate="key", validatecommand=(check, "%P"),
                     show=show or "")


def to_int(text: str) -> int:
    value = core.scan_int(text)
    return 0 if value is None else value


# --------------------------------------------------------------------------------------------------- the window

class Launcher:
    def __init__(self, root: tk.Tk, game_dir: str, settings: dict):
        self.root = root
        self.settings = settings
        self.game_dir = game_dir
        self.texts = core.Texts()
        self.maplist: dict[int, list[str]] = {}
        self.config = core.default_config()
        self.current: str | None = None        # the config shown, its file's name
        self.loaded: core.ServerConfig | None = None   # that config as it was read
        self.loading = False
        self.processes: list[tuple[subprocess.Popen, str]] = []
        self._build()
        self.open_game_dir(game_dir)
        root.protocol("WM_DELETE_WINDOW", self.close)
        root.after(2000, self._watch_servers)

    # ---------------------------------------------------------------------------------------------- layout

    def _build(self):
        t = core.DEFAULT_TEXTS
        root = self.root
        root.title(TITLE)
        root.minsize(760, 560)
        menu = tk.Menu(root)
        self.file_menu = tk.Menu(menu, tearoff=False)
        self.file_menu.add_command(label="Settings...", command=self.edit_settings)
        self.file_menu.add_separator()
        self.file_menu.add_command(label="Exit", command=self.close)
        menu.add_cascade(label="File", menu=self.file_menu)
        self.help_menu = tk.Menu(menu, tearoff=False)
        self.help_menu.add_command(label=t[1002], command=self.about)
        menu.add_cascade(label="Help", menu=self.help_menu)
        root.configure(menu=menu)

        outer = ttk.Frame(root, padding=8)
        outer.pack(fill="both", expand=True)
        outer.columnconfigure(1, weight=1)
        outer.rowconfigure(0, weight=1)

        # The configs (dialog 114).
        left = ttk.Frame(outer)
        left.grid(row=0, column=0, sticky="ns", padx=(0, 8))
        left.rowconfigure(0, weight=1)
        self.config_list = tk.Listbox(left, width=24, exportselection=False, activestyle="dotbox")
        self.config_list.grid(row=0, column=0, columnspan=2, sticky="nsew")
        self.config_list.bind("<<ListboxSelect>>", lambda e: self.select_config())
        self.config_list.bind("<Double-Button-1>", lambda e: self.start_server())
        self.new_button = ttk.Button(left, command=self.new_config)
        self.new_button.grid(row=1, column=0, sticky="we", pady=(6, 2), padx=(0, 2))
        self.delete_button = ttk.Button(left, command=self.delete_config)
        self.delete_button.grid(row=1, column=1, sticky="we", pady=(6, 2), padx=(2, 0))
        self.duplicate_button = ttk.Button(left, command=self.duplicate_config)
        self.duplicate_button.grid(row=2, column=0, columnspan=2, pady=2)
        self.server_var = tk.StringVar()
        self.server_combo = ttk.Combobox(left, textvariable=self.server_var, state="readonly")
        self.server_combo.grid(row=3, column=0, columnspan=2, sticky="we", pady=(8, 2))
        self.start_button = ttk.Button(left, command=self.start_server)
        self.start_button.grid(row=4, column=0, columnspan=2, sticky="we", pady=2)

        self.tabs = ttk.Notebook(outer)
        self.tabs.grid(row=0, column=1, sticky="nsew")
        self._build_maps()
        self._build_general()
        self._build_advanced()
        self._build_coop()

        self.status = ttk.Label(outer, anchor="w", relief="sunken", padding=(4, 1))
        self.status.grid(row=1, column=0, columnspan=2, sticky="we", pady=(8, 0))

    def _build_maps(self):
        """Dialog 115: the session's name, style and domain; the style's maps and those played."""
        page = ttk.Frame(self.tabs, padding=8)
        self.tabs.add(page, text="Maps")
        self.maps_page = page
        page.columnconfigure(0, weight=1)
        page.columnconfigure(2, weight=1)
        page.rowconfigure(3, weight=1)

        top = ttk.Frame(page)
        top.grid(row=0, column=0, columnspan=3, sticky="we")
        top.columnconfigure(1, weight=1)
        self.session_label = ttk.Label(top)
        self.session_label.grid(row=0, column=0, sticky="w", padx=(0, 6))
        self.session_var = tk.StringVar()
        text_entry(top, self.session_var, 30, core.TEXT_LIMITS["sessionname"]).grid(row=0, column=1, sticky="we")
        self.style_label = ttk.Label(top)
        self.style_label.grid(row=1, column=0, sticky="w", padx=(0, 6), pady=(4, 0))
        self.style_var = tk.StringVar()
        self.style_combo = ttk.Combobox(top, textvariable=self.style_var, state="readonly", width=20)
        self.style_combo.grid(row=1, column=1, sticky="w", pady=(4, 0))
        self.style_combo.bind("<<ComboboxSelected>>", lambda e: self.change_style())
        self.domain_frame = ttk.LabelFrame(top, padding=(8, 2))
        self.domain_frame.grid(row=0, column=2, rowspan=2, sticky="ne", padx=(12, 0))
        self.domain_var = tk.IntVar(value=core.INTERNET)
        self.internet_radio = ttk.Radiobutton(self.domain_frame, variable=self.domain_var, value=core.INTERNET,
                                              command=self.update_enabled)
        self.internet_radio.pack(anchor="w")
        self.lan_radio = ttk.Radiobutton(self.domain_frame, variable=self.domain_var, value=core.LAN,
                                         command=self.update_enabled)
        self.lan_radio.pack(anchor="w")

        self.available_label = ttk.Label(page)
        self.available_label.grid(row=2, column=0, sticky="w", pady=(10, 2))
        self.played_label = ttk.Label(page)
        self.played_label.grid(row=2, column=2, sticky="w", pady=(10, 2))
        self.available_list = tk.Listbox(page, selectmode="extended", exportselection=False, height=14)
        self.available_list.grid(row=3, column=0, sticky="nsew")
        self.available_list.bind("<Double-Button-1>", lambda e: self.add_maps())
        middle = ttk.Frame(page)
        middle.grid(row=3, column=1, padx=6)
        ttk.Button(middle, text="->", width=4, command=self.add_maps).pack(pady=4)
        ttk.Button(middle, text="<-", width=4, command=self.remove_maps).pack(pady=4)
        right = ttk.Frame(page)
        right.grid(row=3, column=2, sticky="nsew")
        right.columnconfigure(0, weight=1)
        right.columnconfigure(1, weight=1)
        right.rowconfigure(0, weight=1)
        self.played_list = tk.Listbox(right, selectmode="extended", exportselection=False, height=12)
        self.played_list.grid(row=0, column=0, columnspan=2, sticky="nsew")
        self.played_list.bind("<Double-Button-1>", lambda e: self.remove_maps())
        self.up_button = ttk.Button(right, command=lambda: self.move_maps(-1))
        self.up_button.grid(row=1, column=0, sticky="we", pady=(4, 0), padx=(0, 2))
        self.down_button = ttk.Button(right, command=lambda: self.move_maps(1))
        self.down_button.grid(row=1, column=1, sticky="we", pady=(4, 0), padx=(2, 0))

    def _build_general(self):
        """Dialog 116: the rules."""
        page = ttk.Frame(self.tabs, padding=8)
        self.tabs.add(page, text="General")
        page.columnconfigure(0, weight=1)
        tx = self.texts
        limits = ttk.LabelFrame(page, padding=4)
        limits.grid(row=0, column=0, sticky="we")
        limits.columnconfigure(1, weight=1)
        self.sliders = {}
        s = self.sliders
        s["maxclients"] = Slider(limits, 0, "", "maxclients", texts=tx)
        s["pointlimit"] = Slider(limits, 1, "", "pointlimit", no_limit=0, texts=tx)
        s["roundlimit"] = Slider(limits, 2, "", "roundlimit", fmt=minutes_text, no_limit=0, texts=tx)
        s["roundcount"] = Slider(limits, 3, "", "roundcount", no_limit=0, texts=tx)

        checks = ttk.LabelFrame(page, padding=4)
        checks.grid(row=1, column=0, sticky="we", pady=8)
        checks.columnconfigure(0, weight=1)
        checks.columnconfigure(1, weight=1)
        self.checks = {}
        layout = (("friendlyfire", 2024, 0, 0), ("autoteambalance", 2025, 1, 0), ("thirdpersonview", 2026, 2, 0),
                  ("allowcrosshair", 2046, 3, 0), ("fallingdmg", 2027, 0, 1), ("allowrespawn", 2028, 1, 1),
                  ("allowvehicles", 2029, 2, 1))
        self.check_texts = {}
        for key, text_id, row, column in layout:
            var = tk.BooleanVar()
            box = ttk.Checkbutton(checks, variable=var, command=self.update_enabled)
            box.grid(row=row, column=column, sticky="w", padx=8, pady=1)
            self.checks[key] = (var, box)
            self.check_texts[key] = text_id

        timing = ttk.LabelFrame(page, padding=4)
        timing.grid(row=2, column=0, sticky="we")
        timing.columnconfigure(1, weight=1)
        s["respawntime"] = Slider(timing, 0, "", "respawntime", fmt=seconds_text, texts=tx)
        s["spawnprotection"] = Slider(timing, 1, "", "spawnprotection", fmt=seconds_text, texts=tx)
        s["warmup"] = Slider(timing, 2, "", "warmup", fmt=seconds_text, texts=tx)
        s["inversedamage"] = Slider(timing, 3, "", "inversedamage", fmt=lambda v: "%i %%" % v, texts=tx)
        self.slider_texts = {"maxclients": 2020, "pointlimit": 2021, "roundlimit": 2022, "roundcount": 2023,
                             "respawntime": 2030, "spawnprotection": 2031, "warmup": 2032, "inversedamage": 2033}

    def _build_advanced(self):
        """Dialog 117: passwords, the port, the network limits, autorestart, the admin, voice."""
        page = ttk.Frame(self.tabs, padding=8)
        self.tabs.add(page, text="Advanced")
        lim = core.TEXT_LIMITS
        self.password_var, self.port_var = tk.StringVar(), tk.StringVar()
        self.maxping_var, self.maxfreq_var, self.maxinactivity_var = tk.StringVar(), tk.StringVar(), tk.StringVar()
        self.adminlogin_var, self.adminpass_var = tk.StringVar(), tk.StringVar()
        self.autorestart_var = tk.BooleanVar()
        self.voice_var = tk.StringVar()
        self.advanced_labels = {}

        def label(key, row, column=0):
            w = ttk.Label(page)
            w.grid(row=row, column=column, sticky="w", padx=(0, 8), pady=3)
            self.advanced_labels[key] = w

        label(2034, 0)
        text_entry(page, self.password_var, 24, lim["password"]).grid(row=0, column=1, sticky="w")
        label(2035, 1)
        self.port_entry = number_entry(page, self.port_var, 8, lim["port"])
        self.port_entry.grid(row=1, column=1, sticky="w")
        ttk.Separator(page).grid(row=2, column=0, columnspan=2, sticky="we", pady=8)
        label(2036, 3)
        number_entry(page, self.maxping_var, 8, lim["maxping"]).grid(row=3, column=1, sticky="w")
        label(2037, 4)
        number_entry(page, self.maxfreq_var, 8, lim["maxfreq"]).grid(row=4, column=1, sticky="w")
        label(2038, 5)
        number_entry(page, self.maxinactivity_var, 8, lim["maxinactivity"]).grid(row=5, column=1, sticky="w")
        self.autorestart_box = ttk.Checkbutton(page, variable=self.autorestart_var)
        self.autorestart_box.grid(row=6, column=0, columnspan=2, sticky="w", pady=(6, 3))
        label(2041, 7)
        text_entry(page, self.adminlogin_var, 24, lim["adminlogin"]).grid(row=7, column=1, sticky="w")
        label(2042, 8)
        text_entry(page, self.adminpass_var, 24, lim["adminpass"]).grid(row=8, column=1, sticky="w")
        label(2039, 9)
        self.voice_combo = ttk.Combobox(page, textvariable=self.voice_var, state="readonly", width=22)
        self.voice_combo.grid(row=9, column=1, sticky="w", pady=(6, 0))

    def _build_coop(self):
        """Dialog 118: the cooperative game's difficulty and lives."""
        page = ttk.Frame(self.tabs, padding=8)
        self.tabs.add(page, text="Coop")
        self.coop_page = page
        frame = ttk.LabelFrame(page, padding=6)
        frame.grid(row=0, column=0, sticky="we")
        frame.columnconfigure(1, weight=1)
        self.difficulty_label = ttk.Label(frame)
        self.difficulty_label.grid(row=0, column=0, sticky="w", padx=(8, 4), pady=2)
        self.difficulty_var = tk.StringVar()
        self.difficulty_combo = ttk.Combobox(frame, textvariable=self.difficulty_var, state="readonly", width=20)
        self.difficulty_combo.grid(row=0, column=1, sticky="w", pady=2)
        self.sliders["cooplives"] = Slider(frame, 1, "", "cooplives", no_limit=-1, texts=self.texts)
        self.teamlives_var = tk.BooleanVar()
        self.teamlives_box = ttk.Checkbutton(frame, variable=self.teamlives_var)
        self.teamlives_box.grid(row=2, column=0, columnspan=3, sticky="w", padx=8, pady=(4, 0))

    def apply_texts(self):
        """The window's texts from ServerLauncher.dat (SL 0x004069f0, 0x00409ba0)."""
        tx = self.texts
        for i, text_id in enumerate((2000, 2001, 2002, 2003)):
            self.tabs.tab(i, text=tx(text_id))
        self.new_button.configure(text=tx(2006))
        self.delete_button.configure(text=tx(2007))
        self.duplicate_button.configure(text=tx(2008))
        self.start_button.configure(text=tx(2009))
        self.session_label.configure(text=tx(2013))
        self.style_label.configure(text=tx(2014))
        self.domain_frame.configure(text=tx(2017))
        self.internet_radio.configure(text=tx(2018))
        self.lan_radio.configure(text=tx(2019))
        self.available_label.configure(text=tx(2015))
        self.played_label.configure(text=tx(2016))
        self.up_button.configure(text=tx(9015))
        self.down_button.configure(text=tx(9016))
        self.style_combo.configure(values=[tx(2100 + i) for i in range(4)])
        for key, text_id in self.slider_texts.items():
            self.sliders[key].label.configure(text=tx(text_id))
        self.sliders["cooplives"].label.configure(text=tx(9013))
        for key, text_id in self.check_texts.items():
            self.checks[key][1].configure(text=tx(text_id))
        for text_id, w in self.advanced_labels.items():
            w.configure(text=tx(text_id))
        self.autorestart_box.configure(text=tx(2040))
        self.voice_combo.configure(values=[tx(2140 + i) for i in range(8)])
        self.difficulty_label.configure(text=tx(9014))
        self.difficulty_combo.configure(values=[tx(2120 + i) for i in range(4)])
        self.teamlives_box.configure(text=tx(9012))
        self.server_combo.configure(values=[tx(k.text_id) for k in core.SERVER_KINDS])
        self.file_menu.entryconfigure(0, label=tx(9018))
        self.help_menu.entryconfigure(0, label=tx(1002))

    # ---------------------------------------------------------------------------------------------- the folder

    def open_game_dir(self, game_dir: str):
        """The game folder's texts, maps and configs (SL 0x0040ca50)."""
        self.game_dir = game_dir
        self.settings["game_dir"] = game_dir
        save_settings(self.settings)
        self.texts = core.Texts(os.path.join(game_dir, core.LOCALIZATION_FILE))
        for slider in self.sliders.values():
            slider.texts = self.texts
        self.apply_texts()
        self.root.title("%s - %s" % (TITLE, game_dir))
        if self.texts.error:
            messagebox.showwarning(TITLE, self.texts.error, parent=self.root)
        self.maplist, problem = core.load_maplist(game_dir)
        if problem:
            messagebox.showwarning(TITLE, self.texts(1060) + "\n" + self.texts(1061, problem), parent=self.root)
        kind = self.settings.get("server")
        kind = core.KIND_BY_KEY.get(kind) or core.default_kind(game_dir)
        self.server_combo.current(core.SERVER_KINDS.index(kind))
        if not core.is_game_dir(game_dir):
            self.set_status(self.texts(9005))
        self.current = None
        self.refresh_configs()

    def refresh_configs(self, select: str | None = None):
        """The config list (SL 0x0040c330): Default.cfg made when there is none; the first selected."""
        names = core.list_configs(self.game_dir)
        if not names:
            try:
                core.ensure_default_config(self.game_dir)
            except OSError as e:
                messagebox.showerror(self.texts(1001), self.texts(1059, e), parent=self.root)
            names = core.list_configs(self.game_dir)
        self.config_list.delete(0, "end")
        for name in names:
            self.config_list.insert("end", name)
        if not names:
            self.current = None
            return
        index = next((i for i, n in enumerate(names) if select and n.lower() == select.lower()), 0)
        self.config_list.selection_clear(0, "end")
        self.config_list.selection_set(index)
        self.config_list.see(index)
        self.load_config(names[index])

    def selected_config(self) -> str | None:
        selection = self.config_list.curselection()
        return self.config_list.get(selection[0]) if selection else None

    def select_config(self):
        """Another config chosen: the one shown saved, the chosen one loaded (SL 0x0040c7e0)."""
        name = self.selected_config()
        if name and name != self.current:
            self.save_current()
            self.load_config(name)

    def load_config(self, name: str):
        """SL 0x0040a550: the file read (an occupation's defaults when it cannot be), shown."""
        try:
            config, unknown = core.read_config(core.config_path(self.game_dir, name))
            self.set_status(self.texts(9007, ", ".join(unknown)) if unknown else "")
            failed = False
        except OSError:
            messagebox.showerror(self.texts(1001), self.texts(1051), parent=self.root)
            config, failed = core.default_config(core.OCCUPATION), True
        self.current = name
        self.show(config)
        # As shown (a value out of a slider's range is shown at its end): saved again only when it changes.
        self.loaded = None if failed else self.gather()

    def save_current(self) -> bool:
        """The shown config written to its file (SL 0x0040be70); not when it is as it was read, so that a config
        only looked at keeps its comments and layout."""
        if not self.current:
            return False
        self.config = self.gather()
        path = core.config_path(self.game_dir, self.current)
        if self.config == self.loaded and os.path.exists(path):
            return True
        try:
            core.write_config(self.config, path)
            self.loaded = self.config.copy()
            return True
        except OSError as e:
            messagebox.showerror(self.texts(1001), str(e), parent=self.root)
            return False

    # ------------------------------------------------------------------------------------- config <-> window

    def show(self, config: core.ServerConfig):
        """A config in the window (SL 0x0040a1c0)."""
        self.loading = True
        self.config = config.copy()
        c = self.config
        self.session_var.set(c.sessionname)
        self.style_combo.current(c.style)
        self.domain_var.set(c.domain)
        self.fill_maps()
        s = self.sliders
        s["maxclients"].set_range(2, core.COOP_MAX_CLIENTS if c.style == core.COOPERATIVE else 32)
        for key in ("maxclients", "pointlimit", "roundlimit", "roundcount", "warmup", "respawntime",
                    "spawnprotection", "inversedamage", "cooplives"):
            s[key].set(getattr(c, key))
        for key, (var, _) in self.checks.items():
            var.set(getattr(c, key))
        self.password_var.set(c.password)
        self.port_var.set(str(c.port))
        self.maxping_var.set(str(c.maxping))
        self.maxfreq_var.set(str(c.maxfreq))
        self.maxinactivity_var.set(str(c.maxinactivity))
        self.adminlogin_var.set(c.adminlogin)
        self.adminpass_var.set(c.adminpass)
        self.autorestart_var.set(c.autorestart)
        self.voice_combo.current(c.voicechat if 0 <= c.voicechat < 8 else 0)
        self.difficulty_combo.current(min(max(c.coopdifficulty, 1), 4) - 1)
        self.teamlives_var.set(c.teamlives)
        self.loading = False
        self.update_enabled()

    def gather(self) -> core.ServerConfig:
        """The window's settings as a config (SL 0x0040be70)."""
        c = self.config.copy()
        c.sessionname = self.session_var.get()
        c.style = max(self.style_combo.current(), 0)
        c.domain = self.domain_var.get()
        c.maps = list(self.played_list.get(0, "end"))
        for key in ("maxclients", "pointlimit", "roundlimit", "roundcount", "warmup", "respawntime",
                    "spawnprotection", "inversedamage", "cooplives"):
            setattr(c, key, self.sliders[key].get())
        for key, (var, _) in self.checks.items():
            setattr(c, key, bool(var.get()))
        c.password = self.password_var.get()
        c.port = to_int(self.port_var.get())
        c.maxping = to_int(self.maxping_var.get())
        c.maxfreq = to_int(self.maxfreq_var.get())
        c.maxinactivity = to_int(self.maxinactivity_var.get())
        c.adminlogin = self.adminlogin_var.get()
        c.adminpass = self.adminpass_var.get()
        c.autorestart = bool(self.autorestart_var.get())
        c.voicechat = max(self.voice_combo.current(), 0)
        c.coopdifficulty = max(self.difficulty_combo.current(), 0) + 1
        c.teamlives = bool(self.teamlives_var.get())
        return c

    def fill_maps(self):
        """The style's maps, less those played; the played ones in their order (SL 0x004065d0, 0x0040a1c0)."""
        played = list(self.config.maps)
        self.played_list.delete(0, "end")
        for name in played:
            self.played_list.insert("end", name)
        self.available_list.delete(0, "end")
        for name in sorted(self.maplist.get(self.config.style, []), key=str.lower):
            if not core.contains_map(played, name):
                self.available_list.insert("end", name)

    def update_enabled(self):
        """The controls each style uses (SL 0x00406ff0) and those that hang on another (SL 0x00406730): inverse
        damage on friendly fire, the respawn's times on respawn; the port for an internet server only."""
        style = max(self.style_combo.current(), 0)
        enable = {"pointlimit": style in (core.OCCUPATION, core.DEATHMATCH),
                  "friendlyfire": style != core.DEATHMATCH,
                  "autoteambalance": style in (core.OBJECTIVES, core.OCCUPATION),
                  "allowrespawn": style == core.OBJECTIVES}
        self.sliders["pointlimit"].enable(enable["pointlimit"])
        for key in ("friendlyfire", "autoteambalance", "allowrespawn"):
            self.checks[key][1].state(["!disabled" if enable[key] else "disabled"])
        friendly = enable["friendlyfire"] and self.checks["friendlyfire"][0].get()
        self.sliders["inversedamage"].enable(friendly)
        respawn = self.checks["allowrespawn"][0].get()
        self.sliders["respawntime"].enable(respawn)
        self.sliders["spawnprotection"].enable(respawn)
        self.tabs.tab(self.coop_page, state="normal" if style == core.COOPERATIVE else "disabled")
        self.port_entry.state(["!disabled" if self.domain_var.get() == core.INTERNET else "disabled"])

    def change_style(self):
        """Another style: its defaults, if the user agrees (message 1070); else the style as it was."""
        style = self.style_combo.current()
        if self.loading or style == self.config.style:
            return
        if not messagebox.askyesno(self.texts(1005), self.texts(1070), parent=self.root):
            self.style_combo.current(self.config.style)
            return
        config = core.default_config(style)
        config.extra = list(self.config.extra)
        self.show(config)

    # ------------------------------------------------------------------------------------------- the maps

    def add_maps(self):
        names = [self.available_list.get(i) for i in self.available_list.curselection()]
        if not names:
            return
        self.config = self.gather()
        self.config.maps += names
        self.fill_maps()

    def remove_maps(self):
        selection = set(self.played_list.curselection())
        if not selection:
            return
        self.config = self.gather()
        self.config.maps = [m for i, m in enumerate(self.config.maps) if i not in selection]
        self.fill_maps()

    def move_maps(self, step: int):
        selection = list(self.played_list.curselection())
        maps = list(self.played_list.get(0, "end"))
        if not selection:
            return
        order = selection if step < 0 else reversed(selection)
        moved = []
        for i in order:
            j = i + step
            if 0 <= j < len(maps) and j not in moved:
                maps[i], maps[j] = maps[j], maps[i]
                moved.append(j)
            else:
                moved.append(i)
        self.config = self.gather()
        self.config.maps = maps
        self.fill_maps()
        for i in moved:
            self.played_list.selection_set(i)

    # ------------------------------------------------------------------------------------------- the configs

    def ask_name(self) -> str | None:
        """A new config's name (dialog 120): asked again while its file exists (message 1004)."""
        prompt = self.texts(1003)
        while True:
            name = simpledialog.askstring(TITLE, prompt, parent=self.root)
            if name is None or not name.strip():
                return None
            file_name = core.config_file_name(name)
            if any(ch in file_name for ch in '\\/:*?"<>|'):
                prompt = self.texts(1003)
                continue
            if os.path.exists(core.config_path(self.game_dir, file_name)):
                prompt = self.texts(1004)
                continue
            return file_name

    def new_config(self):
        """SL 0x0040c170: a config with an occupation's defaults."""
        self._make_config(core.default_config(core.OCCUPATION))

    def duplicate_config(self):
        """SL 0x0040c540: the shown config under another name."""
        self._make_config(self.gather())

    def _make_config(self, config: core.ServerConfig):
        self.save_current()
        name = self.ask_name()
        if not name:
            return
        try:
            core.write_config(config, core.config_path(self.game_dir, name))
        except OSError as e:
            messagebox.showerror(self.texts(1001), self.texts(1059, e), parent=self.root)
            return
        self.current = None
        self.refresh_configs(select=name)

    def delete_config(self):
        """SL 0x0040c6d0: the selected config deleted, if the user agrees (message 1071)."""
        name = self.selected_config()
        if not name:
            messagebox.showerror(self.texts(1001), self.texts(1058), parent=self.root)
            return
        if not messagebox.askyesno(self.texts(1005), self.texts(1071), parent=self.root):
            return
        path = core.config_path(self.game_dir, name)
        if not os.path.exists(path):
            messagebox.showerror(self.texts(1001), self.texts(1072), parent=self.root)
        else:
            try:
                os.remove(path)
            except OSError:
                messagebox.showerror(self.texts(1001), self.texts(1073), parent=self.root)
        self.current = None
        self.refresh_configs()

    # ------------------------------------------------------------------------------------------- the start

    def selected_kind(self) -> core.ServerKind:
        return core.SERVER_KINDS[max(self.server_combo.current(), 0)]

    def start_server(self):
        """Start Server (SL 0x0040c010): the config saved and checked, the server started on it."""
        name = self.selected_config()
        if not name or name != self.current:
            messagebox.showerror(self.texts(1001), self.texts(1058), parent=self.root)
            return
        if not self.save_current():
            return
        config = self.config
        problem = core.check_config(config, self.maplist, self.texts) or core.check_running(config, self.texts)
        if problem:
            messagebox.showerror(TITLE, problem.text, parent=self.root)
            return
        kind = self.selected_kind()
        if kind.original_hd2:
            for warning in core.check_original_server(config, self.texts):
                if not messagebox.askokcancel(self.texts(1005), warning.text, parent=self.root):
                    return
        override = self.settings.get("port_exe") if kind.key == "port" else None
        exe = core.find_server(self.game_dir, kind, override)
        if not exe:
            wanted = override or " / ".join(kind.names)
            messagebox.showerror(self.texts(1001), self.texts(9004, wanted, self.game_dir), parent=self.root)
            return
        plan = core.plan_launch(self.game_dir, exe, name, kind, wine=self.settings.get("wine", "wine"),
                                terminal=self.settings.get("terminal", True))
        try:
            process = core.launch(plan)
        except OSError as e:
            messagebox.showerror(self.texts(1001), self.texts(1054, exe) + "\n" + self.texts(1055, e),
                                 parent=self.root)
            return
        self.settings["server"] = kind.key
        save_settings(self.settings)
        self.processes.append((process, name))
        self.set_status(self.texts(9008, plan.describe()))

    def _watch_servers(self):
        """A server started from here that ended at once (a bad folder, a missing DLL) said in the status line."""
        still = []
        for process, name in self.processes:
            code = process.poll()
            if code is None:
                still.append((process, name))
            elif code != 0:
                self.set_status(self.texts(9017, code, name))
        self.processes = still
        self.root.after(2000, self._watch_servers)

    # ------------------------------------------------------------------------------------------- the rest

    def set_status(self, text: str):
        self.status.configure(text=text)

    def edit_settings(self):
        SettingsDialog(self)

    def about(self):
        """Dialog 122."""
        version = self.texts(2011, *core.VERSION)
        messagebox.showinfo(self.texts(1002), "%s\n%s\n%s\n\n%s" % (
            TITLE, version, self.texts(2012), self.texts(9019)), parent=self.root)

    def close(self):
        """WM_CLOSE: the shown config saved (SL 0x0040c7e0)."""
        self.save_current()
        self.root.destroy()


class SettingsDialog(tk.Toplevel):
    """The launcher's own settings: the game folder, the port's server, Wine and the terminal off Windows."""

    def __init__(self, launcher: Launcher):
        super().__init__(launcher.root)
        self.launcher = launcher
        tx = launcher.texts
        s = launcher.settings
        self.title(tx(9005))
        self.transient(launcher.root)
        self.resizable(False, False)
        frame = ttk.Frame(self, padding=10)
        frame.pack(fill="both", expand=True)
        frame.columnconfigure(1, weight=1)
        self.dir_var = tk.StringVar(value=launcher.game_dir)
        self.exe_var = tk.StringVar(value=s.get("port_exe", ""))
        self.wine_var = tk.StringVar(value=s.get("wine", "wine"))
        self.terminal_var = tk.BooleanVar(value=s.get("terminal", True))
        ttk.Label(frame, text=tx(9009)).grid(row=0, column=0, sticky="w", pady=3)
        ttk.Entry(frame, textvariable=self.dir_var, width=50).grid(row=0, column=1, sticky="we", padx=6)
        ttk.Button(frame, text=tx(9010), command=self.browse_dir).grid(row=0, column=2)
        ttk.Label(frame, text=tx(9000)).grid(row=1, column=0, sticky="w", pady=3)
        ttk.Entry(frame, textvariable=self.exe_var, width=50).grid(row=1, column=1, sticky="we", padx=6)
        ttk.Button(frame, text=tx(9010), command=self.browse_exe).grid(row=1, column=2)
        ttk.Label(frame, text=tx(9011), foreground="gray").grid(row=2, column=1, sticky="w", padx=6)
        row = 3
        if not core.IS_WINDOWS:
            ttk.Label(frame, text=tx(9002)).grid(row=row, column=0, sticky="w", pady=3)
            ttk.Entry(frame, textvariable=self.wine_var, width=50).grid(row=row, column=1, sticky="we", padx=6)
            ttk.Checkbutton(frame, text=tx(9003), variable=self.terminal_var).grid(
                row=row + 1, column=1, sticky="w", padx=6, pady=3)
            row += 2
        buttons = ttk.Frame(frame)
        buttons.grid(row=row, column=0, columnspan=3, sticky="e", pady=(10, 0))
        ttk.Button(buttons, text="OK", command=self.ok).pack(side="left", padx=4)
        ttk.Button(buttons, text="Cancel", command=self.destroy).pack(side="left")
        self.bind("<Return>", lambda e: self.ok())
        self.bind("<Escape>", lambda e: self.destroy())
        self.grab_set()

    def browse_dir(self):
        folder = filedialog.askdirectory(parent=self, initialdir=self.dir_var.get() or None,
                                         title=self.launcher.texts(9006))
        if folder:
            self.dir_var.set(folder)

    def browse_exe(self):
        path = filedialog.askopenfilename(parent=self, initialdir=self.dir_var.get() or None)
        if path:
            self.exe_var.set(path)

    def ok(self):
        launcher, s = self.launcher, self.launcher.settings
        s["port_exe"] = self.exe_var.get().strip()
        s["wine"] = self.wine_var.get().strip() or "wine"
        s["terminal"] = bool(self.terminal_var.get())
        save_settings(s)
        folder = os.path.abspath(self.dir_var.get().strip()) if self.dir_var.get().strip() else ""
        self.destroy()
        if folder and os.path.normcase(folder) != os.path.normcase(launcher.game_dir):
            if not os.path.isdir(folder):
                messagebox.showerror(launcher.texts(1001), launcher.texts(1072), parent=launcher.root)
                return
            launcher.save_current()
            launcher.open_game_dir(folder)


# ----------------------------------------------------------------------------------------------------- main

def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=(__doc__ or "").split("\n\n")[0])
    ap.add_argument("--game-dir", help="the game's folder (with the dedicated servers and ServerConfigs)")
    args = ap.parse_args(argv)
    if core.IS_WINDOWS:
        try:
            import ctypes
            ctypes.windll.shcore.SetProcessDpiAwareness(1)
        except (AttributeError, OSError):
            pass
    settings = load_settings()
    root = tk.Tk()
    game_dir = find_game_dir(args.game_dir, settings)
    if not game_dir:
        root.withdraw()
        folder = filedialog.askdirectory(title=core.DEFAULT_TEXTS[9006])
        if not folder:
            return 1
        game_dir = os.path.abspath(folder)
        if not core.is_game_dir(game_dir):
            messagebox.showerror(TITLE, "%s\n%s\n%s" % (
                core.DEFAULT_TEXTS[1066],
                core.DEFAULT_TEXTS[1067] % ("HD2DS.exe", "HD2DS_SabreSquadron.exe"),
                core.DEFAULT_TEXTS[1068]))
            return 1
        root.deiconify()
    Launcher(root, game_dir, settings)
    root.mainloop()
    return 0


if __name__ == "__main__":
    sys.exit(main())
