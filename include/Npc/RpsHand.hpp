#pragma once
namespace PalSaber::RpsHand {
constexpr float kShowFor = 1.3f;
void Show(int hand, int shape);
void LateUpdate(float dt);
void Clear();
void GiveBack(int hand);
bool Showing(int hand);
}
