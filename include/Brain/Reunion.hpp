#pragma once
#include <algorithm>
#include <cmath>
#include <string>

#include "Utils/Rng.hpp"

namespace PalSaber::Reunion {
enum class Kind { None, Nod, Wave, ComeOver, RunOver, Emotional, FirstHello };
inline char const* Name(Kind k) {
  static constexpr char const* kNames[] = {"none", "nod", "wave", "comeover", "runover", "emotional", "firsthello"};
  return kNames[(int)k];
}

struct Who {
  float affection = 0.5f, sociability = 0.6f, shyness = 0, valence = 0.6f, energy = 0.7f, night = 0;
  bool huggedLast = false;
};
struct Plan {
  Kind kind = Kind::None;
  bool hug = false;
  bool pout = false;
  bool run = false;
  bool tears = false;
  float hugSeconds = 0, poutSeconds = 0;
  float notice = 1.5f;
  int line = 0;
  double hours = 0;
};

constexpr double kHugAfterHours = 12;
inline float HugChance(double hours, Who const& w, bool emotional) {
  if (hours < kHugAfterHours || w.affection < 0.38f || w.huggedLast) return 0;
  double x = std::clamp(std::log2(hours / kHugAfterHours) / std::log2(504.0 / kHugAfterHours), 0.0, 1.0);
  float p = 0.65f * (float)std::pow(x, 1.6) + (emotional ? 0.1f : 0.0f);
  p *= std::clamp(0.6f + 0.8f * w.affection - 0.3f * w.shyness, 0.4f, 1.3f);
  return std::clamp(p, 0.0f, 0.85f);
}

inline Plan Make(double awaySeconds, Who const& w) {
  Plan p;
  if (awaySeconds < 0) {
    p.kind = Kind::FirstHello, p.notice = Rng::Range(1.5f, 3.5f), p.line = 0, p.hours = -1;
    return p;
  }
  double hours = awaySeconds / 3600.0;
  p.hours = hours;
  float lg = (float)std::log2(std::max(hours, 1.0 / 60.0));
  float level = lg < 0 ? 0 : lg < 2.6f ? lg / 2.6f : lg < 4.6f ? 1 + (lg - 2.6f) / 2.0f : lg < 6.2f ? 2 + (lg - 4.6f) / 1.6f : 3 + (lg - 6.2f) / 2.2f;
  level += Rng::Jitter(0.45f);
  level += 0.9f * (w.affection - 0.5f) + 0.4f * (w.sociability - 0.6f) - 0.3f * w.shyness;
  level = std::clamp(level, 0.0f, 4.6f);
  bool reserved = w.affection < 0.38f;
  if (hours < 0.33 && Rng::Chance(0.55f)) return p;
  if (level < 0.9f) p.kind = Rng::Chance(0.35f + 0.4f * w.shyness) ? Kind::Nod : Kind::Wave;
  else if (level < 1.8f) p.kind = Rng::Chance(std::clamp(0.35f + 0.5f * (w.sociability - 0.3f), 0.2f, 0.8f)) ? Kind::ComeOver : Kind::Wave;
  else if (level < 2.9f) p.kind = Kind::ComeOver;
  else if (level < 3.9f) p.kind = Kind::RunOver;
  else p.kind = Kind::Emotional;
  if (reserved && (p.kind == Kind::RunOver || p.kind == Kind::Emotional)) p.kind = Kind::ComeOver;
  switch (p.kind) {
    case Kind::Nod:
    case Kind::Wave: p.line = Rng::Chance(0.45f) ? 1 : 0; break;
    case Kind::ComeOver:
      p.line = hours >= 16 ? (Rng::Chance(0.6f) ? 2 : 1) : 1;
      p.run = Rng::Chance(0.25f * w.energy);
      break;
    case Kind::RunOver:
      p.line = 3, p.run = true;
      p.pout = Rng::Chance(std::clamp(0.85f - 0.6f * w.shyness, 0.3f, 0.9f));
      break;
    case Kind::Emotional:
      p.line = Rng::Chance(0.5f) ? 3 : 2, p.run = true, p.tears = Rng::Chance(0.7f);
      p.pout = Rng::Chance(0.35f * (1 - w.shyness));
      break;
    default: break;
  }
  if (p.kind == Kind::ComeOver || p.kind == Kind::RunOver || p.kind == Kind::Emotional)
    p.hug = Rng::Chance(HugChance(hours, w, p.kind == Kind::Emotional));
  if (p.run && Rng::Chance(std::clamp(0.7f * w.night + 0.8f * (0.35f - w.energy), 0.0f, 0.8f))) p.run = false;
  float longer = 0.9f * (w.affection - 0.5f) + (p.kind == Kind::Emotional ? 0.4f : 0.0f) - 0.3f * w.shyness;
  p.hugSeconds = p.hug ? std::clamp(Rng::Range(2.0f, 2.5f) + longer, 2.0f, 3.0f) : 0;
  p.poutSeconds = p.pout ? Rng::Range(1.6f, 2.8f) : 0;
  p.notice = p.kind <= Kind::Wave ? Rng::Range(0.6f, 2.5f) : Rng::Range(0.4f, 1.4f);
  return p;
}
}
