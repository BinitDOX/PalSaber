#pragma once
#include <algorithm>
#include <string>

namespace PalSaber::ComboHype {

inline float Hype(int combo, int mapNotes) {
  float full = std::clamp(0.35f * (float)mapNotes, 60.0f, 400.0f);
  float x = std::clamp((float)combo / full, 0.0f, 1.0f);
  return x * x * (3 - 2 * x);
}

inline bool Counts(int combo, int mapNotes) {
  bool milestone = combo == 50 || combo == 100 || combo == 200 || (combo >= 500 && combo % 500 == 0);
  if (!milestone || combo > std::max(mapNotes, 50)) return false;
  int smallest = mapNotes >= 3000 ? 200 : mapNotes >= 1200 ? 100 : 50;
  return combo >= smallest;
}

inline constexpr float kCountApart = 10.0f;

inline bool WillCount(float chance, float sinceLast, float r) { return sinceLast >= kCountApart && r < chance; }

inline char const* CountLine(int combo) {
  switch (combo) {
    case 50: return "combo.50";
    case 100: return "combo.100";
    case 200: return "combo.200";
    case 500: return "combo.500";
    default: return "combo.more";
  }
}

inline bool LongBreak(int broken, int mapNotes) { return broken >= std::clamp((int)(0.15f * (float)mapNotes), 80, 300); }
inline constexpr float kShakeOffAfter = 1.3f;

}
