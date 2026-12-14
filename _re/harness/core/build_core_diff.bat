@echo off
rem The small core files (game/module.cpp, sound_table.cpp, resource_cache.cpp, actor.cpp, console.cpp, globals.cpp,
rem mp_text_ids.cpp) against the original executable's (core_diff.cpp), MinGW; runs core_diff.exe ("core_diff: N checks,
rem 0 failures"). The intermediates go to %TEMP%.
set PATH=C:\nim-2.2.6\dist\mingw32\bin;%PATH%
cd /d %~dp0
set SRC=..\..\..\src
g++ -std=c++17 -faligned-new=8 -O1 -Wall -Wextra -Wno-unused-parameter -Wno-invalid-offsetof -msse2 -mfpmath=sse -DLS3D_API= -DRW_DATA_API= -I%SRC% -I..\collision -I..\interface core_diff.cpp part_module.cpp part_sound_table.cpp part_resource_cache.cpp part_actor.cpp part_console.cpp part_globals.cpp part_mp_text_ids.cpp core_globals.cpp ..\collision\original_exe.cpp -Wl,--image-base=0x20000000 %SRC%\common\c_str.cpp %SRC%\common\chunk.cpp -o "%TEMP%\core_diff.exe" 2>&1
if errorlevel 1 exit /b 1
copy /y "%TEMP%\core_diff.exe" core_diff.exe >nul
"%TEMP%\core_diff.exe"
