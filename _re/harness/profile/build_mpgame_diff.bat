@echo off
rem The multiplayer game's set-up (game/mp_game_setup.cpp) against the original executable's (mpgame_diff.cpp), MinGW; the data
rem files in memory (profile_kit.inc); runs mpgame_diff.exe ("mpgame_diff: N checks, 0
rem failures"). The intermediates go to %TEMP%.
set PATH=C:\nim-2.2.6\dist\mingw32\bin;%PATH%
cd /d %~dp0
set SRC=..\..\..\src
g++ -std=c++17 -faligned-new=8 -O1 -Wall -Wextra -Wno-unused-parameter -Wno-invalid-offsetof -msse2 -mfpmath=sse -DLS3D_API= -DRW_DATA_API= -I%SRC% -I..\collision -I..\interface mpgame_diff.cpp part_mp_game_setup.cpp profile_globals.cpp ..\collision\original_exe.cpp -static-libstdc++ -Wl,--image-base=0x20000000 %SRC%\common\c_str.cpp %SRC%\common\chunk.cpp %SRC%\game\xml_node.cpp %SRC%\net\bitstream.cpp -o "%TEMP%\mpgame_diff.exe" 2>&1
if errorlevel 1 exit /b 1
copy /y "%TEMP%\mpgame_diff.exe" mpgame_diff.exe >nul
"%TEMP%\mpgame_diff.exe"
