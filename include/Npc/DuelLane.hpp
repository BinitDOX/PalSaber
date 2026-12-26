#pragma once
#include <algorithm>
#include <cmath>
#include <string>

#include "UnityEngine/Color.hpp"
#include "Utils/Math.hpp"

namespace PalSaber::DuelLane {
constexpr float kAside = 3.0f;
constexpr float kAhead = 6.0f;
constexpr float kBehindYou = 2.4f;
constexpr float kShowFrom = kAhead + kBehindYou;
constexpr float kCutAhead = 0.8f;

inline M::Q Turn(int = 0) { return M::euler(0, 180, 0); }
inline float Yaw(int = 0) { return 180; }
inline M::V3 Origin(int side) { return M::v3((side < 0 ? -1.0f : 1.0f) * kAside, 0, kAhead); }
int ChosenSide();

inline M::V3 NotePlace(float x, float base, float peak, float left, float half, float njs) {
  float u = std::clamp(left / std::max(half, 0.1f), 0.0f, 1.0f);
  return M::v3(x, peak - (peak - base) * u * u, kCutAhead + njs * left);
}
inline float NoteRoll(int direction) {
  constexpr float kRoll[] = {180, 0, -90, 90, -135, 135, -45, 45, 0};
  return direction >= 0 && direction <= 8 ? kRoll[direction] : 0;
}

void Tick(float dt);

constexpr int kNotes = 1, kBombs = 2, kChains = 4, kArcs = 8, kWalls = 16, kFloor = 32, kSabers = 64, kTrails = 128, kAll = 255;
int PartsOn();
void Start(int side);
void Stop();
void Cut(int color, float time, int line, int layer, float timingError);
void CountFrom(float songTime);
void NoteColors(UnityEngine::Color& left, UnityEngine::Color& right);
}
