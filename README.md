<div align="center">

# HD2_SabreSquadron

**A decompilation of *Hidden & Dangerous 2: Sabre Squadron***

The game, its dedicated server and its engine as readable C++ that you can build and run,<br>
kept as close to the original as it can be.

[![Last commit](https://img.shields.io/github/last-commit/RellHaiser/HD2_SabreSquadron/main?style=flat-square)](https://github.com/RellHaiser/HD2_SabreSquadron/commits/main)
[![Issues](https://img.shields.io/github/issues/RellHaiser/HD2_SabreSquadron?style=flat-square)](https://github.com/RellHaiser/HD2_SabreSquadron/issues)
[![Pull requests](https://img.shields.io/github/issues-pr/RellHaiser/HD2_SabreSquadron?style=flat-square)](https://github.com/RellHaiser/HD2_SabreSquadron/pulls)
[![Remaster](https://img.shields.io/badge/remaster-OpenHD2-4B5320?style=flat-square&logo=github&logoColor=white)](https://github.com/RellHaiser/OpenHD2_game)

[![Functions](https://img.shields.io/badge/functions-10%2C777%20ported-2EA043?style=flat-square)](#status)
[![Test suites](https://img.shields.io/badge/test%20suites-246-2EA043?style=flat-square)](#how-it-is-checked)
![Windows](https://img.shields.io/badge/Windows-x86-0078D6?style=flat-square)
![C++17](https://img.shields.io/badge/C%2B%2B-17-00599C?style=flat-square&logo=cplusplus&logoColor=white)
![Visual Studio](https://img.shields.io/badge/Visual%20Studio-MSVC-5C2D91?style=flat-square)
![Needs the original game](https://img.shields.io/badge/needs-the%20original%20game-8B0000?style=flat-square)

[Status](#status) · [What is kept](#what-is-kept-and-what-is-not) · [Checks](#how-it-is-checked) · [Building](#building) · [Running](#running) · [Repository](#repository) · [Documentation](#documentation) · [Contributing](#contributing)

</div>

---

> [!TIP]
> **Looking for a remaster to play?** That is [OpenHD2](https://github.com/RellHaiser/OpenHD2_game): it is built on this
> code and adds widescreen, modern renderers, 64-bit and Linux builds, custom campaigns, mod support and more.

## About

*Hidden & Dangerous 2* is Illusion Softworks' squad shooter about the SAS in the Second World War. This repository has the
program of its expansion, *Sabre Squadron*, version 1.12, written again as C++ from the decompiled original.
It is for reading how the game works, for preserving it, and for building on.

It has no files of the game in it. To run what you build, you need your own copy of *Sabre Squadron*, for example from GOG
or Steam.

## Status

| The original | Its source here | State |
|---|---|---|
| **`HD2_SabreSquadron.exe`**<br>the game | [`src`](src) | Playable, alone and in multiplayer. 10,777 functions are ported, and no game logic is known to be missing |
| **`HD2DS_SabreSquadron.exe`**<br>the dedicated server | [`src`](src), [`hd2ds_sabresquadron`](hd2ds_sabresquadron/README.md) | Hosts games that the original's clients can join |
| **`LS3DF.dll`**<br>the LS3D engine | [`ls3df`](ls3df/README.md) | Complete. The game needs this one: it crashes with the original's |
| **`LS3DRF.dll`**<br>the server's engine | [`ls3drf`](ls3drf/README.md) | Complete |
| **`rw_data.dll`**<br>the game's archives | [`rw_data`](rw_data/README.md) | Complete, and works in place of the original's |
| **`IJoy.dll`**<br>joysticks | [`ijoy`](ijoy/README.md) | Complete, and works in place of the original's |

`setup.exe` and `ServerLauncher.exe` are not ported. What is still open is in the [run notes](_re/RUNNING.md) and under
"Port issues" in the [list of known bugs](docs/HD2_Known_Bugs_and_Quirks.md).

## What is kept, and what is not

- **The behaviour is the original's,** its oddities included. They are marked `Quirk kept` in the code.
- **Crashes and memory bugs are fixed,** each one marked `Fix:`. There are about 600.
- **The copy protection is left out.**
- **New features do not go here.** They belong in [OpenHD2](https://github.com/RellHaiser/OpenHD2_game).

The code follows the style of the original: `C_Class`, `S_Struct`, `m_member`. Functions have the original's address beside
them, first the game's and then the server's (`DS`), so that you can find them in a disassembler:

```cpp
void C_AirAttack::StartMission(bool server)             // 0x005e4090 (DS 0x00602aa0)
```

## How it is checked

- **The game:** 246 test suites run the port, most of them beside the original's own code, with the same input. They cover the AI,
  physics, vehicles, soldiers, scripts, menus, saved games and the network. More in [COVERAGE.md](_re/COVERAGE.md).
- **The server:** 193 of the suites pass against the original server too. Both servers were also run side by side with
  original clients on them. More in [DS_REVIEW.md](_re/DS_REVIEW.md).
- **The engines:** random operations on the original and the port must give the same results, and what the tests do not
  reach was read against the disassembly. More in the reviews of [LS3DF](_re/LS3DF_REVIEW.md) and
  [LS3DRF](_re/LS3DRF_REVIEW.md).
- **By playing:** every single player mission loads, and several were played to the end. It was also played in multiplayer with
  other people. More in [RUNNING.md](_re/RUNNING.md).

## Building

You need Windows, Visual Studio with the C++ x86 tools, Python 3, and the 32-bit `dlltool` of MinGW (for example from MSYS2's
`mingw32` packages). No game files are needed.

**The game,** from the repository's folder. The two DLLs come first, as the game links against them:

```bash
python ls3df/build.py
python _re/tools/build_rw_data.py
python _re/tools/build_game.py --copy "C:\path\to\the\game"
```

**The dedicated server** (after `build_rw_data.py`):

```bash
python ls3drf/build.py
python hd2ds_sabresquadron/build.py --copy "C:\path\to\the\game"
```

`--copy` puts `HD2_Port.exe` or `HD2DS_Port.exe` in that folder; the DLLs are in `build\msvc` of their own folders. After a
change in a header, add `--all`.

<details>
<summary><b>More about the builds</b></summary>

- **Floating point:** the game is built with x87 floats (`/arch:IA32`), because its math depends on them.
- **`--checked`** makes a slow build of the game that stops at wrong calls and stack overruns. Try it first when something goes wrong.
- **Quick checks:** `python _re/tools/build_check.py` compiles every source, and `python _re/tools/link_check.py` tries the link.
- **The joystick DLL:** `python ijoy/build.py` makes `ijoy\build\IJoy.dll`, and needs `dlltool` on the `PATH`. The game also works with
  the original's.
- **The icon** is read from an installed copy of the game (`ICON_SOURCE` in `build_game.py`). Without one the game has none, and works.
- **The tests:** `python _re/harness/run_suites.py --list` shows them and what each needs: MinGW, the unpacked game, the original
  executable.

</details>

## Running

1. **Copy the game's folder** and work in the copy.
2. **Put your build in it:** `HD2_Port.exe` and the port's `LS3DF.dll`. For the server, `HD2DS_Port.exe` and the port's
   `LS3DRF.dll`.
3. **Run** `HD2_Port.exe`, or the server with a configuration: `HD2DS_Port.exe -cmd -exec ServerConfigs\NAME.cfg`.

- **In a window:** start the game with `-window`.
- **Folder names:** avoid ` -c` and `-cmd` in them. The game looks for these switches anywhere in the command line, and starts
  as a console without a window.
- **After a crash,** `HD2_Port.RPT` beside the executable says where it was. The `.pdb` file of the build gives it the
  names. The next crash overwrites it.

## Repository

| Path | Contents |
|---|---|
| [`src/game`](src/game) | The game: actors, AI, physics, menus, sound |
| [`src/net`](src/net) | Multiplayer |
| [`src/script`](src/script) | The missions' script language |
| [`src/common`](src/common), [`src/ls3d`](src/ls3d) | Strings, files and settings; the engine's interfaces |
| [`src/tier1`](src/tier1) | A machine translation of the whole program, for reference. It is not built |
| [`hd2ds_sabresquadron`](hd2ds_sabresquadron/README.md) | What only the dedicated server has; the rest of it is `src` |
| [`ls3df`](ls3df/README.md), [`ls3drf`](ls3drf/README.md), [`rw_data`](rw_data/README.md), [`ijoy`](ijoy/README.md) | The DLLs. Their old repositories are archived: the source is here |
| [`_re`](_re) | The workshop: decompiled code, names, types, analysis and build tools, tests, notes |
| [`tools`](tools) | Tools for models and animations, and statistics |
| [`docs`](docs) | Documentation |

## Documentation

**The game and its files**

- [Mission scripting language](docs/HD2_Mission_Scripting_Language.md)
- [`.4ds` models and scenes](ls3df/docs/4ds_format.md), [`.5ds` animations](ls3df/docs/5ds_format.md) and
  [`.dta` archives](rw_data/docs/rw_data_functions.md)
- [Game data that is fixed in the code](docs/HD2_Hardcoded_Game_Data.md)
- Known bugs and quirks of [the game](docs/HD2_Known_Bugs_and_Quirks.md) and [the server](docs/HD2DS_Known_Bugs_and_Quirks.md)

**The port**

- [Working notes and conventions](_re/PROGRESS.md)
- [What was not ported, and why](_re/TRIAGE.md)
- [The engine's modules, quirks and fixes](ls3df/docs/porting_notes.md)

## Contributing

- **Where the port differs from the original:** open an [issue](https://github.com/RellHaiser/HD2_SabreSquadron/issues) or a pull
  request. Say how the original behaves, with an address or a way to see it, and add `HD2_Port.RPT` if it crashed.
- **Code:** pull requests go to `main`. Follow the style around you, keep the original's behaviour, and give new functions
  their address.
- **Improvements, new features and other systems** belong in [OpenHD2](https://github.com/RellHaiser/OpenHD2_game).

## Legal

This is an unofficial, non-commercial project for preservation and study. It is not affiliated with the developers or
publishers of *Hidden & Dangerous 2*. The game, its name and its content belong to their respective owners.
