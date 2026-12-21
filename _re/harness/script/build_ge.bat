@echo off
rem GEffects: the graphic effects module (game/geffects.cpp) against the original executable's (ge_diff.cpp, over
rem cmd_diff.cpp's world and logger), MinGW; runs ge_diff.exe twice (part 1, the module; part 2, HD2_GE_PART=2: the
rem shadows, face textures, uniforms and glass), each printing "ge_diff: ... N checks, 0 failures". The game and the
rem engine the module reaches are logged on both sides (ge_calls.s and ge_calls.inc, from gen_cmd_calls.py ge: rerun it
rem when the link reports an undefined reference); the model and shadow caches are both sides' own. The intermediates
rem go to %TEMP%.
set PATH=C:\nim-2.2.6\dist\mingw32\bin;%PATH%
cd /d %~dp0
set SRC=..\..\..\src
g++ -std=c++17 -faligned-new=8 -O1 -Wall -Wextra -Wno-unused-parameter -Wno-invalid-offsetof -Wno-stringop-overread -msse2 -mfpmath=sse -DLS3D_API= -DRW_DATA_API= -I%SRC% -I..\collision ge_diff.cpp sc_globals.cpp ..\collision\original_exe.cpp -Wl,--image-base=0x20000000 %SRC%\script\script_compiler.cpp %SRC%\script\script_expression.cpp %SRC%\script\script_tables.cpp %SRC%\script\script_tables_lookup.cpp %SRC%\script\script.cpp %SRC%\script\script_vm.cpp %SRC%\script\script_functions.cpp %SRC%\script\actor_scripts.cpp %SRC%\game\resource_cache.cpp %SRC%\game\improved_options.cpp %SRC%\common\c_str.cpp %SRC%\common\chunk.cpp ge_calls.s -o "%TEMP%\ge_diff.exe" 2>&1
if errorlevel 1 exit /b 1
copy /y "%TEMP%\ge_diff.exe" ge_diff.exe >nul
set HD2_GE_PART=1
"%TEMP%\ge_diff.exe"
set PART1=%errorlevel%
set HD2_GE_PART=2
"%TEMP%\ge_diff.exe"
if errorlevel 1 exit /b 1
exit /b %PART1%
