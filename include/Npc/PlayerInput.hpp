#pragma once
#include <string>

#include "GlobalNamespace/VRController.hpp"
#include "Utils/Math.hpp"

namespace PalSaber::PlayerInput {
enum class Button { Grip, Trigger, A, B };
bool Down(int hand, Button b);
inline bool Grip(int hand) { return Down(hand, Button::Grip); }
inline bool Trigger(int hand) { return Down(hand, Button::Trigger); }
float StickSq(int hand);
bool Head(M::V3& position, M::V3& forward);
inline bool Head(M::V3& position) {
  M::V3 forward;
  return Head(position, forward);
}

}
