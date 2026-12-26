#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "Utils/Math.hpp"

namespace PalSaber::SaberGesture {
using M::V3;

enum class Kind { Point, Shoo, WaveOver, Lowered };
constexpr float kIn = 0.18f;
constexpr float kOut = 0.35f;
constexpr float kFromHead = 0.4f;
constexpr float kLeast = 1.4f;
constexpr float kWristLag = 0.04f;
inline char const* Name(Kind k) { return k == Kind::Point ? "points a saber at the spot" : k == Kind::Shoo ? "shoos with a saber" : k == Kind::WaveOver ? "beckons with a saber" : "lowers a saber"; }

struct Pose {
  V3 grip{0, 0, 0}, dir{0, 0, 1};
  float weight = 0;
  V3 lean{0, 0, 0}, shift{0, 0, 0};
  float twist = 0, crouch = 0;
  float nod = 0, tilt = 0, look = 0;
};

struct Key {
  float t = 0;
  float ext = 0, lift = 0, wide = 0, pitch = 0, yaw = 0, aim = 0;
  float twist = 0, lean = 0, crouch = 0, nod = 0, tilt = 0, look = 0;
  int ease = 0;
};

namespace detail {
inline float Ease(int e, float u) {
  u = std::clamp(u, 0.0f, 1.0f);
  if (e == 1) return 1 - (1 - u) * (1 - u) * (1 - u);
  if (e == 2) return u * u;
  return u * u * (3 - 2 * u);
}
inline Key Sample(std::vector<Key> const& k, float t) {
  if (t <= k.front().t) return k.front();
  for (size_t i = 1; i < k.size(); i++) {
    if (t > k[i].t) continue;
    Key const &a = k[i - 1], &b = k[i];
    float w = Ease(b.ease, (t - a.t) / std::max(1e-4f, b.t - a.t));
    auto L = [w](float x, float y) { return x + (y - x) * w; };
    Key r;
    r.t = t, r.ext = L(a.ext, b.ext), r.lift = L(a.lift, b.lift), r.wide = L(a.wide, b.wide), r.pitch = L(a.pitch, b.pitch);
    r.yaw = L(a.yaw, b.yaw), r.aim = L(a.aim, b.aim), r.twist = L(a.twist, b.twist), r.lean = L(a.lean, b.lean);
    r.crouch = L(a.crouch, b.crouch), r.nod = L(a.nod, b.nod), r.tilt = L(a.tilt, b.tilt), r.look = L(a.look, b.look);
    return r;
  }
  return k.back();
}
struct Rand {
  uint32_t s;
  float operator()() {
    s = s * 1664525u + 1013904223u;
    return ((s >> 8) & 0xFFFF) / 32767.5f - 1;
  }
};
inline Key With(Key k, float t, int ease) { return k.t = t, k.ease = ease, k; }
}

inline std::vector<Key> Keys(Kind kind, float dur, uint32_t seed) {
  using detail::With;
  detail::Rand r{seed * 2654435761u + 7};
  std::vector<Key> k;
  float t = 0;
  auto add = [&](Key x, float dt, int ease) { t += dt, k.push_back(With(x, t, ease)); };
  Key rest;
  switch (kind) {
    case Kind::Shoo: {
      rest = {0, .25f, -.30f, .05f, -10, 15};
      k.push_back(rest);
      add({0, .20f, -.24f, .0f, 22, 12, 0, -5, -.015f, 0, 0, 6, 0}, .22f, 0);
      int n = dur >= 1.9f && r() > -0.4f ? 3 : 2;
      for (int i = 0; i < n; i++) {
        bool last = i == n - 1;
        float s = last ? 1.0f : 0.62f + 0.18f * r(), q = r();
        Key out{0, .24f + .06f * s, -.28f + .03f * s, .14f + .10f * s, -25 - 20 * s, 45 + 20 * s, 0,
                6 + 8 * s, .02f + .02f * s, .008f + .01f * s, 6 + 6 * s, 8 + 3 * q, 1};
        add(out, 0.11f + 0.03f * std::fabs(q), 1);
        if (!last) add({0, .20f, -.24f, .02f, 18 + 8 * q, 12, 0, -2, 0, 0, 0, 6 - 2 * q, 1}, 0.24f + 0.08f * r(), 0);
        else add(With(out, 0, 0), 0.12f, 0), k.back().nod *= 0.6f, k.back().twist *= 0.8f;
      }
      break;
    }
    case Kind::Point: {
      rest = {0, .25f, -.15f, .06f, -10};
      k.push_back(rest);
      add({0, .10f, -.02f, .14f, 55, -15, 0, -3, -.01f, 0, -4, 4, 0}, .28f, 0);
      int n = dur >= 1.8f && r() > -0.4f ? 2 : 1;
      for (int i = 0; i < n; i++) {
        float s = i ? 0.7f + 0.1f * r() : 1.0f;
        add({0, .22f, -.08f - .06f * s, .24f + .12f * s, 0, 0, 1, 4 + 6 * s, .02f + .03f * s, .01f * s, 4 + 6 * s, 2, 1}, 0.13f + 0.02f * std::fabs(r()), 1);
        add({0, .20f, .0f, .18f, 0, 0, .75f, 4, .015f, 0, 2, 2, 1}, 0.22f + 0.05f * r(), 0);
      }
      add(With(k.back(), 0, 0), 0.18f, 0), k.back().look = 0, k.back().nod = 0, k.back().tilt = 9;
      break;
    }
    case Kind::WaveOver: {
      rest = {0, .20f, -.05f, .05f, 70};
      k.push_back(rest);
      add({0, .20f, .04f, -.20f, 75, -35, 0, -6, 0, 0, 0, 8, 0}, .18f, 0);
      int n = dur >= 2.2f && r() > -0.4f ? 2 : 1;
      for (int i = 0; i < n; i++) {
        float s = i ? 1.0f : 0.85f + 0.1f * r(), q = r();
        Key out{0, .28f + .06f * s, .0f, .20f + .10f * s, 60, 20 * s, 0, 12 + 8 * s, .03f * s, 0, 0, 6, 0};
        add(out, 0.28f + 0.05f * q, 0);
        out.ext += .02f, out.pitch += 6;
        add(out, 0.08f + 0.04f * std::fabs(q), 0);
        add({0, .20f, .05f, -.16f, 78, -38, 0, -6, -.02f, .006f, 5, 10, 0}, 0.22f + 0.03f * r(), 1);
      }
      break;
    }
    case Kind::Lowered: {
      rest = {0, .18f, -.42f, .14f, -55, 30};
      k.push_back(rest);
      add(rest, 0.2f, 0);
      auto w = Keys(Kind::WaveOver, dur, seed);
      float until = w[w.size() - 2].t - 0.06f;
      for (size_t i = 2; i + 2 < w.size() && w[i].t < until; i++) {
        Key x = rest;
        float out = std::clamp(w[i].wide / 0.30f, -1.0f, 1.0f);
        x.ext += .02f * out, x.wide += .025f * out, x.yaw += 5 * out, x.pitch -= 3 * out;
        if (w[i].t > t) add(x, w[i].t - t, 0);
      }
      if (until > t) add(rest, until - t, 0);
      break;
    }
  }
  k.push_back(With(k.back(), t + 0.06f, 0));
  Key end = rest;
  end.tilt = 3;
  k.push_back(With(end, t + 0.06f + kOut, 0));
  return k;
}
inline float Length(Kind kind, float room, uint32_t seed) { return Keys(kind, room, seed).back().t; }

inline float Weight(float t, float dur) {
  if (t <= 0 || t >= dur) return 0;
  float in = std::min(1.0f, t / kIn), out = std::min(1.0f, (dur - t) / kOut), k = std::min(in, out);
  return k * k * (3 - 2 * k);
}

inline V3 Forward(V3 facing, V3 lanes, V3 from, V3 spot) {
  using namespace M;
  V3 o = flat(sub(spot, from));
  if (len(o) < 0.05f) return norm(flat(facing));
  o = norm(o);
  V3 f = flat(facing);
  f = sub(f, mul(o, dot(f, o)));
  if (len(f) >= 0.5f) return norm(f);
  V3 l = flat(lanes);
  l = sub(l, mul(o, dot(l, o)));
  return len(l) > 0.05f ? norm(l) : v3(o.z, 0, -o.x);
}
inline Pose At(std::vector<Key> const& keys, float t, V3 shoulder, V3 spot, V3 fwd) {
  using namespace M;
  Pose p;
  p.weight = Weight(t, keys.back().t);
  V3 f = flat(fwd);
  f = len(f) > 0.05f ? norm(f) : v3(0, 0, 1);
  V3 o = flat(sub(spot, shoulder));
  o = sub(o, mul(f, dot(o, f)));
  o = len(o) > 0.05f ? norm(o) : v3(f.z, 0, -f.x);
  V3 up = v3(0, 1, 0);
  Key h = detail::Sample(keys, t), b = detail::Sample(keys, t - kWristLag);
  p.grip = add(add(add(shoulder, mul(f, h.ext)), mul(up, h.lift)), mul(o, h.wide));
  float pr = b.pitch * PI / 180, yr = b.yaw * PI / 180;
  V3 own = norm(add(add(mul(f, std::cos(pr) * std::cos(yr)), mul(o, std::cos(pr) * std::sin(yr))), mul(up, std::sin(pr))));
  V3 aim = norm(sub(add(spot, v3(0, 0.1f, 0)), p.grip));
  p.dir = norm(lerp(own, aim, std::clamp(b.aim, 0.0f, 1.0f)));
  p.lean = mul(o, h.lean), p.shift = mul(o, 0.4f * h.lean);
  p.twist = h.twist, p.crouch = h.crouch, p.nod = h.nod, p.tilt = h.tilt, p.look = h.look;
  return p;
}
inline Pose At(Kind kind, float t, float room, V3 shoulder, V3 spot, V3 fwd, uint32_t seed) {
  return At(Keys(kind, room, seed), t, shoulder, spot, fwd);
}

struct BodyAdd {
  V3 lean{0, 0, 0}, shift{0, 0, 0};
  float twist = 0, crouch = 0;
};
constexpr float kLeanGain = 2.5f, kTwistGain = 1.6f, kCrouchGain = 2.5f, kShiftGain = 2.0f;
inline BodyAdd BodyOf(Pose const& c, float side) {
  BodyAdd b;
  float w = c.weight;
  b.lean = M::mul(c.lean, kLeanGain * w), b.shift = M::mul(c.shift, kShiftGain * w);
  b.twist = side * c.twist * kTwistGain * w, b.crouch = c.crouch * kCrouchGain * w;
  return b;
}

inline float FromBlade(V3 point, V3 grip, V3 dir, float blade) {
  using namespace M;
  float k = std::clamp(dot(sub(point, grip), dir), 0.0f, blade);
  return len(sub(point, add(grip, mul(dir, k))));
}

inline void Blend(Pose const& g, V3 planGrip, V3 planDir, V3& grip, V3& dir) {
  using namespace M;
  grip = lerp(planGrip, g.grip, g.weight);
  V3 d = lerp(planDir, g.dir, g.weight);
  dir = len(d) > 1e-3f ? norm(d) : g.dir;
}
inline bool Fits(Kind kind, float room, uint32_t seed, V3 shoulder, V3 spot, V3 fwd, V3 head, float blade, V3 planGrip, V3 planDir) {
  if (room < kLeast) return false;
  auto keys = Keys(kind, room, seed);
  float dur = keys.back().t;
  if (dur > room + 1e-3f) return false;
  for (float t = 0; t <= dur; t += 0.01f) {
    Pose p = At(keys, t, shoulder, spot, fwd);
    V3 grip, dir;
    Blend(p, planGrip, planDir, grip, dir);
    if (FromBlade(head, grip, dir, blade) < kFromHead) return false;
  }
  return true;
}
}
