#pragma once
#include <algorithm>
#include <cmath>

namespace PalSaber {
class RubDetector {
 public:
  static constexpr float kMinStroke = 0.03f, kTurnBack = 0.01f, kMaxStrokeTime = 1.0f;
  static constexpr float kPerStroke = 0.2f;

  void Reset() { *this = RubDetector{}; }
  float Update(float lateral, float dt) {
    if (!seen) seen = true, turn = peak = lateral;
    strokeTime += dt;
    sinceStroke += dt;
    if (dir == 0) {
      if (std::abs(lateral - turn) >= kTurnBack) dir = lateral > turn ? 1 : -1, peak = lateral;
    } else if ((lateral - peak) * (float)dir > 0) {
      peak = lateral;
    } else if ((peak - lateral) * (float)dir >= kTurnBack) {
      if (std::abs(peak - turn) >= kMinStroke && strokeTime <= kMaxStrokeTime) {
        strokes++;
        sinceStroke = 0;
        level = std::min(1.0f, level + kPerStroke);
      }
      turn = peak;
      peak = lateral;
      dir = -dir;
      strokeTime = 0;
    }
    level = std::max(0.0f, level - dt * (sinceStroke > 0.6f ? 0.6f : 0.08f));
    return level;
  }
  float Level() const { return level; }
  int Strokes() const { return strokes; }

 private:
  bool seen = false;
  int dir = 0, strokes = 0;
  float turn = 0, peak = 0;
  float strokeTime = 0, sinceStroke = 99, level = 0;
};
}
