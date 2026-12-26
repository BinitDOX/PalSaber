#pragma once
#include <algorithm>
#include <cmath>

namespace PalSaber {
class FiveGesture {
 public:
  struct P { float x, y, z; };
  struct Hand {
    bool found = false, busy = false;
    P pos{0, 0, 0}, pointing{0, 0, 1};
    float palm = 0;
    float trigger = 0;
  };
  static constexpr float kLow = -0.32f, kHigh = 0.45f;
  static constexpr float kReach = 0.10f, kAside = 0.5f;
  static constexpr float kUpright = 0.6f;
  static constexpr float kSpace = 0.031f, kHold = 0.5f;
  static constexpr float kFront = 0.10f;
  static constexpr float kFast = 0.35f;
  static constexpr float kHerHead = 0.35f;

  struct Seen {
    char const* why = "no hand";
    float up = 0, reach = 0, aside = 0, tilt = 0, palm = 0, speed = 0, held = 0;
    bool near = false;
  };

  void Reset() { *this = FiveGesture{}; }
  int Update(Hand const in[2], P yourHead, P herHead, float dt) {
    if (dt <= 0) return -1;
    clock += dt;
    int asks = -1;
    P to{herHead.x - yourHead.x, 0, herHead.z - yourHead.z};
    float far = std::max(0.05f, Len(to));
    to = {to.x / far, 0, to.z / far};
    for (int h = 0; h < 2; h++) {
      Track& t = tracks[h];
      Hand const& i = in[h];
      if (!i.found) {
        t = Track{};
        continue;
      }
      P v = t.seen ? P{(i.pos.x - t.last.x) / dt, (i.pos.y - t.last.y) / dt, (i.pos.z - t.last.z) / dt} : P{9, 0, 0};
      t.last = i.pos;
      P f{i.pos.x + kFront * i.pointing.x, i.pos.y + kFront * i.pointing.y, i.pos.z + kFront * i.pointing.z};
      if (t.held <= 0) t.lo = t.hi = f;
      t.lo = {std::min(t.lo.x, f.x), std::min(t.lo.y, f.y), std::min(t.lo.z, f.z)};
      t.hi = {std::max(t.hi.x, f.x), std::max(t.hi.y, f.y), std::max(t.hi.z, f.z)};
      bool moved = Len({t.hi.x - t.lo.x, t.hi.y - t.lo.y, t.hi.z - t.lo.z}) > kSpace;
      t.speed += (Len(v) - t.speed) * (t.seen ? 1 - std::exp(-dt / 0.06f) : 1.0f);
      t.seen = true;
      if (i.trigger > 0.3f) t.triggerAt = clock;
      Seen& s = t.now;
      P rel{i.pos.x - yourHead.x, i.pos.y - yourHead.y, i.pos.z - yourHead.z};
      s.up = rel.y, s.reach = rel.x * to.x + rel.z * to.z, s.aside = rel.x * to.z - rel.z * to.x;
      s.tilt = i.pointing.y, s.palm = i.palm, s.speed = t.speed;
      P her{i.pos.x - herHead.x, i.pos.y - herHead.y, i.pos.z - herHead.z};
      s.why = i.busy                           ? "that hand is busy"
              : s.up <= kLow                   ? "hand too low"
              : s.up >= kHigh                  ? "hand too high"
              : Len(her) <= kHerHead           ? "hand at companion's head"
              : s.reach <= kReach              ? "hand not towards companion"
              : std::abs(s.aside) >= kAside    ? "hand too far to the side"
              : s.tilt <= kUpright             ? "controller not upright"
              : s.palm < -0.6f                 ? "palm facing away"
              : clock - t.triggerAt < 0.5f     ? "recent trigger press"
              : moved || t.speed >= kFast      ? "hand not still"
                                               : nullptr;
      t.held = s.why ? 0 : t.held + dt;
      s.held = t.held;
      s.near = s.why && !i.busy && s.up > kLow - 0.08f && s.up < kHigh && s.tilt > 0.35f && s.reach > 0 && t.speed < 0.6f;
      bool down = s.up < kLow - 0.1f || s.tilt < 0.2f;
      t.down = down ? t.down + dt : 0;
      if (t.down > 0.15f) t.asked = false;
      if (!s.why && t.held < kHold) s.why = "not held long enough";
      if (!s.why && !t.asked && asks < 0) asks = h, t.asked = true;
    }
    return asks;
  }
  void Again(int hand, float after) {
    tracks[hand].asked = false;
    tracks[hand].held = kHold - after;
  }
  void Spent() { tracks[0].asked = tracks[1].asked = true; }
  float DownFor(int hand) const { return tracks[hand].seen ? tracks[hand].down : 9.0f; }
  bool Raised(int hand) const {
    Seen const& s = tracks[hand].now;
    return tracks[hand].seen && s.up > kLow && s.up < kHigh && s.tilt > 0.4f && s.reach > 0.05f;
  }
  Seen const& Last(int hand) const { return tracks[hand].now; }

 private:
  struct Track {
    bool seen = false, asked = false;
    P last{0, 0, 0}, lo{0, 0, 0}, hi{0, 0, 0};
    float speed = 0, held = 0, down = 0, triggerAt = -99;
    Seen now;
  };
  static float Len(P a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
  Track tracks[2];
  float clock = 0;
};
}
