#pragma once
#include "Npc/Body.hpp"

namespace UnityEngine {
class Transform;
}

namespace PalSaber::Stretch {
struct Pose {
  float hands = 0;
  float arms = 0;
  Body::StretchBack back;
};
void Want(Pose const& p);
void Apply(Body& body, UnityEngine::Transform* self, float dt);
bool Busy();
void TakePlayed(float& yours, float& hers);
}
