# HD2DS Sabre Squadron port: known bugs and quirks

As of 10 December 2026.

## Scope and classification

This is the list of bugs and oddities in the Sabre Squadron dedicated server that a modernization pass could fix, drawn from the port as of commit `f847a5ff` (Server review part 4a). The port reproduces the original's behaviour by design, so most items below are present in both the original and the port. Fixes are meant for a separate branch or repository; this repository's main branch keeps the original's behaviour, bugs included.

**What was reviewed.** The original is `HD2DS_SabreSquadron.exe` v1.12 (5,214,242 bytes, SHA-1 `8974c911…b4c9`, built 18 October 2004). The port builds it as `HD2DS_Port.exe` from the game's shared `src/` with `HD2_DEDICATED` defined, the stand-ins in `hd2ds_sabresquadron/src/*_ds.cpp`, and the server engine `LS3DRF.dll` from `ls3drf/`. About 89% of the server's own game functions are ported.

**Sources.** The port's in-code markers (`Quirk kept` for preserved oddities, `Fix:` for crash and memory bugs already fixed), the dedicated server review (`_re/DS_REVIEW.md`, `_re/DS_INVENTORY.md`), the run notes (`_re/RUNNING.md`) and the source itself. Items in client-only files, or in code the server never runs (rendering, HUD, menus, sound, input), are left out.

**Classes used below.**

| Class | Meaning | Default action |
| --- | --- | --- |
| Original bug | Wrong result, crash risk, uninitialised read or desync in the 2004 code | Fix, behind a compatibility check where clients can see it |
| Original bug, already fixed | Crash or memory bug the port fixes (`Fix:`) without changing play | Keep the fix; listed for completeness |
| Quirk | Odd but behaviour-defining; maps, players or original clients may rely on it | Preserve by default; gate any change behind a server option |
| Port gap | Unported, untested or approximated in the port's server build | Finish before relying on the port in production |

**Severity.** High: crash, remote-triggerable fault or desync on a public server. Medium: wrong game result players notice. Low: cosmetic, admin-facing or unreachable in normal play.

## Summary

The most urgent problems are in network trust: six original bugs (N1-N6) let any connected client, or a single forged datagram, run console commands, pass votes, hijack another player's traffic or crash the server. They are present in the original server and reproduced by the port.

| Area | IDs | High | Medium | Low | Default action |
| --- | --- | ---: | ---: | ---: | --- |
| Network trust | N1-N12 | 6 | 4 | 2 | Fix first; wire format unchanged |
| Server process and administration | S1-S9 | 1 | 6 | 2 | Fix |
| Simulation and game logic | B1-B20 | 0 | 9 | 11 | Fix behind a server option |
| Port gaps | G1-G11 | 0 | 6 | 5 | Finish verification |
| Behaviour-defining quirks | Q1-Q24 | | | | Preserve; gate changes |
| Original bugs already fixed by the port | 409 `Fix:` sites | | | | Keep the fixes |

## Original bugs still present in the port

The server trusts its clients far more than a public server should: any client can run console commands and index the player table with numbers it chooses. These and the simulation bugs below are in the 2004 server and are reproduced as-is by the port.

### Network trust (remote-triggerable)

N1, N2 and N5 were checked against the original's `C_GameApp::HandleServerCommand` (client 0x00727bd0, server DS 0x0077fe80) in Ghidra; the port's `net_commands.cpp` matches it. Messages reach the handler through `C_NetGame::DispatchNetMessage` with no sender attached, so nothing upstream can filter them.

| ID | Where | What happens | Severity |
| --- | --- | --- | --- |
| N1 | `net/net_commands.cpp:255` (game command 8) | Any client can send "an admin's console command". The server executes it with `C_CommandProcessor::Execute` without checking the sender's admin flag: `quit`, `kickplayer`, `exec`, `adminpass`, `password` and the rest. The only check is in the sending client. | High |
| N2 | `net/net_commands.cpp:113-270` (commands 0-7, 9) | The sender's connection is dropped on receipt (`net_game.cpp:372`), and the player slot comes from the message body: a client can suicide, change team, chat or log in as any other slot. Slots from commands 0-3 and 5 are 32 bits and unchecked; chat (command 3) writes `activityTime` at the chosen index, an out-of-bounds write. | High |
| N3 | `net/bitstream.cpp:44`, `:91`; `net/net_channel.cpp:61`; `net/net_transport.cpp:196` | One datagram can crash the server. A packet's size is a signed 16-bit field, unchecked, and copied with `memcpy` past the receive buffer (a negative size becomes about 4 GB). Its 2-bit channel index can be 3, past the 3-entry `m_channels`, giving a virtual call through garbage. `ReadBits` never checks capacity. | High |
| N4 | `net/net_transport.cpp:357` | A datagram is matched to a connection by its 8-bit connection id alone, and the connection's address and port are then replaced by the sender's. Anyone can inject packets for, or redirect, a connected player. | High |
| N5 | `net/net_commands.cpp:274`; `net/net_game.cpp:87-131` (votes) | The vote kind is 7 bits and not limited to the votable commands, so any keyword can be voted, and values past the table read beyond it. `CountYes` adds one per message, not per player, so one client can pass any vote, which then runs through `Execute`. | High |
| N6 | `human_controller.cpp:1008` and siblings (`ExecuteCommand`) | A client-supplied actor id is `static_cast` to `C_Door`, `C_Car` or `C_DocumentPlace` without a type check. The port fixed the null case only. | High |
| N7 | `game/mp_settings.cpp:19`; `net/net_commands.cpp:239` (command 7) | The default admin password is the constant `"\x01\x02\x03"`: a crafted client gets admin on any server where `adminpass` was never set. Wrong passwords cost nothing (no limit, no delay). Largely moot while N1 stands. | Medium |
| N8 | `net/net_messages.cpp:378`, `:421`, `:455` | Unauthenticated enum queries read `*query->request` without checking its size. Join requests use the name (0x34 bytes) and password (0x14 bytes) unterminated with `strcpy` and `strcmp`. Not run. | Medium |
| N9 | `net/net_search.cpp:308-338`, `:448-489` (CD-key socket, port + 2) | Under 4 bytes received gives a negative length, so the checksum is read before the buffer; the 256-byte packet is not terminated before `strstr`; spoofed `c:` packets can fill all 100 query slots and block real key checks. | Medium |
| N10 | `net/gamespy_gcd.cpp:226-251` | `uok`, `unok`, `ison` and `ucount` answers are accepted from any address. With a 14-bit session key anyone can approve or kick a player's key check. From the GameSpy SDK. | Medium |
| N11 | `car.h:196`, `car.h:241` (`CAR_MSG_PART`, `CAR_MSG_WHEEL`) | Health is written signed and read unsigned; a negative value desynchronises the stream. Latent: `Hit` clamps to 0 first. | Low |
| N12 | `net/gamespy_util.cpp:577` (`AppendBucket`) | The text grows once to twice its size, however much is needed, then is `sprintf`ed into: a heap overflow. No caller found, so latent. | Low |

Server messages carry no length prefix, so any handler that reads too much or too little desynchronises the rest of the packet. `C_TemporaryActorsList` drops the rest of a packet for a missing actor on the server (`actors_module.cpp:892`) and leaves the message unread on clients (`:873`). The port's guard on module ids (`module.cpp:57`) is the only framing check it has added. Replication data from clients (`net_game.cpp:446`) has not been reviewed.

### Server process and administration

| ID | Where | What happens | Severity |
| --- | --- | --- | --- |
| S1 | `net/net_autorestart.cpp:141` | The watchdog restarts with `-exec DServer_%5d.txt`, but `Host` writes `XDServer_<port>.txt` (the original's `%D` prints `D`). The restarted server hosts nothing and takes no mutex, so a new one starts every 10 s. It also uses the default port, not the session's. Seen running the original. | High |
| S2 | `net/net_console_commands.cpp:563`, `:458` | `listobjectives` and `restart` call `GetGame()` with no null check: typed at the empty console before hosting, they crash the server. | Medium |
| S3 | `net/net_console_commands.cpp:660` | The result of `Host` is ignored (for example when the port is taken); the state moves on to the next map anyway. | Medium |
| S4 | `net/net_game.cpp:563` | A player's `highPings` count never resets: any three over-limit samples in a session kick them, and `KickPlayer` repeats every 3 s afterwards. | Medium |
| S5 | `net/net_console_commands.cpp:535`; `game/app.cpp:545` | `maxfreq` is not clamped. A negative value makes 100 ms frames with a negative time delta; above 1000 it busy-loops at time-critical priority. `maxinactivity * 1000` can overflow. | Medium |
| S6 | `net/net_console_commands.cpp:228`, `:348`; `net/net_session.cpp:198` | The console tokenizer steps past the end of a string after an unclosed `"` and copies tokens unbounded into a 0x200-byte buffer. `sessionname` and session entries longer than 50 characters overflow with `strcpy`. | Medium |
| S7 | `game/app.cpp:707` | The server turns off the user's system-wide Sticky Keys hotkey and restores it only on a clean exit; a crash leaves it off. | Low |
| S8 | `net/net_create.cpp:26`; `net/net_firewall.cpp:258` | `NetFirewallAvailable` tests `major == 5 \|\| minor == 1`, true on Windows 7 too, and uses the XP firewall API, which does nothing on Windows 8 and later. Ports above 32767 are never unmapped; removal covers only the first connection. | Low |
| S9 | `net/net_messages.cpp:391-433`; `net/net_search.cpp:446-532` | An internet game admits only players whose CD key GameSpy validated. The validation server is gone (Q23), and Steam and GOG copies share keys, so two such players are refused as "CD Key in use". | Medium |

### Simulation and game-logic bugs

All are marked `Quirk kept` in the source and reach the server build. Fix risk is whether a fix changes what players see or breaks play with original clients.

| ID | Where | What happens | Severity | Fix risk |
| --- | --- | --- | --- | --- |
| B1 | `item_actor.cpp:259` | `!IsClient()` is always true on the server, so a dropped item's body is stepped in both `Tick` and `Update`: twice per frame, against once on clients. | Medium | Medium |
| B2 | `car_net.cpp:570` | One `static` 300 ms timer is shared by every car's `CarNetWriteState`. With several cars, only the first after each tick sends wheel slide, gear, steering and revs. | Medium | Low |
| B3 | `car_net.cpp:509` | For a client-driven car the server passes frame milliseconds to `UpdateWheelContacts`, which expects seconds. | Medium | Medium |
| B4 | `vehicle_solve.cpp:646` | Steering towards a point passes `timeDelta * 1000`: AI and scripted vehicles ease their steering 1000 times too fast. | Medium | Medium |
| B5 | `rigid_body_step.cpp:443` | `StepBox` compares the squared move with the unsquared skin, so moves up to the square root of the skin reuse last step's contact planes. | Medium | Medium |
| B6 | `sight.cpp:682`, `:737` | A frame that is not a human or dog registers a null sight target. Observers then get no record for that target or any registered after it. | Medium | Medium |
| B7 | `melee_tracker_ai.cpp:1354` | Dog target score `(1e6 - d) + d` is about 1e6 for everyone, so the first live candidate wins, not the nearest. | Low | Medium |
| B8 | `melee_tracker_movement.cpp:483` | `QueuePopBack` can leave the write index at -1; `GetSeqAnimA/B/C` then read `m_queue[-1]`. | Medium | Low |
| B9 | `melee_tracker.cpp:296` | `m_lastFrameTime` starts at 0, so the first move divides by zero: infinite velocity for one frame, which can spread as NaN. | Medium | Low |
| B10 | `melee_tracker.cpp:1306` | New heard-sound sightings are stamped in milliseconds, refreshed ones in microsecond-counter units; age tests mix the two. | Low | Low |
| B11 | `junkers88.cpp:557` | When the left blades fall the right engine's damage part is moved, and the reverse; part counts follow the wrong engine. | Low | Medium |
| B12 | `air_attack.h:52` | `SetTarget` on a shot-down plane puts it back into run state 2 with no target. | Medium | Medium |
| B13 | `vehicle_start.cpp:376` | Tyre type 0 never gets its surface-table lookup (`tyreIndex > 0`), so its grip is wrong on every surface. | Low | Medium |
| B14 | `car_mission.cpp:262` | After a restart, a client's car is solid even when the server has `allowVehicles` = 0: client and server collision differ. | Low | Low |
| B15 | `static_weapon.cpp:375` | `UpdateVolume` stores an unscaled radius; only `StartMission` scales it. | Low | Low |
| B16 | `seat_weapon.cpp:1026` | `ShowReload` starts the reload whatever `m_item->Reload` returns. | Low | Medium |
| B17 | `vehicle.cpp:445` | `ApplyParams` with min speed above max multiplies stored km/h values by 3.6 a second time. | Low | Low |
| B18 | `car_tables.cpp:66` | `FillCarSurfaces` never resets material 255, so it keeps the previous map's value. | Low | Low |
| B19 | `submarine.h:63` | `LeaveSeat` returns null instead of the occupant (the seat is emptied first). | Low | Low |
| B20 | `xml_node.cpp:170` | An empty `""` attribute fails to parse; used by the multiplayer map XML in `mp_game_setup.cpp`. | Low | Low |

Map-data parsing has a family of the same shape: in ten actor `ReadProperties` parsers an unknown chunk is entered and never left, and `mp_zone.cpp:115`, `submarine.cpp:220` and `train.cpp:259` keep stale values when a read fails. Shipped maps are fine; modded or damaged maps misparse.

The mission script engine's own original bugs (compiler C1-C15, expressions E1-E10, interpreter R1-R17, commands K1-K10) run on the server too and are catalogued in [HD2_Mission_Scripting_Language.md](HD2_Mission_Scripting_Language.md), section 10. The weightiest for a server: R1 (`Delay(0)` stalls a script forever), R12 (a script can free itself while running) and K10 (`HUMAN_KillAllInBox` kills players too).

### Original bugs the port already fixes

Of the 625 `Fix:` comments, 409 are original bugs in code the server runs; 56 more are uncertain. The port's fixes avoid the fault and otherwise behave as the original. Any rewrite must keep them.

| Kind | Count |
| --- | ---: |
| Null dereference | 173 |
| Buffer overrun | 64 |
| Out-of-range index | 47 |
| Uninitialised read | 36 |
| Type confusion | 27 |
| Leak | 27 |
| Use after free | 10 |
| Division by zero, infinite loop, format string, wrong free, other | 25 |

By trigger: 190 by map or script data, 140 by internal state, 47 by save, config or local files, and 32 by a remote client or packet. The remote ones the original server is exposed to include:

- `net_commands.cpp:168`: a chat line plus the player's name `sprintf`ed unbounded into a 0x144-byte console buffer.
- `car_net.cpp:543`: a driving client's wheel number indexes the wheels unchecked (an out-of-range write).
- `player_net.cpp:859`: every client control-state message leaks; memory grows without limit.
- `player_net.cpp:880-911`: item move, transfer and pick-up read the message after freeing it when the action fails.
- `seat_weapon.cpp:913`, `car_net.cpp:305/320`, `car_seats.cpp:49/344`: shot and reload messages index barrels and seats past their tables.
- `car_hits.cpp:220`: the car-impulse message reads any actor as a car.
- `human_controller.cpp:1016-1178`: lock, unlock, deliver and lay-mine commands dereference a missing actor or item.
- `module.cpp:54`: a message's 5-bit module id calls through a garbage module pointer.
- `net_search.cpp:200/436`, `gamespy_gcd.cpp:231`: unauthenticated GameSpy queries read past the players table or copy unbounded names.
- `game_rounds.cpp:1044`: a co-op respawn request with no lives left leaks the soldier state every time.

Every site is marked `Fix:` in `src/`; `grep -rn "Fix:" src --exclude-dir=tier1` lists them all.

## Port gaps and port-specific issues

The port's server hosts and has been played on by one remote client, but about 11% of the server's own functions are unported and fewer than half of the server-mode test suites pass. Nothing below is a known regression in play; these are the places where the port's server may still differ from the original.

| ID | Where | Issue | Severity |
| --- | --- | --- | --- |
| G1 | `net/net_autorestart.cpp:21` | `-autorestart` launches the hard-coded `hd2ds_sabresquadron.exe` from the working directory, but the port builds `HD2DS_Port.exe`: the watchdog would start the original or nothing. | Medium |
| G2 | `hd2ds_sabresquadron/src/human_weapon_pose_ds.cpp` | The server's `C_HumanWeaponPose` is a 0x24-byte stub (constructor DS 0x00805cc0) with no prone fit; the port keeps the client's class with empty stand-ins, so human suites differ at `weaponPose+16`. Review part 4b, not started. | Medium |
| G3 | `_re/DS_REVIEW.md`, part 4a | Server-mode harness, 246 suites: 89 pass, 25 fail, 90 crash, 25 do not build, 17 lack data. Open crashes in the server's own code: `human.squad` and `commander` at DS 0x00595101, the checkpoint pair at DS 0x0055dac8, the net browser family. | Medium |
| G4 | `_re/DS_INVENTORY.md` | Untested or unread server functions: group B 312 (to test), C 366 and C2 60 (to read), D 69 (server only), E 368 (unpaired; the largest DS 0x007358d0, 7.9 KB), N 2,674 (not in `src/`). Group F still lists known wrong pairs, such as `ShowSquadMember` on DS 0x006d9420 (`GetGame`). | Medium |
| G5 | `hd2ds_sabresquadron/src/*_ds.cpp` | 122 stand-in symbols in 13 files return defaults (`true` for `Init`, `Done`, `LoadGame`, `SaveGame`). They can hide behaviour the server's own versions have. | Medium |
| G6 | `game/globals.cpp:62`; `game/font.cpp:280`, `:294`, `:729` | Client paths still run with null fonts, faces and decal textures. `ShowMessage` is a modal `MessageBoxA(nullptr, ...)`, which blocks an unattended server until someone clicks. | Medium |
| G7 | `_re/DS_REVIEW.md`, part 1 | The port keeps the client's layout for its own objects. The server's car fields from +0x5B0 sit 0x20 lower, the sound module's 8 lower, the projectile shot's 0xA0 lower. Harmless while nothing reads raw offsets. | Low |
| G8 | `game/controls.cpp:994`, `:1343`, `:2660` | The server's inline cursor writes nothing, so the original reads unwritten stack slots in `C_Slider::Drag`, `C_ScrollBar::StepToCursor` and `C_SelectList::OnInput05`. The port mirrors those slots under `HD2_DEDICATED`. | Low |
| G9 | `game/pending.h:434` | `GAME_ROLE_CLIENT_TEST` is 0 on the server (86 sites), as in the original. The server's `join` console keyword would make it a client whose client branches never run. Untested. | Low |
| G10 | `net/net_console_commands.cpp:193` | Config file lines are cut at 99 characters and the rest becomes the next command; the original overran its buffer instead. | Low |
| G11 | `ls3drf/` | LS3DRF's loaders and most of its scene and driver are not compared with the original. `PickFrame`, `TestRay` and `IntersectFrame` ignore `I3DCOL_FILTER`, as the original does, so server hit tests can differ from the client's. LS3DF fixes are carried over by hand (`LS3DF_CARRIED` in `build.py`). | Low |

**Not yet run on the port's server:** a public GameSpy qr2 listing, voice, `-autorestart` end to end, and hosting several players at once.

**Documentation drift.** `hd2ds_sabresquadron/README.md` says 19 client-only files; `build.py`'s `CLIENT_ONLY` has 18, because `vehicle_damage.cpp` is built on purpose. Some header comments are out of date: `human_body.cpp:3` ("not ported yet"), `shots.h:100` (`LoadMaterialTables` is in `speech_slots.cpp`) and `human_controller.h:7` (the derived controllers are ported).

## Quirks that define behaviour

These are odd but part of how the game plays: maps, AI tuning and players' habits may depend on them. Keep them by default and put any change behind a server option. Of the 243 `Quirk kept` markers, 101 reach the server build; the bugs among them are under B1-B20, and the most consequential of the rest are here.

### Gameplay quirks

| ID | Where | Behaviour | If changed |
| --- | --- | --- | --- |
| Q1 | `globals.cpp:32` | `g_defaultFormationScale` is never written, so every follower's formation slot is the leader's position; followers are only kept 1.2 m apart. | High risk: all AI squad movement changes |
| Q2 | `car_callbacks.cpp:201` | In network games a car hurts no human for 3 s after anyone leaves any of its seats: an exploitable no-roadkill window. | Medium: changes vehicle combat |
| Q3 | `car.h:66` (`Hit`) | The ray that finds which car part was hit starts at `pos - 2*dir`, moved back twice. | Medium: hit zones and damage |
| Q4 | `vehicle_collide.cpp:243` | Dents and wear use the largest impulse of the step so far, not each contact's own. | Medium: vehicle damage rates |
| Q5 | `vehicle_setup.cpp:636` | The ballast "sort" inserts at the wrong index and moves the last frame; nothing is sorted. | Medium: vehicle mass distribution |
| Q6 | `mission_loader.cpp:146` | Without `check2.bin`, `check.bin` is opened but never read, so those maps get an empty AI checkpoint network. | Medium: AI on old maps |
| Q7 | `bike.cpp:495`, `door.cpp:531`, `junkers88.cpp:1904` | A collision volume's sphere centre is the frame's bound centre in the frame's own space. | Medium: collision |
| Q8 | `seat_weapon.cpp:927` | `PlayShot` ignores the barrel it is given; server and client each choose their own next barrel. | Low |
| Q9 | `seat_weapon.cpp:659`, `:1083` | Elevation limits are not tested for "no limit"; a barrel with no lower limit is held at its top elevation. Shipped barrels all have one. | Low |
| Q10 | `bike.h:30`, `:46` | `Drive` ignores its speed argument; `ReadProperties` restores the 7 km/h top speed. | Low: scripts |
| Q11 | `vehicle_parts.cpp:34` | The deform group number is read 12 characters after `[` whatever the name's length, so `+DEFORM BUMPER`, `MIRROR` and `LIGHT` groups are always 0. | Low |
| Q12 | `mine.cpp:253` | A mine's explosion is centred 0.4 m above its frame (0.2 m twice). | Low |
| Q13 | `train.cpp:321` | A missing wagon frame ends start-up; the train never moves. | Low |
| Q14 | `vehicle_drivetrain.cpp:206` | In reverse, the auto-clutch band reads words before its table that nothing writes; the port uses 0. | Low |

### Server process quirks

These shape how admins run the server. Changing them is low risk for players but can break existing launch scripts and server tools.

| ID | Where | Behaviour |
| --- | --- | --- |
| Q15 | `game/app.cpp:681`; `game/game_app.cpp:150-193` | Switches are found with `strstr` anywhere in the command line, folder names included. ` -cmd ` needs a trailing space, or ` -c` matches and runs `exec md...`. With no switches the server waits at an empty console; a `-cmd` line with an unknown keyword quits silently. |
| Q16 | `game/app.cpp:678` | The process runs at `HIGH_PRIORITY_CLASS` with a `THREAD_PRIORITY_TIME_CRITICAL` main thread. |
| Q17 | `game/app.cpp:645`; `game/crash_report.cpp:360` | Exit code is 1 on a normal close, on `quit` and on a crash, so supervisors cannot tell them apart. A crash also leaves the `XDServer` file and firewall mappings behind. |
| Q18 | `game/console.cpp` | The console is a 480x360 window, not stdin and stdout, with no log file; old lines are lost when the history is trimmed. With `-cmd`, typed commands wait until hosting starts. *(Port: the console is standard input and output instead, `-window` for this one; see HD2_1.12_Improved_Fixes.md.)* |
| Q19 | `net/net_console_commands.cpp:184-202` | In a config file a last line without a newline is not run, and a file starting with an empty line runs nothing. |
| Q20 | `game/mp_settings.cpp:277-316` | `XDServer_<port>.txt` is written to the working directory with the session password in plain text. It omits `adminpass` and `floodprotect`, so a restarted server loses its admin password. A `"` in the session name breaks the file. Ports under 10000 are space-padded in the name. |
| Q21 | `net/net_console_commands.cpp:466`; `net/net_session.cpp:194` | The `port` command also switches the domain to internet, which turns on GameSpy reporting and the CD-key gate *(1.12-improved: no gate, S9)*. On LAN the port setting is ignored (fixed 31567), so one LAN server per machine. The server always uses four UDP ports: the port and the next three. |
| Q22 | `net/net_autorestart.cpp` | Liveness is a named mutex per session name: two sessions with one name collide, a hung server keeps its mutex and is never restarted. The pipe has one instance with a 3 s wait; one failed read ends the pipe thread. The watchdog stops after 100 s with no sessions. |
| Q23 | `net/gamespy_qr2.cpp:178`; `net/gamespy_gcd.cpp:376` | The master server is fixed to `<game>.master.gamespy.com`, which no longer exists. A key check with no answer passes after its retries ("Validation Timeout"). Two players sharing a key are refused as "CD Key in use". *(1.12-improved: keys are not checked, S9.)* |
| Q24 | `net/net_session.cpp:164-175`, `:266` | Addresses are IPv4 only (`inet_addr`). The port adds `DPNSESSION_NODPNSVR` when hosting, because DirectPlay forced to IPv4 fails without it. |

### Port fixes that already change behaviour

These `Fix:` changes go beyond avoiding a crash. They matter when comparing the port with original servers or clients.

| Where | Change from the original |
| --- | --- |
| `net_session.cpp:266` | Hosting works without DPNSVR, with DirectPlay forced to IPv4. |
| `squad_commander.cpp` (5 sites) | Squad commands skip allied NPCs and members the player took over. |
| `human_special_moves.cpp:180` | A human's collision is restored after a wall hit; the original left the human out of the collision world. |
| `human_idle.cpp:369` | No seat swap from an uninitialised slot; the original could move a living occupant to a random seat. |
| `ai_movement.cpp:318` | A one-point path counts as arrived. |
| `vehicle_params.cpp:250` | The vehicle blob writer stores two values it used to duplicate. |
| `melee_tracker_ai.cpp:1776`, `melee_tracker_movement.cpp:1599` | No uninitialised velocity is sent; the slope-slide path is always off. |
| `mp_settings.cpp:310` | The server description writes the keyword's name instead of garbage. |
| `net_commands.cpp:168` | Any negative chat sender shows as ADMIN, not only -1. |
| `common/os_files.cpp:114` | If a directory cannot be entered, nothing is deleted; the original deleted in the current directory instead. |

## Recommended fix order

Fix the network trust bugs first: they need no protocol change, because the server can validate what original clients already send.

1. **Close the remote holes (N1-N6).** Carry the sender's connection id from `TransportCallback` through `QueueReceived` into `HandleServerCommand`, and ignore slots in message bodies. Require `players[sender].admin` for command 8. Replace `C_BitStream` reads with capacity-checked ones and validate packet size and channel before allocating. Bind a connection to its address. Allow only votable kinds and count one yes per player. Type-check actor ids before casting.
2. **Harden the rest of the input surface (N7-N10, S6).** No admin until `adminpass` is set, with a login attempt limit. Size and terminate join, enum and CD-key packets; rate-limit the key socket per address; check the gcd sender. Bound the console tokenizer and session-name copies.
3. **Make the server process dependable (S1-S5, G1, G6).** One shared builder for the `XDServer` path and the session's port in the autorestart message; launch the running executable's own path. Null-guard console commands, act on a failed `Host`, reset `highPings` per window, clamp `maxfreq`, `maxping` and `maxinactivity`. Replace the modal message box with a log line.
4. **Finish verifying the port's server (G2-G5).** Review part 4b (the server weapon pose), the open crash clusters, groups B, C and E of the inventory, and the empty stand-ins.
5. **Modernize operations (Q15-Q24, S7, S8).** A log file and stdio console, distinct exit codes, proper argument parsing, a configurable master server, no CD-key gate (done: S9), IPv6, and the current Windows firewall API or documented manual rules. Stop writing the session password in plain text, and leave Sticky Keys alone.
6. **Fix simulation bugs behind a server option (B1-B20).** Several run on clients too (B2, B3, B11, B14), so fixing only the server can make it disagree with original clients; ship those with matching client fixes or leave them off by default.
7. **Leave the quirks (Q1-Q14) as they are** unless a mod asks for a change, and then gate it per server.

Keep every existing `Fix:` and the original's wire format throughout: original clients must still be able to join.

## Sources

- This repository at commit `f847a5ff`: `src/` (excluding `src/tier1`), `hd2ds_sabresquadron/`, `ls3drf/`. Paths in the tables are relative to `src/` unless they start with another top-level folder.
- `hd2ds_sabresquadron/README.md`: build, status and client-only files.
- `_re/DS_REVIEW.md` (parts 0 to 4a) and `_re/DS_INVENTORY.md`: the server review and its function groups.
- `_re/RUNNING.md`: bugs found by running the port.
- [HD2_Mission_Scripting_Language.md](HD2_Mission_Scripting_Language.md), section 10: the script engine's bugs and quirks.
- Ghidra, original binaries: `HD2DS_SabreSquadron.exe` (`HandleServerCommand` DS 0x0077fe80, `WinMain` DS 0x007263d0) and `HD2_SabreSquadron_unpacked.exe` (`HandleServerCommand` 0x00727bd0).

Items marked "not run" or "latent" were found by reading and have not been triggered.
