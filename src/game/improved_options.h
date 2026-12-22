// 1.12-improved: the options of the fixes that change how the game plays.
//
// The fixes of crashes, hangs and the network's trust need no option: what original clients and servers send is
// checked, not changed. The fixes of simulation bugs whose results other machines in a multiplayer game also compute
// (vehicles, dogs, aircraft, AI targeting) would make a fixed machine disagree with an original one, so they are off
// unless the player or the server's admin turns them on, in HD2_Improved.ini next to the executable (the 64-bit and
// other portable builds: in settings.ini, the port's one settings file, which takes HD2_Improved.ini in on the first
// run, ls3d::platform::SettingsPath; the dedicated server keeps to its HD2_Improved.ini):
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
//   SeatedShadows=1   ; soldiers in a vehicle's seats keep their shadow (default 0: only gunners at a
//                     ; posed seat weapon do; those in hidden seats, inside a tank, never have one), while
//                     ; the engine draws the sun's shadows from its map (LS3DF.ini SunShadows): the projected
//                     ; shadows darken twice where a soldier's lies on the vehicle's
//   HorPlus=1         ; on a screen wider than 4:3 the view keeps 4:3's height and widens at the sides (default
//                     ; 0: the original keeps the width, so a wide screen loses the top and bottom)
//   MenuBars=1        ; on a screen wider than 4:3 the menus keep their 4:3 shape, in the middle with black bars at
//                     ; the sides (default 0: stretched to the screen's width)
//   CutsceneFill=1    ; on a screen wider than 16:9 the cutscenes fill its width, less of their top and bottom shown
//                     ; (up to 2.4:1; wider, bars at the sides for the rest) (default 0: 16:9, bars at the sides)
//   FieldOfView=100   ; the player's view wider or narrower: the angle, 60 - 120 degrees across a 4:3 screen, that
//                     ; the normal 80 degree view becomes; every angle of the view is scaled alike (the sights,
//                     ; scopes and binoculars too, so their zoom against the view stays), and HorPlus widens the
//                     ; result for a wider screen (default 80: the original's)
//   WeaponFieldOfView=90 ; the same for the hands and the weapon in front of the view (default 80)
//   OriginalSightsFov=1  ; with FieldOfView, the sights, scopes and binoculars keep the original's angles, so they
//                        ; zoom more or less against the wider or narrower view (default 0)
//
// The mouse options change only how this machine's view turns:
//
//   [Mouse]
//   FullTurns=1          ; a fast turn is applied whole (default 0: the original cuts the view's turn at 54 degrees a
//                        ; frame, which a hitch or a low frame rate reaches)
//   SensitivityPercent=N ; the view turns N % as far per count as the menu's slider sets (default 100; 1 - 1000):
//                        ; below the slider's slowest, and finer than its steps
//   ZoomMatched=1        ; through the iron sights, a scope and the binoculars the view moves across the screen as fast
//                        ; as without (default 0: the original's fixed thirds and sixths, whatever the zoom)
#pragma once

namespace improved {

// Whether the simulation fixes are on (read once, on first use).
bool SimulationFixes();
// (Port) The options below are read again on their next use (the in-game Options menu calls it after writing them);
// SimulationFixes keeps the value it was first read with.
void Reload();

// The [Graphics] options (read on first use, and again after Reload).
bool VehicleLighting();
bool SoldierLighting();
bool SeatedShadows();   // (and only while the engine draws the sun's shadows: asked each time)
bool HorPlus();
// The angle to give the view's camera of `aspect` (width / height) for `fov`: scaled by FieldOfView, then with
// HorPlus widened for the view a 4:3 one has. Without them, or at 4:3 and narrower without FieldOfView, `fov`.
float ViewFov(float fov, float aspect);
// The same for the hands and the weapon (WeaponFieldOfView).
float WeaponViewFov(float fov, float aspect);
// The angle to ask the view for an item's sights, scope or binoculars: `fov`, or with OriginalSightsFov the angle
// that FieldOfView's scaling makes `fov` again.
float SightsFov(float fov);
bool MenuBars();
bool CutsceneFill();
// The menus' part of the screen, in pixels. The menu state sets it while it runs (with the screen's size; false: the
// whole screen again): with MenuBars on a screen wider than 4:3, a 4:3 band in the middle as tall as the screen.
// MenuLeft is its left edge (0 for the whole screen), MenuWidth its width (`screenWidth` for the whole screen). The
// texts do not read it: they take their part from their scene (BandLeft).
void SetMenuScreen(bool on, int screenWidth = 0, int screenHeight = 0);
// The width of the menus' band on a screen of that size (with MenuBars on a screen wider than 4:3; else `screenWidth`).
int MenuBandWidth(int screenWidth, int screenHeight);
// The left edge of a part `width` wide in the middle of a screen `screenWidth` wide: 0 for the whole screen. A text box
// in a menu's or the loading screen's scene keeps that scene's width (C_TextBox::AttachTo) and is placed by it.
inline int BandLeft(int width, int screenWidth)
{
    return width > 0 && width < screenWidth ? (screenWidth - width) / 2 : 0;
}
namespace menu_screen {
inline int g_left = 0;
inline int g_width = 0;     // (0: the whole screen)
} // namespace menu_screen
inline int MenuLeft()
{
    return menu_screen::g_left;
}
inline int MenuWidth(int screenWidth)
{
    return menu_screen::g_width ? menu_screen::g_width : screenWidth;
}

// The [Mouse] options (read on first use, and again after Reload).
bool MouseFullTurns();
float MouseSensitivity();   // SensitivityPercent / 100, within 0.01 - 10
bool MouseZoomMatched();

}  // namespace improved
