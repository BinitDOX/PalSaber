#pragma once
#include <algorithm>

#include "Brain/Mood.hpp"

namespace PalSaber {
struct Actor;
namespace Tired {
enum class Answer {
  Fine,
  TooTired,
  Rested,
};
constexpr float kNoMoreFor = 1200;
inline bool TiredNo(float energy, float roll, bool& owesYes, float sinceNo = 1e9f) {
  if (sinceNo < kNoMoreFor) return owesYes = false;
  if (owesYes) return owesYes = false;
  return owesYes = roll < TiredRefusal(energy);
}
Answer Ask(Actor& a, char const* what);
int Refused(char const* what);
char const* StillNoLine();
void Agreed(char const* what);
inline int MostNoes(float) { return 1; }
inline float MoodNo(float no, float energy) { return no * std::clamp((0.6f - energy) / 0.35f, 0.05f, 1.0f); }
bool MustSayYes(char const* what, float energy);
bool OwesYes();
float RestWish();
void NapEnded(Actor& a, float energyBefore);
void Tick(float dt);
}
}
