@echo off
rem Pike part 1: the pikes (game/pike.cpp) against the original executable's (pk_diff.cpp, over cmd_diff.cpp's world
rem and logger), MinGW; runs pk_diff.exe ("pk_diff: N checks, 0 failures"). The game and the engine the pikes reach are
rem logged on both sides (pk_calls.s and pk_calls.inc, from gen_cmd_calls.py pk: rerun it when the link reports an
rem undefined reference). The intermediates go to %TEMP%.
set PATH=C:\nim-2.2.6\dist\mingw32\bin;%PATH%
cd /d %~dp0
set SRC=..\..\..\src
g++ -std=c++17 -faligned-new=8 -O1 -Wall -Wextra -Wno-unused-parameter -Wno-invalid-offsetof -Wno-stringop-overread -msse2 -mfpmath=sse -DLS3D_API= -DRW_DATA_API= -I%SRC% -I..\collision pk_diff.cpp sc_globals.cpp ..\collision\original_exe.cpp -Wl,--image-base=0x20000000 %SRC%\script\script_compiler.cpp %SRC%\script\script_expression.cpp %SRC%\script\script_tables.cpp %SRC%\script\script_tables_lookup.cpp %SRC%\script\script.cpp %SRC%\script\script_vm.cpp %SRC%\script\script_functions.cpp %SRC%\script\actor_scripts.cpp %SRC%\game\pike.cpp %SRC%\common\c_str.cpp %SRC%\common\chunk.cpp pk_calls.s -o "%TEMP%\pk_diff.exe" 2>&1
if errorlevel 1 exit /b 1
copy /y "%TEMP%\pk_diff.exe" pk_diff.exe >nul
"%TEMP%\pk_diff.exe"
