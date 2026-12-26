#pragma once
#include <algorithm>

namespace PalSaber::CloseCall {

inline constexpr float kAlmostOut = 0.30f;
inline constexpr float kArmAgain = 0.40f;
inline constexpr float kTenseAgain = 100;

enum class Roll { None, NotYet, Easy, Hold, StopDancing };

inline Roll Decide(float energy, bool& armed, bool tense, float sinceTense, bool dancing, float r, float reactToPlay) {
  if (tense || !armed || energy > kAlmostOut || energy <= 0) return Roll::None;
  armed = false;
  if (dancing) return Roll::StopDancing;
  if (sinceTense < kTenseAgain) return Roll::NotYet;
  return r < std::min(0.85f, 0.65f * reactToPlay) ? Roll::Hold : Roll::Easy;
}

}
