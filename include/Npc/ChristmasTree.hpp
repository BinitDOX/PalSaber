#pragma once
#include <string>

#include "UnityEngine/GameObject.hpp"
#include "Utils/Math.hpp"

namespace PalSaber::ChristmasTree {
void Install();
void BesideSofa(UnityEngine::GameObject* sofa);
void Wait(bool chairThere);
bool Wanted();
bool Where(M::V3& foot);

bool PointedAt(M::V3 from, M::V3 way);

bool WantsAnswer();
void Answered();
bool LastTouch(M::V3& at);
int NearestBauble(M::V3 to);
bool BaubleAt(int i, M::V3& at);
void HangCrooked(int i);
void SetRight(int i, bool jingle);
M::V3 StarAt();

}
