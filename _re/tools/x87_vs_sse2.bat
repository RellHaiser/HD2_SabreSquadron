@echo off
rem Builds and runs x87_vs_sse2.cpp (32-bit MSVC, x87 code) in %TEMP%\x87_vs_sse2.
setlocal
set OUT=%TEMP%\x87_vs_sse2
if not exist "%OUT%" mkdir "%OUT%"
call "%~dp0cl32.bat" /nologo /O2 /arch:IA32 /fp:precise /EHsc /W3 "%~dp0x87_vs_sse2.cpp" /Fo"%OUT%\\" /Fe"%OUT%\x87_vs_sse2.exe" || exit /b 1
"%OUT%\x87_vs_sse2.exe"
