@echo off
rem The controls' factory (game/control_factory.cpp) against the original executable's (factory_diff.cpp), MinGW; runs
rem factory_diff.exe ("factory_diff: N checks, 0 failures"). The intermediates go to %TEMP%.
set PATH=C:\nim-2.2.6\dist\mingw32\bin;%PATH%
cd /d %~dp0
set SRC=..\..\..\src
g++ -std=c++17 -faligned-new=8 -O1 -Wall -Wextra -Wno-unused-parameter -Wno-invalid-offsetof -msse2 -mfpmath=sse -DLS3D_API= -DRW_DATA_API= -Ifactory_include -I%SRC% -I..\collision -I..\interface factory_diff.cpp ..\collision\original_exe.cpp -Wl,--image-base=0x20000000 %SRC%\game\control.cpp %SRC%\common\c_str.cpp %SRC%\common\chunk.cpp -o "%TEMP%\factory_diff.exe" 2>&1
if errorlevel 1 exit /b 1
copy /y "%TEMP%\factory_diff.exe" factory_diff.exe >nul
"%TEMP%\factory_diff.exe"
