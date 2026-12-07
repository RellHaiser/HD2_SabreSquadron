@echo off
rem The game profile (game/profile.cpp) against the original executable's (gprofile_diff.cpp), MinGW; the chunks
rem real on both sides over data files in memory (profile_kit.inc); runs gprofile_diff.exe ("gprofile_diff: N checks, 0
rem failures"). The intermediates go to %TEMP%.
set PATH=C:\nim-2.2.6\dist\mingw32\bin;%PATH%
cd /d %~dp0
set SRC=..\..\..\src
g++ -std=c++17 -faligned-new=8 -O1 -Wall -Wextra -Wno-unused-parameter -Wno-invalid-offsetof -msse2 -mfpmath=sse -DLS3D_API= -DRW_DATA_API= -I%SRC% -I..\collision -I..\interface gprofile_diff.cpp ..\collision\original_exe.cpp -Wl,--image-base=0x20000000 %SRC%\common\c_str.cpp %SRC%\common\chunk.cpp -o "%TEMP%\gprofile_diff.exe" 2>&1
if errorlevel 1 exit /b 1
copy /y "%TEMP%\gprofile_diff.exe" gprofile_diff.exe >nul
"%TEMP%\gprofile_diff.exe"
