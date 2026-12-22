// An argument of the actors' collision and hit messages (C_Actor::OnCollision, OnCollisionEx, Hit, and
// C_HumanController::OnCollisionEx): an integer, a float's bits or a pointer, as the original passes them.
// Pointer-sized: int's type in a 32-bit build.
#pragma once

#include <cstdint>

using T_ActorArg = intptr_t;
