#pragma once
#include <algorithm>
#include <array>
#include <cmath>

#include "Utils/Math.hpp"

namespace PalSaber::BallGame {
using namespace M;

constexpr float kRadius = 0.0475f;
constexpr float kGravity = 6.0f;

struct Ball {
  V3 pos{0, 0, 0}, vel{0, 0, 0};
  int bounces = 0;
  bool resting = false;
};
inline V3 At(V3 pos, V3 vel, float t) { return add(pos, add(mul(vel, t), v3(0, -0.5f * kGravity * t * t, 0))); }

inline void Fly(Ball& b, float floorY, float dt) {
  if (b.resting || dt <= 0) return;
  int steps = std::max(1, (int)std::ceil(dt * 240));
  float h = dt / steps;
  for (int i = 0; i < steps && !b.resting; i++) {
    b.pos = At(b.pos, b.vel, h);
    b.vel.y -= kGravity * h;
    if (b.pos.y > floorY + kRadius) continue;
    b.pos.y = floorY + kRadius;
    if (b.vel.y < 0) {
      if (b.vel.y < -0.5f) b.bounces++, b.vel = v3(b.vel.x * 0.75f, -b.vel.y * 0.55f, b.vel.z * 0.75f);
      else {
        b.bounces = std::max(b.bounces, 1);
        float k = std::exp(-2.5f * h);
        b.vel = v3(b.vel.x * k, 0, b.vel.z * k);
        if (len(b.vel) < 0.06f) b.vel = v3(0, 0, 0), b.resting = true;
      }
    }
  }
}

inline void BounceOff(Ball& b, V3 normal, float keep) {
  float in = dot(b.vel, normal);
  if (in < 0) b.vel = add(mul(sub(b.vel, mul(normal, in)), 0.5f), mul(normal, -in * keep));
}

inline V3 Toss(V3 from, V3 to, float speed) {
  V3 d = sub(to, from);
  float t = std::clamp(len(flat(d)) / std::max(0.5f, speed), 0.55f, 1.3f);
  return v3(d.x / t, d.y / t + 0.5f * kGravity * t, d.z / t);
}
inline V3 Helped(V3 pos, V3 vel, V3 target) {
  V3 d = flat(sub(target, pos)), v = flat(vel);
  float dist = len(d), speed = len(v);
  if (dist < 0.3f || speed < 0.6f || dot(v, d) < 0.7f * dist * speed) return vel;
  float t = dist / speed;
  V3 ideal = v3(d.x / t, (target.y - pos.y) / t + 0.5f * kGravity * t, d.z / t);
  V3 off = sub(ideal, vel);
  float most = 0.35f * len(vel), l = 0.65f * len(off);
  return add(vel, mul(off, 0.65f * (l > most ? most / l : 1.0f)));
}

class HandSpeed {
 public:
  void Reset() { n = 0; }
  void Add(V3 p, float dt) {
    clock += dt;
    at[head] = p, when[head] = clock;
    head = (head + 1) % kSize, n = std::min(n + 1, kSize);
  }
  V3 Get() const {
    V3 a = Over(0.0f, 0.065f), b = Over(0.04f, 0.105f);
    return len(b) > len(a) ? lerp(a, b, 0.6f) : a;
  }

 private:
  static constexpr int kSize = 24;
  V3 Over(float from, float to) const {
    float st = 0, stt = 0, m = 0;
    V3 sp{0, 0, 0}, stp{0, 0, 0};
    for (int i = 0; i < n; i++) {
      int k = (head - 1 - i + 2 * kSize) % kSize;
      float age = clock - when[k];
      if (age < from - 1e-4f) continue;
      if (age > to && m >= 2) break;
      st += -age, stt += age * age, m += 1;
      sp = add(sp, at[k]), stp = add(stp, mul(at[k], -age));
    }
    float den = m * stt - st * st;
    return m < 2 || den < 1e-7f ? v3(0, 0, 0) : mul(sub(mul(stp, m), mul(sp, st)), 1 / den);
  }
  std::array<V3, kSize> at{};
  std::array<float, kSize> when{};
  int head = 0, n = 0;
  float clock = 0;
};

class YourHands {
 public:
  struct Hand {
    bool found = false, busy = false, grip = false;
    bool saber = false;
    V3 pos{0, 0, 0};
  };
  struct Input {
    Hand hand[2];
    V3 head, forward;
    bool mayTake = false;
    Ball const* loose = nullptr;
  };
  enum class Do { None, Take, Catch, PickUp, Throw, Drop, PutBack };
  struct Event {
    Do what = Do::None;
    int hand = 0;
    V3 vel{0, 0, 0};
  };
  static constexpr float kEarly = 0.4f;
  static constexpr float kCatch = 0.24f;
  static constexpr float kHeld = 0.13f;
  static constexpr float kFloor = 0.32f;
  static constexpr float kThrow = 1.0f;
  static constexpr float kBoost = 1.25f;

  int Holding() const { return holding; }
  bool Owns(int h) const { return holding == h || quiet[h] > 0; }
  float BallNear(int h) const { return near[h]; }
  void Let(int h) {
    if (holding == h) holding = -1, quiet[h] = 0.7f;
  }
  void Give(int h) { holding = h, speed.Reset(); }
  void Reset() { *this = YourHands{}; }

  Event Update(Input const& in, float dt) {
    Event e;
    if (dt <= 0) return e;
    V3 f = flat(in.forward);
    if (len(f) > 0.2f) {
      f = norm(f);
      facing = seen ? lerp(facing, f, damp(0.5f, dt)) : f;
      now = f;
      seen = true;
    }
    for (int h = 0; h < 2; h++) {
      auto& i = in.hand[h];
      quiet[h] = std::max(0.0f, quiet[h] - dt);
      near[h] = 9;
      bool pressed = i.found && i.grip && !was[h], let = was[h] && !(i.found && i.grip);
      since[h] = pressed ? 0 : since[h] + dt;
      was[h] = i.found && i.grip;
      if (holding == h) {
        if (i.found) speed.Add(i.pos, dt);
        if (!let) continue;
        holding = -1;
        quiet[h] = 0.7f;
        V3 v = i.found ? speed.Get() : v3(0, 0, 0);
        e.hand = h;
        e.vel = mul(v, kBoost);
        e.what = len(v) > kThrow ? Do::Throw : AtHip(h, i.pos, in.head) ? Do::PutBack : Do::Drop;
        if (float l = len(e.vel); l > 11) e.vel = mul(e.vel, 11 / l);
        return e;
      }
      if (!i.found) continue;
      if (in.loose) {
        V3 b = in.loose->pos, back = mul(in.loose->vel, -dt), off = sub(i.pos, b);
        float k = dot(back, back) > 1e-8f ? clamp01(dot(off, back) / dot(back, back)) : 0;
        near[h] = len(sub(off, mul(back, k)));
        bool flying = !in.loose->resting && in.loose->bounces == 0;
        if (flying && near[h] < 0.5f) quiet[h] = std::max(quiet[h], 0.4f);
        float reach = !i.grip || (i.saber && since[h] >= kEarly) ? 0 : since[h] < kEarly ? (flying ? kCatch : kFloor) : flying ? kHeld : 0;
        if (holding < 0 && !i.busy && near[h] < reach) {
          Take(h);
          return {flying ? Do::Catch : Do::PickUp, h, v3(0, 0, 0)};
        }
      }
      if (holding < 0 && pressed && in.mayTake && !i.busy && AtHip(h, i.pos, in.head)) {
        Take(h);
        return {Do::Take, h, v3(0, 0, 0)};
      }
    }
    return e;
  }

  bool AtHip(int h, V3 p, V3 head) const {
    V3 r = sub(p, head);
    if (r.y > -0.45f || r.y < -1.0f) return false;
    for (V3 f : {now, norm(facing)}) {
      float ahead = dot(r, f), out = (r.x * f.z - r.z * f.x) * (h == 1 ? 1 : -1);
      if (ahead < 0.09f && ahead > -0.5f && out > 0.04f && out < 0.5f) return true;
    }
    return false;
  }

 private:
  void Take(int h) {
    holding = h;
    speed.Reset();
  }
  int holding = -1;
  bool was[2] = {true, true};
  float since[2] = {9, 9}, quiet[2] = {0, 0}, near[2] = {9, 9};
  HandSpeed speed;
  V3 facing{0, 0, 1}, now{0, 0, 1};
  bool seen = false;
};

struct Plan {
  bool ok = false, right = true;
  float in = 0;
  V3 at{0, 0, 0};
  V3 step{0, 0, 0};
  float crouch = 0;
  float cost = 1e9f;
};
inline Plan PlanCatch(Ball const& b, V3 const shoulder[2], V3 front, float arm, float floorY, float mostStep, float mostCrouch,
                      float delay) {
  Plan best;
  V3 side = v3(front.z, 0, -front.x);
  for (float t = std::max(0.06f, delay); t < 2.0f; t += 0.02f) {
    V3 p = At(b.pos, b.vel, t);
    if (p.y < floorY + 0.35f) break;
    for (int r = 0; r < 2; r++) {
      V3 d = sub(p, shoulder[r]);
      float ahead = dot(d, front), out = dot(d, side) * (r ? 1 : -1);
      if (ahead < 0.12f || out < -0.28f) continue;
      Plan c;
      float reach = arm * 0.93f;
      c.crouch = std::clamp(-d.y - reach * 0.8f, 0.0f, mostCrouch);
      float dy = d.y + c.crouch;
      if (std::abs(dy) > reach * 0.97f) continue;
      float most = std::sqrt(reach * reach - dy * dy), far = len(flat(d)), step = std::max(0.0f, far - most);
      if (step > std::min(mostStep, 1.1f * std::max(0.0f, t - delay))) continue;
      c.step = far > 1e-3f ? mul(flat(d), step / far) : v3(0, 0, 0);
      c.ok = true, c.right = r == 1, c.in = t, c.at = p;
      c.cost = 2.5f * step + 1.5f * c.crouch + std::abs(len(sub(d, c.step)) - arm * 0.72f) + 0.6f * std::max(0.0f, 0.02f - out) +
               0.4f * std::abs(dy + 0.12f) + (t < delay + 0.18f ? 0.5f : 0.0f);
      if (c.cost < best.cost) best = c;
    }
  }
  return best;
}
inline float Chance(float speed, float skill, bool stepping) {
  float easy = 4.6f + 1.2f * skill;
  float p = 0.98f - 0.28f * std::max(0.0f, speed - easy);
  return std::clamp(p - (stepping ? 0.06f : 0.0f), 0.0f, 0.98f);
}
inline bool Touches(V3 ball, V3 feet, V3 head, V3& normal, bool& onHead) {
  V3 a = add(feet, v3(0, 0.15f, 0)), b = add(head, v3(0, 0.10f, 0)), d = sub(b, a);
  float k = clamp01(dot(sub(ball, a), d) / std::max(1e-4f, dot(d, d)));
  V3 off = sub(ball, add(a, mul(d, k)));
  onHead = ball.y > head.y - 0.06f;
  if (len(off) > (onHead ? 0.12f : 0.13f) + kRadius) return false;
  normal = norm(off);
  return true;
}

class Rally {
 public:
  enum class Mark { None, Ten, TwentyFive, Fifty, Hundred, Record };
  int Count() const { return count; }
  int Best() const { return best; }
  void SetBest(int b) { best = std::max(0, b), old = best; }
  void Set(int n) { count = std::max(0, n); }
  Mark Caught() {
    count++;
    bool record = count == old + 1 && old >= 10;
    best = std::max(best, count);
    if (count % 100 == 0) return Mark::Hundred;
    if (count == 50) return Mark::Fifty;
    if (count == 25) return Mark::TwentyFive;
    if (count == 10) return Mark::Ten;
    return record ? Mark::Record : Mark::None;
  }
  int Broken() {
    int was = count;
    count = 0;
    old = best;
    return was;
  }

 private:
  int count = 0, best = 0, old = 0;
};
class Pace {
 public:
  float Speed() const { return speed; }
  void YouCaught() { speed = std::min(3.6f, speed + 0.09f); }
  void YouMissed() { speed = std::max(1.9f, speed - 0.35f); }

 private:
  float speed = 2.4f;
};
}
