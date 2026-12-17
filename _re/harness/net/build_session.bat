@echo off
rem The network game's DirectPlay session (part 10d-iv: netgame_test.cpp built with -DNET_SESSION_TEST; COM
rem faked), MinGW; runs netsession_test.exe ("netgame: N checks, 0 failures"). The intermediates go to %TEMP% (the tree is synced).
rem NET_TRANSPORT_NATIVE=0: the session transport is DirectPlay 8 only (the 32-bit build's), in 64-bit and POSIX builds too.
set PATH=C:\nim-2.2.6\dist\mingw32\bin;%PATH%
cd /d %~dp0
set SRC=..\..\..\src
g++ -std=c++17 -O1 -Wall -Wextra -Wno-unused-parameter -Wno-invalid-offsetof -msse2 -mfpmath=sse -DLS3D_API= -DRW_DATA_API= -DNET_TRANSPORT_NATIVE=0 -I%SRC% -DNET_SESSION_TEST netgame_test.cpp netgame_globals.cpp %SRC%\net\net_game.cpp %SRC%\net\net_players.cpp %SRC%\net\net_search.cpp %SRC%\net\net_session.cpp %SRC%\net\transport_dplay8.cpp %SRC%\net\transport_dplay8_setup.cpp %SRC%\net\net_voice.cpp %SRC%\net\net_com.cpp %SRC%\net\bitstream.cpp %SRC%\net\net_track.cpp %SRC%\net\net_object.cpp %SRC%\net\net_channel.cpp %SRC%\net\net_socket.cpp %SRC%\net\net_transport.cpp perf_fake.cpp %SRC%\common\c_str.cpp -lws2_32 -lwinmm -lole32 -o "%TEMP%\netsession_test.exe" || exit /b 1
copy /y "%TEMP%\netsession_test.exe" netsession_test.exe >nul
"%TEMP%\netsession_test.exe"
