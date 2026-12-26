#pragma once
#include <algorithm>
#include <cmath>

namespace PalSaber::NiceTrick {
enum class Kind { None, Spin, Throw };
struct Trick {
  Kind kind = Kind::None;
  float seconds = 0;
  bool big = false;
};

constexpr float kSpinLasts = 0.55f, kSpinBig = 1.2f;
constexpr float kThrowLasts = 0.45f, kThrowBig = 0.9f;
constexpr float kBlink = 0.05f;

class Watch {
 public:
  bool Step(bool spinning, bool air, bool gone, float dt, Trick& out, bool* any = nullptr) {
    if (gone) return spin = fly = still = 0, false;
    if (air) {
      fly += dt, spin = still = 0;
      return false;
    }
    if (fly > 0) {
      float s = fly;
      fly = spin = still = 0;
      if (any) *any = true;
      if (s < kThrowLasts) return false;
      return out = {Kind::Throw, s, s >= kThrowBig}, true;
    }
    if (spinning) {
      spin += still + dt, still = 0;
      return false;
    }
    if (spin <= 0 || (still += dt) < kBlink) return false;
    float s = spin;
    spin = still = 0;
    if (any) *any = true;
    if (s < kSpinLasts) return false;
    return out = {Kind::Spin, s, s >= kSpinBig}, true;
  }

 private:
  float spin = 0, fly = 0, still = 0;
};

constexpr float kApart = 15, kApartMore = 5;
constexpr float kNotBefore = 4;
constexpr float kBig = 0.95f;
constexpr float kSmall = 0.15f, kSmallMore = 0.12f, kSmallMost = 0.9f;
constexpr float kOwnAfter = 0.9f, kOwnWithin = 4.5f;

class Pace {
 public:
  void NewSong() { *this = Pace{}; }
  void Tick(float dt) { t += dt; }
  float Chance(Trick const& k, float keen) const {
    if (k.kind == Kind::None || t < next) return 0;
    return std::clamp((k.big ? kBig : std::min(kSmallMost, kSmall + kSmallMore * (t - next))) * keen, 0.0f, 0.95f);
  }
  void Seen() { seen++; }
  void Said(float roll) { next = t + kApart + kApartMore * roll, said++; }
  int Count() const { return said; }
  int Tricks() const { return seen; }

 private:
  float t = 0, next = kNotBefore;
  int said = 0, seen = 0;
};

class Rate {
 public:
  void Tick(float dt) { t += dt, sum *= std::exp(-dt / kOver); }
  void Add() { sum += 1; }
  float PerMinute() const { return sum * 60 / (kOver * (1 - std::exp(-std::max(t, 15.0f) / kOver))); }

 private:
  static constexpr float kOver = 40;
  float t = 0, sum = 0;
};

constexpr float kPump = 1.45f;
struct Fist { float up = 0, ahead = 0, weight = 0; };
inline Fist PumpAt(float t) {
  auto ease = [](float x) { x = std::clamp(x, 0.0f, 1.0f); return x * x * (3 - 2 * x); };
  if (t < 0 || t >= kPump) return {};
  float w = ease(t / 0.25f) * (1 - ease((t - (kPump - 0.35f)) / 0.35f));
  float p = std::clamp((t - 0.22f) / 0.78f, 0.0f, 1.0f), swing = std::sin(p * 2 * 3.14159265f);
  return {0.10f + 0.16f * std::fabs(swing) * (p < 0.5f ? 1.0f : 0.8f), 0.24f + 0.04f * std::fabs(swing), w};
}

enum class Line { Praise, Big, Own };
constexpr char const* kPraise[] = {"nice trick!", "ooh, cool trick!", "that was so cool!", "slick~!", "smooth!", "how do you do that?"};
constexpr char const* kBigLines[] = {"whoa, what a trick!", "you caught it!? so cool!", "that was amazing!", "wow, that long!?"};
constexpr char const* kOwnLines[] = {"check this out!", "I know some moves too~", "my turn, look!", "watch this one~"};
inline char const* Say(Line l, Kind kind, int roll, int& last) {
  auto list = l == Line::Praise ? kPraise : l == Line::Big ? kBigLines : kOwnLines;
  int n = l == Line::Praise ? 6 : 4, i = roll % n;
  auto no = [&](int k) { return k == last || (l == Line::Big && k == 1 && kind != Kind::Throw); };
  for (int k = 0; k < n && no(i); k++) i = (i + 1) % n;
  return list[last = i];
}
}
