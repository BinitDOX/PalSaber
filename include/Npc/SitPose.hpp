#pragma once
#include "Npc/Body.hpp"
#include "Utils/Math.hpp"

namespace PalSaber::SitPose {
enum class Legs { AsClip, Stretched, AnklesCrossed, KneeOver, Swing };
enum class Hands { AsClip, Lap, ArmOnBack };
struct Pose {
  float slouch = 0.7f;
  Legs legs = Legs::AsClip;
  bool rightOver = true;
  Hands hands = Hands::Lap;
  bool lean = false;
  float breath = 1;
};
void Want(Pose const& p);
void Hold();
float SinceUp();
void LateUpdate(Body& body, bool seated, bool handsFree, M::V3 playerHead, M::V3 playerFwd, float dt);
bool Active();
bool LegsOff();
float Leaning();
bool YouOnHerRight();
}
