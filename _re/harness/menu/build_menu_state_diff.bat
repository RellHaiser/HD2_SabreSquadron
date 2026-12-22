@echo off
rem The menu states' base (game/menu_state.cpp, game_state.cpp) against the original executable's (menu_state_diff.cpp), MinGW; runs
rem menu_state_diff.exe ("menu_state_diff: N checks, 0 failures"). The intermediates go to %TEMP%.
set PATH=C:\nim-2.2.6\dist\mingw32\bin;%PATH%
cd /d %~dp0
set SRC=..\..\..\src
g++ -std=c++17 -faligned-new=8 -O1 -Wall -Wextra -Wno-unused-parameter -Wno-invalid-offsetof -msse2 -mfpmath=sse -DLS3D_API= -DRW_DATA_API= -I%SRC% -I..\collision -I..\interface menu_state_diff.cpp menu_globals.cpp ..\collision\original_exe.cpp -Wl,--image-base=0x20000000 %SRC%\game\control.cpp %SRC%\game\improved_options.cpp %SRC%\common\c_str.cpp %SRC%\common\chunk.cpp -o "%TEMP%\menu_state_diff.exe" 2>&1
if errorlevel 1 exit /b 1
copy /y "%TEMP%\menu_state_diff.exe" menu_state_diff.exe >nul
"%TEMP%\menu_state_diff.exe"
