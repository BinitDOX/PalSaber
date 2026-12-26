#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace PalSaber::Rivalry {
constexpr int kFewestNotes = 20;
constexpr float kDrawWithin = 0.5f;

struct Side {
  int hit = 0, lost = 0;
  int Total() const { return hit + lost; }
  float Percent() const { return Total() > 0 ? 100.0f * (float)hit / (float)Total() : 0.0f; }
};
enum class Outcome { None, You, Her, Draw };
struct Tally {
  int you = 0, her = 0, draws = 0;
};

inline Outcome Compare(Side you, Side her) {
  if (you.Total() < kFewestNotes || her.Total() < kFewestNotes) return Outcome::None;
  float d = her.Percent() - you.Percent();
  if (std::abs(d) <= kDrawWithin + 0.001f) return Outcome::Draw;
  return d > 0 ? Outcome::Her : Outcome::You;
}
inline void Count(Tally& t, Outcome o) {
  if (o == Outcome::You) t.you++;
  else if (o == Outcome::Her) t.her++;
  else if (o == Outcome::Draw) t.draws++;
}

inline float ChanceToCompare(Side you, Side her, Outcome o, int since, float mischief, float affection) {
  if (o == Outcome::None) return 0;
  float d = std::abs(her.Percent() - you.Percent());
  float p = o == Outcome::Draw ? 0.75f : o == Outcome::Her ? 0.5f : 0.22f;
  if (o != Outcome::Draw && d <= 1.5f) p += 0.2f;
  if (o == Outcome::Her) p += 0.3f * (mischief - 0.35f);
  else p += 0.2f * (affection - 0.5f);
  p *= since <= 0 ? 0.45f : since == 1 ? 0.8f : since >= 4 ? 1.5f : 1.0f;
  return std::clamp(p, 0.05f, 0.9f);
}

inline std::string Numbers(Side s) {
  float p = s.Percent();
  if (s.lost > 0) p = std::min(p, 99.9f);
  char out[64];
  snprintf(out, sizeof out, "%.1f%% <size=75%%>(%d/%d)</size>", p, s.hit, s.Total());
  return out;
}
inline std::string Card(Side you, Side her, Outcome o, std::string const& name, Tally t) {
  auto line = [](std::string const& who, Side s, bool best) {
    return std::string(best ? "<color=#FFD966>" : "<color=#FFFFFF>") + who + "<pos=34%>" + Numbers(s) + "</color>\n";
  };
  bool draw = o == Outcome::Draw;
  std::string out = line("You", you, draw || o == Outcome::You) + line(name, her, draw || o == Outcome::Her);
  out += "<size=75%><color=#AAAAAA>Wins: You " + std::to_string(t.you) + ", " + name + " " + std::to_string(t.her);
  if (t.draws > 0) out += ", draws " + std::to_string(t.draws);
  return out + "</color></size>";
}

inline float CardBearing(float her) {
  float side = her < 0 ? -1.0f : 1.0f, b = std::abs(her);
  b = b + 30 <= 150 ? b + 30 : b - 30;
  return side * std::max(85.0f, b);
}
}
