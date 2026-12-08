@echo off
rem The running game (game/game.cpp, game_rounds.cpp) against the original executable's (game_diff.cpp), MinGW; runs
rem game_diff.exe ("game_diff: N checks, 0 failures"). The intermediates go to %TEMP%.
set PATH=C:\nim-2.2.6\dist\mingw32\bin;%PATH%
cd /d %~dp0
set SRC=..\..\..\src
g++ -std=c++17 -faligned-new=8 -O1 -Wall -Wextra -Wno-unused-parameter -Wno-invalid-offsetof -msse2 -mfpmath=sse -DLS3D_API= -DRW_DATA_API= -I%SRC% -I..\collision -I..\interface game_diff.cpp part_game.cpp part_game_rounds.cpp game_globals.cpp ..\collision\original_exe.cpp -Wl,--image-base=0x20000000 %SRC%\common\c_str.cpp %SRC%\game\game_state.cpp -o "%TEMP%\game_diff.exe" 2>&1
if errorlevel 1 exit /b 1
copy /y "%TEMP%\game_diff.exe" game_diff.exe >nul
"%TEMP%\game_diff.exe"
