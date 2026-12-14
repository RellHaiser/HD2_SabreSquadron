@echo off
rem The last small files (game/lightmap_groups.cpp, mesh_player.cpp, tshift.cpp, car_tables.cpp, perf_timer.cpp,
rem common/config_file.cpp, os_files.cpp, color.cpp) against the original executable's (small_diff.cpp), MinGW; runs
rem small_diff.exe ("small_diff: N checks, 0 failures"). The intermediates go to %TEMP%.
set PATH=C:\nim-2.2.6\dist\mingw32\bin;%PATH%
cd /d %~dp0
set SRC=..\..\..\src
g++ -std=c++17 -faligned-new=8 -O1 -Wall -Wextra -Wno-unused-parameter -Wno-invalid-offsetof -msse2 -mfpmath=sse -DLS3D_API= -DRW_DATA_API= -I%SRC% -I..\collision -I..\interface small_diff.cpp part_lightmap_groups.cpp part_mesh_player.cpp part_tshift.cpp part_car_tables.cpp part_perf_timer.cpp part_config_file.cpp part_os_files.cpp part_color.cpp part_copy_protection.cpp ..\collision\original_exe.cpp -Wl,--image-base=0x20000000 %SRC%\common\c_str.cpp %SRC%\common\chunk.cpp %SRC%\game\module.cpp -o "%TEMP%\small_diff.exe" 2>&1
if errorlevel 1 exit /b 1
copy /y "%TEMP%\small_diff.exe" small_diff.exe >nul
"%TEMP%\small_diff.exe"
