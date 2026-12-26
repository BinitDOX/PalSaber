#pragma once
#include "Npc/Body.hpp"
#include "Utils/Math.hpp"

namespace PalSaber::ThumbUp {
constexpr char const* kClip = "Yes";
constexpr float kUp = 0.42f, kDown = 0.5f;
void LateUpdate(Body& body, M::V3 playerHead, bool right, float t, float hold, float fade);
}
