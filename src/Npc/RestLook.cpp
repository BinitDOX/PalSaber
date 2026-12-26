#include "Npc/RestLook.hpp"

#include <algorithm>

namespace PalSaber::RestLook {
namespace {
constexpr float kTired = 0.35f, kSulk = 0.32f, kHyped = 0.68f, kContent = 0.55f;
float Clamp01(float v) { return std::clamp(v, 0.0f, 1.0f); }
}

char const* Name(Pose p) {
  switch (p) {
    case Pose::Calm: return "calm";
    case Pose::Content: return "content";
    case Pose::Hyped: return "hyped";
    case Pose::Sulking: return "sulking";
    case Pose::Tired: return "tired";
  }
  return "?";
}

Pose PoseOf(Mood const& m, Pose last) {
  constexpr float h = 0.04f;
  auto in = [&](Pose p, float d) { return last == p ? d : 0.0f; };
  if (m.energy < kTired + in(Pose::Tired, h)) return Pose::Tired;
  if (m.valence < kSulk + in(Pose::Sulking, h)) return Pose::Sulking;
  if (m.arousal > kHyped - in(Pose::Hyped, h) && m.valence > 0.5f - in(Pose::Hyped, h)) return Pose::Hyped;
  if (m.valence > kContent - in(Pose::Content, h)) return Pose::Content;
  return Pose::Calm;
}

Look FaceFor(Mood const& m, float night, Pose pose) {
  switch (pose) {
    case Pose::Tired: {
      float t = Clamp01((kTired - m.energy) / kTired);
      return {Expression::Sleepy, 0.3f + 0.4f * t + 0.1f * night};
    }
    case Pose::Sulking: return {Expression::Pout, 0.35f + 0.4f * Clamp01((kSulk - m.valence) / kSulk)};
    case Pose::Hyped: return {Expression::Joy, 0.4f + 0.3f * Clamp01((m.arousal - kHyped) / (1 - kHyped))};
    case Pose::Content: return {Expression::Relaxed, 0.25f + 0.35f * Clamp01((m.valence - kContent) / (1 - kContent))};
    case Pose::Calm: break;
  }
  return {Expression::Relaxed, 0.08f};
}

Body BodyFor(Mood const& m) {
  Body b;
  if (m.energy < kTired) {
    float t = Clamp01((kTired - m.energy) / kTired);
    b.speed = 0.85f - 0.15f * t;
    b.slouch = 3 + 4 * t;
    b.headDown = 4 + 6 * t;
  } else if (PoseOf(m) == Pose::Hyped) {
    b.speed = 1.08f;
  } else if (PoseOf(m) == Pose::Sulking) {
    b.headDown = 4;
  }
  return b;
}
}
