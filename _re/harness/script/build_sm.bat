@echo off
rem Surface marks part 1: the footprints and blood pools (game/surface_marks.cpp) against the original
rem executable's (sm_diff.cpp, over cmd_diff.cpp's world and logger), MinGW; runs sm_diff.exe ("sm_diff: N checks,
rem 0 failures"). The game and the engine the marks reach are logged on both sides (sm_calls.s and sm_calls.inc,
rem from gen_cmd_calls.py sm: rerun it when the link reports an undefined reference). The intermediates go to %TEMP%.
set PATH=C:\nim-2.2.6\dist\mingw32\bin;%PATH%
cd /d %~dp0
set SRC=..\..\..\src
g++ -std=c++17 -faligned-new=8 -O1 -Wall -Wextra -Wno-unused-parameter -Wno-invalid-offsetof -Wno-stringop-overread -msse2 -mfpmath=sse -DLS3D_API= -DRW_DATA_API= -I%SRC% -I..\collision sm_diff.cpp sc_globals.cpp ..\collision\original_exe.cpp -Wl,--image-base=0x20000000 %SRC%\script\script_compiler.cpp %SRC%\script\script_expression.cpp %SRC%\script\script_tables.cpp %SRC%\script\script_tables_lookup.cpp %SRC%\script\script.cpp %SRC%\script\script_vm.cpp %SRC%\script\script_functions.cpp %SRC%\script\actor_scripts.cpp %SRC%\common\c_str.cpp %SRC%\common\chunk.cpp sm_calls.s -o "%TEMP%\sm_diff.exe" 2>&1
if errorlevel 1 exit /b 1
copy /y "%TEMP%\sm_diff.exe" sm_diff.exe >nul
"%TEMP%\sm_diff.exe"
