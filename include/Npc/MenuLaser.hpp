#pragma once
#include <string>

#include "Utils/Math.hpp"

namespace PalSaber::MenuLaser {
void TakePointers();
void GiveBackPointers();
bool PointersTaken();
void BlockClicks(int hand);
void InstallHooks();

bool PlayerController(bool right, M::V3& out, M::V3* forward = nullptr);
float SincePlayerInput();
void PlayerActed();
float SinceButtons();
bool OnMenu(int hand, float within = 1e9f);
bool ModalOpen();
bool CancelPressed();

void SetLaser(bool on);
void Draw(bool hasOrigin, M::V3 origin, M::V3 target, float weight, float gap = 0.06f, bool right = true);

void ShowText(std::string const& text);
void HideText();

void Reset();
void ResetForMap();

void Tick();
}
