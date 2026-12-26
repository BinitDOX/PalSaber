#pragma once
#include <algorithm>
#include <cmath>

namespace PalSaber::BreakWish {
constexpr float kMinGap = 360;
constexpr float kMaxGap = 1800;
constexpr float kWishLasts = 90;

struct State {
  float lastSuggested = -1e9f;
  int ignoredInRow = 0;
  float Gap() const { return std::min(kMaxGap, kMinGap * float(1 << std::min(ignoredInRow, 3))); }
  bool MayAsk(float now) const { return now - lastSuggested >= Gap(); }
};

inline float Fast(float intensity) { return std::clamp((intensity - 0.9f) / 0.3f, 0.0f, 1.0f); }
inline float SongIntensity(float seconds, float intensity) { return seconds >= 60 ? intensity : 0.0f; }
inline float FromSong(float intensity) { return 0.85f * Fast(intensity); }
inline float FromSession(float level) { return level >= 0.8f ? 0.12f + 0.38f * std::clamp((level - 0.8f) / 0.8f, 0.0f, 1.0f) : 0.0f; }
inline float AfterSong(bool intense, float intensity, float level, float affection) {
  (void)intense;
  float p = std::max(FromSong(intensity), FromSession(level)) * (0.8f + 0.4f * std::clamp(affection, 0.0f, 1.0f));
  return std::min(0.85f, p);
}
inline float PerMinuteIdle(float level) { return level >= 1.1f ? std::min(0.25f, 0.08f + 0.1f * (level - 1.1f)) : 0.0f; }

enum class How { Tell, Water, Sofa };
inline How Pick(float roll, float fast, float affection, bool hasSofa, bool canWater) {
  float water = canWater ? 0.22f + 0.25f * std::clamp(affection, 0.0f, 1.0f) + 0.55f * std::clamp(fast, 0.0f, 1.0f) : 0.0f;
  if (roll < water) return How::Water;
  float sofa = hasSofa ? 0.6f : 0.0f;
  if ((roll - water) / std::max(1e-3f, 1 - water) < sofa) return How::Sofa;
  return How::Tell;
}

inline float JoinRest(bool seated, float restSeconds, float level, float affection) {
  if (seated ? restSeconds < 3 : restSeconds < 12) return 0;
  float u = (seated ? 0.45f : 0.22f) + 0.3f * std::clamp(affection, 0.0f, 1.0f) + 0.2f * std::clamp(level, 0.0f, 1.0f);
  return u;
}
inline bool ChairOnFloor(float energy, float roll) { return energy < 0.45f && roll < 0.13f; }
constexpr float kLeanFond = 0.55f;
inline bool Leans(float affection, float roll) { return affection >= kLeanFond && roll < 0.55f + (affection - kLeanFond) * 1.5f; }

constexpr float kBeside = 1.35f;
struct Place {
  float x = 0, z = 0, yaw = 0;
  float clearance = 0;
};
inline Place ChairBeside(float hx, float hz, float fx, float fz, float cx, float cz) {
  float fl = std::sqrt(fx * fx + fz * fz);
  if (fl < 1e-4f) fx = 0, fz = 1, fl = 1;
  fx /= fl, fz /= fl;
  float rx = fz, rz = -fx;
  float side = (cx - hx) * rx + (cz - hz) * rz >= 0 ? 1.0f : -1.0f;
  float a = 100 * 3.14159265f / 180;
  Place p;
  p.x = hx + kBeside * (fx * std::cos(a) + side * rx * std::sin(a));
  p.z = hz + kBeside * (fz * std::cos(a) + side * rz * std::sin(a));
  p.yaw = std::atan2(fx, fz) * 57.2957795f - side * 12;
  float dx = p.x - cx, dz = p.z - cz, l2 = dx * dx + dz * dz;
  float t = l2 > 1e-6f ? std::clamp(((hx - cx) * dx + (hz - cz) * dz) / l2, 0.0f, 1.0f) : 0;
  float qx = cx + dx * t - hx, qz = cz + dz * t - hz;
  p.clearance = std::sqrt(qx * qx + qz * qz);
  return p;
}
inline float ClosestPass(float px, float pz, float ax, float az, float bx, float bz) {
  float dx = bx - ax, dz = bz - az, l2 = dx * dx + dz * dz;
  float t = l2 > 1e-6f ? std::clamp(((px - ax) * dx + (pz - az) * dz) / l2, 0.0f, 1.0f) : 0;
  float qx = ax + dx * t - px, qz = az + dz * t - pz;
  return std::sqrt(qx * qx + qz * qz);
}
}
