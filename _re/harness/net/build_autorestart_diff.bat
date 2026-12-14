@echo off
rem net/net_autorestart.cpp (the dedicated server's -autorestart) against the original dedicated server's
rem (autorestart_diff.cpp), MinGW; runs autorestart_diff.exe ("autorestart_diff: N checks, 0 failures"). The
rem intermediates go to %TEMP%.
set PATH=C:\nim-2.2.6\dist\mingw32\bin;%PATH%
cd /d %~dp0
set SRC=..\..\..\src
g++ -std=c++17 -faligned-new=8 -O1 -Wall -Wextra -Wno-unused-parameter -Wno-invalid-offsetof -msse2 -mfpmath=sse -DLS3D_API= -DRW_DATA_API= -I%SRC% -I..\collision autorestart_diff.cpp part_autorestart.cpp ..\collision\original_exe.cpp -Wl,--image-base=0x20000000 -o "%TEMP%\autorestart_diff.exe" 2>&1
if errorlevel 1 exit /b 1
copy /y "%TEMP%\autorestart_diff.exe" autorestart_diff.exe >nul
"%TEMP%\autorestart_diff.exe"
