// 1.12-improved (graphics; HD2_Improved.ini [Graphics], improved_options.h): shade on models the
// original leaves fully lit, and a smoother measure of the soldiers' shade. Only what this machine
// shows changes: nothing here is sent, and the AI's measures are left alone.
#pragma once

#include "ls3d/math.h"

class C_Actor;
class I3D_frame;
class I3D_sector;
struct S_CollisionVolume;

namespace model_lighting {

// How lit `pos` is, 0 - 1: the visibility lights' light there with the rays to them over without
// (C_game::GetLightIntensity, the measure C_HumanLighting::Sample makes); 1 where there is none.
float LightAt(const S_vector &pos, I3D_sector *sector);

// A level the way C_HumanLighting::Sample finishes one: the mission's climate raises the dark
// levels, and it is kept to 0.1 - 1.
float FinishLevel(float level);

// A car's shade (VehicleLighting), each frame from C_Car::Update: while the car is drawn, every
// 100 ms the light at its centre of mass and 1.2 m ahead of and behind it (its own volume
// `ignored` out of the rays); the level shown eases toward it at 2 a second, as a soldier's does,
// and is given to the car's object visuals (not to the frames of other actors linked under it, such
// as the crew).
// `localCentre` is the centre of mass in the model's space.
void UpdateCar(const C_Actor *car, I3D_frame *model, const S_vector &localCentre, S_CollisionVolume *ignored,
               bool drawn, int ms);
// The car's record dropped (its destructor).
void ForgetCar(const C_Actor *car);

}  // namespace model_lighting
