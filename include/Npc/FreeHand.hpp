#pragma once
#include "Npc/SaberControl.hpp"

namespace PalSaber::FreeHand {
inline bool Free(int playerHand) {
  for (int s = 0; s < 2; s++)
    if (SaberControl::State(s) == SaberControl::Owner::Companion && SaberControl::HeldInHand(s) == playerHand) return true;
  return false;
}
inline bool forHead[2] = {false, false};
inline bool ForHead(int playerHand) { return (playerHand == 0 || playerHand == 1) && forHead[playerHand]; }
}
