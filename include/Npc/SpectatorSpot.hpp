#pragma once
#include "Npc/Motion.hpp"
#include "UnityEngine/Transform.hpp"

namespace PalSaber::SpectatorSpot {
void Look(UnityEngine::Transform* self);
Spot Pick(float side = 0);
bool Good(M::V3 pos);
}
