#pragma once
#include "GlobalNamespace/VRController.hpp"

namespace PalSaber::PlayerHands {
void Update();
GlobalNamespace::VRController* Get(int hand);
int Generation(int hand);
inline char const* Name(int hand) { return hand == 1 ? "right" : "left"; }
}
