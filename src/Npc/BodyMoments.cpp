#include "Npc/BodyMoments.hpp"

#include <algorithm>
#include <cmath>

#include "Utils/Rng.hpp"

namespace PalSaber::BodyMoments {
namespace {
constexpr double kSneezeMin = 900, kSneezeMean = 7200, kHiccupMin = 1200, kHiccupMean = 21600;
constexpr int kSneezesARun = 2;
struct Next {
  double at = -1;
  int count = 0;
  bool forced = false;
} next[2];
double Wait(double least, double mean) { return least - mean * std::log(std::max(1e-6f, Rng::Range(0.0f, 1.0f))); }
double Roll(Kind k) { return k == Kind::Sneeze ? Wait(kSneezeMin, kSneezeMean) : Wait(kHiccupMin, kHiccupMean); }
}

bool Due(Kind k, double clock) {
  auto& n = next[(int)k];
  if (n.forced) return true;
  if (n.at < 0) n.at = clock + Roll(k);
  if (k == Kind::Sneeze ? n.count >= kSneezesARun : n.count >= 1) return false;
  return clock >= n.at;
}

void Started(Kind k, double clock) {
  auto& n = next[(int)k];
  if (!n.forced) n.count++;
  n.forced = false;
  n.at = clock + Roll(k);
}

std::string Force(Kind k) {
  next[(int)k].forced = true;
  return k == Kind::Sneeze ? "sneeze: at next calm menu moment" : "hiccups: at next calm menu moment";
}
}
