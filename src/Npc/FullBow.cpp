#include "Npc/FullBow.hpp"

#include <algorithm>

#include "Npc/SaberPlayDriver.hpp"
#include "Utils/Math.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber::FullBow {
namespace {
float kIn = 0.6f, kOut = 0.7f;
float t = -1, deg = 0, length = 0;
Style style = Style::Bow;
bool picking = false, lastCurtsy = false;
float pickBow = 0, pickCurtsy = 0, pickHold = 0, pickChance = 0;
}

void StartFinish(float bowDegrees, float curtsyDegrees, float hold, float curtsyChance) {
  Start(bowDegrees, hold, Style::Deep);
  picking = true, pickBow = bowDegrees, pickCurtsy = curtsyDegrees, pickHold = hold, pickChance = curtsyChance;
}
bool LastWasCurtsy() { return lastCurtsy; }

void Start(float degrees, float hold, Style how) {
  style = how;
  kIn = how == Style::Deep ? 1.3f : how == Style::Curtsy ? 1.1f : 0.6f;
  kOut = how == Style::Deep ? 1.1f : how == Style::Curtsy ? 0.9f : 0.7f;
  deg = std::clamp(degrees, 0.0f, how == Style::Bow ? 60.0f : 70.0f), length = kIn + std::max(0.0f, hold) + kOut, t = 0;
}
void Stop() { t = -1, picking = false; }
float Weight() { return t < 0 ? 0 : std::clamp(std::min(t / kIn, (length - t) / kOut), 0.0f, 1.0f); }
void Release() {
  picking = false;
  if (t >= 0) t = std::max(t, length - kOut * Weight());
}
bool Active() { return t >= 0; }

void LateUpdate(Body& body, bool handsBusy, float dt) {
  if (t < 0) return;
  if (SaberPlayDriver::ArmBusy()) {
    return Stop();
  }
  if (picking) {
    picking = false;
    bool curtsy = body.Feminine() && Rng::Chance(pickChance);
    lastCurtsy = curtsy;
    if (curtsy) Start(pickCurtsy, pickHold, Style::Curtsy);
  }
  t += dt;
  if (t >= length) return Stop();
  float w = M::smoothstep(Weight());
  if (style == Style::Curtsy) return body.ApplyCurtsy(w, deg / 60.0f, handsBusy ? 0 : 1);
  body.ApplyFullBow(deg * w, handsBusy ? 0 : w, style == Style::Deep && !body.Feminine());
}
}
