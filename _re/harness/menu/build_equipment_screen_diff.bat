@echo off
rem The campaign's equipment screen (game/equipment_screen.cpp) against the original executable's (equipment_screen_diff.cpp), MinGW; runs
rem equipment_screen_diff.exe ("equipment_screen_diff: N checks, 0 failures"). The intermediates go to %TEMP%.
set PATH=C:\nim-2.2.6\dist\mingw32\bin;%PATH%
cd /d %~dp0
set SRC=..\..\..\src
g++ -std=c++17 -faligned-new=8 -O1 -Wall -Wextra -Wno-unused-parameter -Wno-invalid-offsetof -msse2 -mfpmath=sse -DLS3D_API= -DRW_DATA_API= -I%SRC% -I..\collision -I..\interface equipment_screen_diff.cpp part_equipment_screen.cpp part_equipment_panel.cpp part_store_list.cpp %SRC%\game\profile_squad.cpp ..\collision\original_exe.cpp -Wl,--image-base=0x20000000 %SRC%\common\c_str.cpp %SRC%\common\chunk.cpp %SRC%\game\game_state.cpp %SRC%\game\screen.cpp %SRC%\game\control.cpp menu_globals.cpp -o "%TEMP%\equipment_screen_diff.exe" 2>&1
if errorlevel 1 exit /b 1
copy /y "%TEMP%\equipment_screen_diff.exe" equipment_screen_diff.exe >nul
"%TEMP%\equipment_screen_diff.exe"
