@echo off
rem Car effects: the vehicles' particle effects and their emitter pool (game/car_effects.cpp) against the original
rem executable's (ce_diff.cpp, over cmd_diff.cpp's world and logger), MinGW; runs ce_diff.exe ("ce_diff: N checks,
rem 0 failures"). The engine the effects reach is logged on both sides (ce_calls.s and ce_calls.inc, from
rem gen_cmd_calls.py ce: rerun it when the link reports an undefined reference). The intermediates go to %TEMP%.
set PATH=C:\nim-2.2.6\dist\mingw32\bin;%PATH%
cd /d %~dp0
set SRC=..\..\..\src
g++ -std=c++17 -faligned-new=8 -O1 -Wall -Wextra -Wno-unused-parameter -Wno-invalid-offsetof -Wno-stringop-overread -msse2 -mfpmath=sse -DLS3D_API= -DRW_DATA_API= -I%SRC% -I..\collision ce_diff.cpp sc_globals.cpp ..\collision\original_exe.cpp -Wl,--image-base=0x20000000 %SRC%\script\script_compiler.cpp %SRC%\script\script_expression.cpp %SRC%\script\script_tables.cpp %SRC%\script\script_tables_lookup.cpp %SRC%\script\script.cpp %SRC%\script\script_vm.cpp %SRC%\script\script_functions.cpp %SRC%\script\actor_scripts.cpp %SRC%\common\c_str.cpp %SRC%\common\chunk.cpp ce_calls.s -o "%TEMP%\ce_diff.exe" 2>&1
if errorlevel 1 exit /b 1
copy /y "%TEMP%\ce_diff.exe" ce_diff.exe >nul
"%TEMP%\ce_diff.exe"
