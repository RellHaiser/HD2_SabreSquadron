# The shared build toolchain

This is decision 6 of the 64-bit plan (`docs/Cross_Platform_64bit_Plan.md`). The existing Python build scripts
stay, but they share one toolchain module and one data file, so that a later move to CMake + Ninja is cheap.

| File | What it is |
|---|---|
| `targets.json` | Each target's sources, include directories, defines, flags per compiler family, dependencies and outputs. |
| `toolchain.py` | Finds and drives the compilers: MSVC x86 and x64 (via `vcvars32.bat` / `vcvars64.bat`), clang-cl, GCC, Clang and Apple Clang. It expands `targets.json` into command lines. |
| `gen_cmake.py` | Writes a `CMakeLists.txt` from `targets.json`. |

These scripts use the toolchain module:

| Script | Target in `targets.json` | Other toolchains |
|---|---|---|
| `_re/tools/build_game.py` | `game` | MSVC x64, GCC and Clang link (the gnu family against the engine's and rw_data's shared libraries: each library's `gnu_lib` in `targets.json`); clang-cl compiles only |
| `hd2ds_sabresquadron/build.py` | `dedicated_server` (inherits `game`) | the same, with LS3DRF |
| `_re/tools/build_rw_data.py` | `rw_data` | compile only |
| `_re/tools/build_check.py` | `src_check` | the gnu family checks syntax only |
| `_re/tools/link_check.py` | `src_check` (its link) | MSVC x86 only |
| `ijoy/build.py` | `ijoy`, `ijoy_compare` | MSVC x86 only (MSVC vtables, DirectInput 7) |

`ls3df/build.py` and `ls3drf/build.py` keep their own toolchain code for now. `targets.json` lists both
as external libraries: their import libraries and how they are built. Their `gcc` target builds the
POSIX shared library; the CI's Ubuntu, macOS and FreeBSD jobs run it, with the SDL3, OpenAL Soft and
FFmpeg headers that `engine_headers.sh` fetches (the versions the Windows build ships; headers only,
since the engine loads those libraries at run time).

## Using it

The default of every script is unchanged: the 32-bit MSVC x87 reference build, with byte-for-byte the
same `cl` and `link` command lines as before the move. Two options choose another compiler:

- `--toolchain msvc|clang-cl|gcc|clang|apple-clang`. The default is `msvc` on Windows, `gcc` on Linux,
  `clang` on FreeBSD, and `apple-clang` on macOS. `$CXX` overrides the gnu family's driver, and
  `$CLANG_CL` overrides clang-cl's.
- `--arch x86|x64|arm64`. The default is `x86` with the msvc family, and the host's architecture otherwise.

For example:

```bash
python _re/tools/build_game.py --arch x64
```

```bash
python _re/tools/build_check.py src/game --toolchain clang-cl
```

```bash
python _re/tools/build_game.py --toolchain gcc --arch x64
```

Every build other than MSVC x86 compiles only, into its own folder (`%TEMP%\hd2_game_msvc_x64`, `/tmp/hd2_game_gcc_x64`
and so on), so its objects never mix with the reference build's. The game is not yet 64-bit clean, and
not yet portable (work streams B and D), so these builds are expected to fail until those streams land.
Their errors are the backlog.

The gnu family always gets the common flags of the plan, `-fno-strict-aliasing -fsigned-char
-ffp-contract=off -fwrapv` (`families.gnu.common` in `targets.json`). clang-cl gets the same flags through
`/clang:`.

## targets.json

Flags are templates, one per compiler family: `msvc` covers cl and clang-cl, and `gnu` covers GCC, Clang
and Apple Clang. Placeholders in them are filled in at build time:

- `{defines}`, `{late_defines}` and `{config_defines}` become `/D…` or `-D…`.
- `{includes}` becomes `/I"…"` or `-I…`.
- `{arch}` becomes the family's architecture flags, for example `/arch:IA32` for MSVC x86.
- `{common}` becomes the common non-MSVC flags.
- `{options}` becomes the flags of script options, such as `--coverage`.
- Any other `{name}` comes from the chosen configuration (`release`, `checked`, `debug`).

The order of the msvc templates is the order the reference command lines always had. Keep it, so the
32-bit binaries do not change. To check a change to the data or the module, dump the command lines that
the scripts would run before and after it (patch `subprocess.run` to record instead of running) and
compare them.

## Generating a CMake build

```bash
python tools/build/gen_cmake.py -o CMakeLists.txt
```

```bash
cmake -G Ninja -B build/cmake -DCMAKE_BUILD_TYPE=Release
```

The generator turns each target into an `add_executable` or `add_library`, with the following:

- its source list, expanded from `targets.json`
- `target_include_directories` and `target_compile_definitions`
- the template's literal flags, under `if(MSVC)` or `if(NOT MSVC)`
- per-configuration flags as `$<CONFIG:…>` expressions
- `/arch:IA32` or `-m32` only for 32-bit builds

LS3DF and LS3DRF become imported libraries. The boundary checks stay standalone Python scripts, which
CMake runs as custom targets (`link_check` is the example).

The result configures with Visual Studio's CMake and Ninja. It is a starting point, not the reference:
CMake adds release flags of its own, so its 32-bit binaries are not the scripts' binaries. If the project
moves to CMake, regenerate the file from `targets.json` and compare the command lines that
`ninja -t commands` prints against the reference until they match. Then `CMakeLists.txt` can become the
source and `targets.json` can be retired.

## CI

`.github/workflows/build.yml` runs these jobs. None of them needs game files.

| Job | Runner | What it does |
|---|---|---|
| Windows x86 MSVC (required) | `windows-2025` | Builds rw_data.dll (compile and link), compiles the game and the dedicated server, runs the compile check, and builds IJoy.dll. IJoy may fail, because it needs a MinGW `dlltool` that targets i386. |
| Windows x64 MSVC | `windows-2025` | rw_data, game and server with `--arch x64`. Compile only, may fail. |
| Ubuntu x86_64 GCC and Clang, Ubuntu arm64 GCC, macOS arm64 Apple Clang | `ubuntu-24.04`, `ubuntu-24.04-arm`, `macos-15` | Syntax check, then rw_data, game and server. Compile only, may fail. |
| FreeBSD x86_64 Clang | `vmactions/freebsd-vm` on `ubuntu-24.04` | The same four steps in a FreeBSD VM. Compile only, may fail. |

The game and the server are compiled there but not linked (`--compile-only`): their link needs the engines'
shared libraries with rw_data and Vorbis resolved, which CI does not build yet.
