// 1.12-improved: the options of the fixes that change how the game plays.
//
// The fixes of crashes, hangs and the network's trust need no option: what original clients and servers send is
// checked, not changed. The fixes of simulation bugs whose results other machines in a multiplayer game also compute
// (vehicles, dogs, aircraft, AI targeting) would make a fixed machine disagree with an original one, so they are off
// unless the player or the server's admin turns them on, in HD2_Improved.ini next to the executable:
//
//   [Fixes]
//   Simulation=1      ; the simulation fixes (default 0: the original's behaviour)
//
// Turn it on only when every machine of a multiplayer game runs a 1.12-improved build, or for single player.
//
// The graphics improvements change only what this machine shows, so any machine can turn them on:
//
//   [Graphics]
//   VehicleLighting=1 ; vehicles darken in shade as soldiers do (default 0: always fully lit)
//   SoldierLighting=1 ; a soldier's shade measured more often and at three heights, so it fades in
//                     ; and out (default 0: the original's one point every 0.25 - 1.4 s)
#pragma once

namespace improved {

// Whether the simulation fixes are on (read once, on first use).
bool SimulationFixes();

// The [Graphics] options (read once, on first use).
bool VehicleLighting();
bool SoldierLighting();

}  // namespace improved
