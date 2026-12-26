#pragma once
#include "UnityEngine/Vector3.hpp"

namespace PalSaber::Interop::TriickSaber {
enum class Hand : int { Left = 0, Right = 1 };

enum class SaberState : int {
  None = -1,
  Held = 0,
  Thrown = 1,
  Returning = 2,
  Claimed = 3,
};

bool Available();
bool LoadedWithoutApi();
int ApiVersion();
bool Enabled();

SaberState State(Hand hand);
bool Spinning(Hand hand);
bool Busy(Hand hand);
bool InFlight(Hand hand, UnityEngine::Vector3* pos, UnityEngine::Vector3* vel);

void SetSuppressed(Hand hand, bool suppressed);
bool Suppressed(Hand hand);
bool ClaimThrown(Hand hand);
void ReleaseAll();
}
