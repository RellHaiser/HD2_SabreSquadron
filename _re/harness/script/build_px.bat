@echo off
rem Particles parts 1 to 3: the effect definitions and the particle, the emitter, the module (game/particles.cpp)
rem against the original executable's (px_diff.cpp, over cmd_diff.cpp's world and logger), MinGW; runs px_diff.exe
rem three times, part 1, part 2 (HD2_PX_PART=2) and part 3 (HD2_PX_PART=3), each printing "px_diff: ... N checks,
rem 0 failures".
rem The game and the engine the particles reach are logged on both sides (px_calls.s and px_calls.inc, from
rem gen_cmd_calls.py px: rerun it when the link reports an undefined reference). The intermediates go to %TEMP%.
set PATH=C:\nim-2.2.6\dist\mingw32\bin;%PATH%
cd /d %~dp0
set SRC=..\..\..\src
g++ -std=c++17 -faligned-new=8 -O1 -Wall -Wextra -Wno-unused-parameter -Wno-invalid-offsetof -Wno-stringop-overread -msse2 -mfpmath=sse -DLS3D_API= -DRW_DATA_API= -I%SRC% -I..\collision px_diff.cpp sc_globals.cpp ..\collision\original_exe.cpp -Wl,--image-base=0x20000000 %SRC%\script\script_compiler.cpp %SRC%\script\script_expression.cpp %SRC%\script\script_tables.cpp %SRC%\script\script_tables_lookup.cpp %SRC%\script\script.cpp %SRC%\script\script_vm.cpp %SRC%\script\script_functions.cpp %SRC%\script\actor_scripts.cpp %SRC%\common\c_str.cpp %SRC%\common\chunk.cpp %SRC%\common\color.cpp %SRC%\common\radix_sort.cpp px_calls.s -o "%TEMP%\px_diff.exe" 2>&1
if errorlevel 1 exit /b 1
copy /y "%TEMP%\px_diff.exe" px_diff.exe >nul
set HD2_PX_PART=1
"%TEMP%\px_diff.exe"
set PART1=%errorlevel%
set HD2_PX_PART=2
"%TEMP%\px_diff.exe"
set PART2=%errorlevel%
set HD2_PX_PART=3
"%TEMP%\px_diff.exe"
if errorlevel 1 exit /b 1
if not "%PART2%"=="0" exit /b 1
exit /b %PART1%
