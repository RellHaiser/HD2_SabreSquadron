@echo off
rem Clock part 1: the clocks (game/clock.cpp) against the original executable's (ck_diff.cpp, over cmd_diff.cpp's
rem world and logger), MinGW; runs ck_diff.exe ("ck_diff: N checks, 0 failures"). The game and the engine the clocks
rem reach are logged on both sides (ck_calls.s and ck_calls.inc, from gen_cmd_calls.py ck: rerun it when the link
rem reports an undefined reference). The intermediates go to %TEMP%.
set PATH=C:\nim-2.2.6\dist\mingw32\bin;%PATH%
cd /d %~dp0
set SRC=..\..\..\src
g++ -std=c++17 -faligned-new=8 -O1 -Wall -Wextra -Wno-unused-parameter -Wno-invalid-offsetof -Wno-stringop-overread -msse2 -mfpmath=sse -DLS3D_API= -DRW_DATA_API= -I%SRC% -I..\collision ck_diff.cpp sc_globals.cpp ..\collision\original_exe.cpp -Wl,--image-base=0x20000000 %SRC%\script\script_compiler.cpp %SRC%\script\script_expression.cpp %SRC%\script\script_tables.cpp %SRC%\script\script_tables_lookup.cpp %SRC%\script\script.cpp %SRC%\script\script_vm.cpp %SRC%\script\script_functions.cpp %SRC%\script\actor_scripts.cpp %SRC%\game\clock.cpp %SRC%\game\game_texts.cpp %SRC%\common\c_str.cpp %SRC%\common\chunk.cpp ck_calls.s -o "%TEMP%\ck_diff.exe" 2>&1
if errorlevel 1 exit /b 1
copy /y "%TEMP%\ck_diff.exe" ck_diff.exe >nul
"%TEMP%\ck_diff.exe"
