@echo off
rem Car part 1 on: the car actor (game/car*.cpp) against the original executable's (cr_diff.cpp, over vh_diff.cpp's rigs and
rem cmd_diff.cpp's world and logger), MinGW; runs cr_diff.exe ("cr_diff: N checks, 0 failures"). The game and the engine
rem the car reaches are logged on both sides (cr_calls.s and cr_calls.inc, from gen_cmd_calls.py cr: rerun it when the
rem link reports an undefined reference). The intermediates go to %TEMP%.
set PATH=C:\nim-2.2.6\dist\mingw32\bin;%PATH%
cd /d %~dp0
set SRC=..\..\..\src
g++ -std=c++17 -faligned-new=8 -O1 -Wall -Wextra -Wno-unused-parameter -Wno-invalid-offsetof -Wno-stringop-overread -msse2 -mfpmath=sse -DLS3D_API= -DRW_DATA_API= -I%SRC% -I..\collision -include cr_fakes.h cr_diff.cpp sc_globals.cpp ..\collision\original_exe.cpp -Wl,--image-base=0x20000000 %SRC%\script\script_compiler.cpp %SRC%\script\script_expression.cpp %SRC%\script\script_tables.cpp %SRC%\script\script_tables_lookup.cpp %SRC%\script\script.cpp %SRC%\script\script_vm.cpp %SRC%\script\script_functions.cpp %SRC%\script\actor_scripts.cpp %SRC%\game\vehicle.cpp %SRC%\game\improved_options.cpp %SRC%\game\vehicle_collide.cpp %SRC%\game\vehicle_damage.cpp %SRC%\game\vehicle_drive.cpp %SRC%\game\vehicle_drivetrain.cpp %SRC%\game\vehicle_effects.cpp %SRC%\game\vehicle_lamps.cpp %SRC%\game\vehicle_parts.cpp %SRC%\game\vehicle_setup.cpp %SRC%\game\vehicle_skid_marks.cpp %SRC%\game\vehicle_solve.cpp %SRC%\game\vehicle_sounds.cpp %SRC%\game\vehicle_start.cpp %SRC%\game\vehicle_state.cpp %SRC%\game\vehicle_update.cpp %SRC%\game\vehicle_wheels.cpp %SRC%\game\vehicle_params.cpp %SRC%\game\car_tables.cpp %SRC%\game\car.cpp %SRC%\game\car_callbacks.cpp %SRC%\game\car_effects.cpp %SRC%\game\car_hits.cpp %SRC%\game\car_marks.cpp %SRC%\game\car_mission.cpp %SRC%\game\car_net.cpp %SRC%\game\car_parts.cpp %SRC%\game\car_save.cpp %SRC%\game\car_seats.cpp %SRC%\game\car_update.cpp %SRC%\game\perf_timer.cpp %SRC%\common\c_str.cpp %SRC%\common\chunk.cpp cr_calls.s -o "%TEMP%\cr_diff.exe" 2>&1
if errorlevel 1 exit /b 1
copy /y "%TEMP%\cr_diff.exe" cr_diff.exe >nul
"%TEMP%\cr_diff.exe"
