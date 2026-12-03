@echo off
rem MP zone part 1: the multiplayer zones (game/mp_zone.cpp) against the original executable's (mz_diff.cpp, over
rem cmd_diff.cpp's world and logger), MinGW; runs mz_diff.exe ("mz_diff: N checks, 0 failures"). The game and the
rem engine the zones reach (the humans, the network game, the flags) are logged on both sides (mz_calls.s and
rem mz_calls.inc, from gen_cmd_calls.py mz: rerun it when the link reports an undefined reference). The intermediates go
rem to %TEMP%.
set PATH=C:\nim-2.2.6\dist\mingw32\bin;%PATH%
cd /d %~dp0
set SRC=..\..\..\src
g++ -std=c++17 -faligned-new=8 -O1 -Wall -Wextra -Wno-unused-parameter -Wno-invalid-offsetof -Wno-stringop-overread -msse2 -mfpmath=sse -DLS3D_API= -DRW_DATA_API= -I%SRC% -I..\collision mz_diff.cpp sc_globals.cpp ..\collision\original_exe.cpp -Wl,--image-base=0x20000000 %SRC%\script\script_compiler.cpp %SRC%\script\script_expression.cpp %SRC%\script\script_tables.cpp %SRC%\script\script_tables_lookup.cpp %SRC%\script\script.cpp %SRC%\script\script_vm.cpp %SRC%\script\script_functions.cpp %SRC%\script\actor_scripts.cpp %SRC%\game\mp_zone.cpp %SRC%\game\resource_cache.cpp %SRC%\common\c_str.cpp %SRC%\common\chunk.cpp mz_calls.s -o "%TEMP%\mz_diff.exe" 2>&1
if errorlevel 1 exit /b 1
copy /y "%TEMP%\mz_diff.exe" mz_diff.exe >nul
"%TEMP%\mz_diff.exe"
