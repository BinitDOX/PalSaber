#pragma once
#include <utility>
#include <vector>

#include "Brain/Intention.hpp"
#include "Npc/Body.hpp"
#include "UnityEngine/Transform.hpp"
#include "Utils/Math.hpp"

namespace PalSaber::HighFive {
void SongStarted();
void SongEnded(Actor const& a, bool cleared);
bool WantedInMap(Actor const& a);
bool WantedInMenu(Actor const& a);
bool TakesCelebration();
bool PlayedTogether();
void Offered();
void MapMissed();
float SongTimeLeft();
void Ask(int playerHand);
bool TakeAsk(int& playerHand);
void Asking(int playerHand, bool asked, M::V3 hand, float downFor);
float AskDownFor();

void Raise(bool rightArm, bool whilePlaying = false, bool both = false);
void AddOther();
bool BothUp();
bool Deciding();
bool TakeHit(float& strength, bool* ten = nullptr);
void Lower(float seconds);
void SelfFive();
void Cancel();
void Drop();
bool Up();
bool ArmBusy();
bool NearPalm(int playerHand);
void LateUpdate(Body& body, M::V3 playerHead, std::vector<std::pair<M::V3, int>> const& grips, bool paused, float dt);
}
