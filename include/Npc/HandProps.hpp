#pragma once
#include "Npc/Body.hpp"
#include "Utils/Math.hpp"

namespace PalSaber::HandProps {
enum class Kind { None, Phone, PomPoms, Mic };
void Preload();
bool Available(Kind k);
void Reserve(Kind k);
void Show(Kind k);
void PutAway();
void Drop();
void Clear();
Kind Active();
bool Showing(Kind k);
bool HandsBusy();
bool PhonePosition(M::V3& out);
enum class Hold { Clip, Aim, Show };
void HoldPhone(Hold h, M::V3 target);
constexpr int kPoses = 6;
void Pose(int pose, M::V3 target);
void HoldMic();
void Mouth(M::V3 at, M::Q head);
void LateUpdate(Body& body, float floorY, bool handsBusy, float dt);
}
