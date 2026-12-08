@echo off
rem The menus' fonts (game/font.cpp) against the original executable's (font_diff.cpp), MinGW; runs
rem font_diff.exe ("font_diff: N checks, 0 failures"). The intermediates go to %TEMP%.
set PATH=C:\nim-2.2.6\dist\mingw32\bin;%PATH%
cd /d %~dp0
set SRC=..\..\..\src
g++ -std=c++17 -faligned-new=8 -O1 -Wall -Wextra -Wno-unused-parameter -Wno-invalid-offsetof -msse2 -mfpmath=sse -DLS3D_API= -DRW_DATA_API= -I%SRC% -I..\collision -I..\interface font_diff.cpp ..\collision\original_exe.cpp -Wl,--image-base=0x20000000 %SRC%\common\c_str.cpp %SRC%\common\chunk.cpp %SRC%\game\xml_node.cpp menu_globals.cpp -lgdi32 -o "%TEMP%\font_diff.exe" 2>&1
if errorlevel 1 exit /b 1
copy /y "%TEMP%\font_diff.exe" font_diff.exe >nul
"%TEMP%\font_diff.exe"
