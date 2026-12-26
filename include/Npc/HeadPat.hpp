#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

#include "Utils/Math.hpp"

namespace PalSaber::HeadPat {

enum class Spot { Top, Side, Shoulder };
inline char const* Name(Spot s) {
  return s == Spot::Top ? "the top of the head" : s == Spot::Side ? "the side of the head" : "the shoulder";
}

constexpr float kRise = 0.05f;
constexpr float kShrug = 12;
constexpr float kShrugUp = 0.01f;
constexpr float kLeanArm = 0.22f;
constexpr float kEasy = 0.85f;
constexpr float kComfy = 0.95f;
constexpr float kShort = 0.05f;

struct Frame {
  M::V3 at, out, fingers, stroke, side, hover, elbow;
  float strokeLen = 1;
};

inline Frame Contact(Spot s, M::V3 eye, M::V3 fwd, M::V3 right, bool rightHand, float sideUp = 0.03f) {
  using namespace M;
  V3 up = v3(0, 1, 0), toHer = mul(fwd, -1), arm = mul(right, rightHand ? 1.0f : -1.0f);
  Frame f;
  switch (s) {
    case Spot::Top:
      f.at = add(eye, add(mul(up, 0.125f), mul(fwd, 0.045f)));
      f.out = up, f.fingers = fwd, f.stroke = arm, f.side = fwd, f.strokeLen = 0.75f;
      f.hover = add(mul(up, 0.08f), add(mul(arm, 0.15f), mul(toHer, 0.02f)));
      f.elbow = norm(add(mul(arm, 0.95f), add(mul(up, 0.1f), mul(toHer, 0.2f))));
      break;
    case Spot::Side:
      f.at = add(eye, add(mul(up, sideUp), add(mul(fwd, 0.045f), mul(arm, 0.095f))));
      f.out = arm, f.fingers = norm(add(mul(up, 0.85f), mul(fwd, 0.5f))), f.stroke = norm(add(mul(fwd, 0.6f), mul(up, -0.8f)));
      f.side = up, f.strokeLen = 0.5f;
      f.hover = add(mul(arm, 0.09f), add(mul(toHer, 0.05f), mul(up, -0.03f)));
      f.elbow = norm(add(mul(arm, 0.8f), add(mul(up, -0.5f), mul(toHer, 0.2f))));
      break;
    default:
      f.at = add(eye, add(mul(up, -0.20f), add(mul(fwd, 0.02f), mul(arm, 0.15f))));
      f.out = up, f.fingers = fwd, f.stroke = mul(arm, -1), f.side = fwd, f.strokeLen = 0.6f;
      f.hover = add(mul(up, 0.09f), add(mul(toHer, 0.05f), mul(arm, 0.09f)));
      f.elbow = norm(add(mul(arm, 0.8f), add(mul(up, -0.55f), mul(toHer, 0.15f))));
  }
  return f;
}

struct Her {
  M::V3 shoulder[2];
  float reach[2] = {0.45f, 0.45f};
  float hips = 0.9f;
  M::V3 eyes{0, 1.42f, 0.02f};
};

constexpr float kFaceGap = 0.20f, kFaceUp = 28;
inline bool Low(Her const& her, float eyeUp) { return eyeUp < 0.5f * (her.shoulder[0].y + her.shoulder[1].y) - 0.05f; }

inline M::V3 Bent(M::V3 p, Her const& her, float bend, float crouch, float lean) {
  using namespace M;
  float a1 = bend > 0 ? 0.45f * (bend + lean) : 0, a2 = bend > 0 ? 0.55f * (bend + lean) : lean;
  auto tip = [](float& y, float& z, float py, float pz, float deg) {
    float c = std::cos(deg * DEG), s = std::sin(deg * DEG), dy = y - py, dz = z - pz;
    y = py + dy * c - dz * s, z = pz + dz * c + dy * s;
  };
  float y = p.y, z = p.z;
  float sy = 0.5f * (her.shoulder[0].y + her.shoulder[1].y) - kLeanArm, sz = 0.5f * (her.shoulder[0].z + her.shoulder[1].z);
  tip(y, z, her.hips, 0, a1), tip(sy, sz, her.hips, 0, a1);
  tip(y, z, sy, sz, a2);
  return v3(p.x, y - crouch, z);
}
inline bool FaceSeen(Her const& her, float eyeUp, float stand, float bend, float crouch, float lean = 0) {
  M::V3 e = Bent(her.eyes, her, bend, crouch, lean);
  float gap = stand - e.z, up = e.y - eyeUp;
  return gap >= kFaceGap && up <= gap * std::tan(kFaceUp * M::DEG) && up >= -0.05f;
}

struct Fit {
  Spot spot = Spot::Shoulder;
  bool ok = false;
  float stand = 0.45f;
  float rise = 0;
  float lean = 0;
  float shrug = 0;
  float bend = 0, crouch = 0;
  float sideUp = 0.03f;
  float shortBy = 0;
};

inline float Past(Spot s, Her const& her, bool rh, float eyeUp, float stand, float rise, float lean, float shrug, float sideUp, float arm = kComfy,
                  float bend = 0, float crouch = 0) {
  using namespace M;
  V3 at = Bent(her.shoulder[rh ? 1 : 0], her, bend, crouch, lean);
  at = add(at, v3(0, rise * kRise + shrug * kShrugUp, -stand));
  Frame f = Contact(s, v3(0, eyeUp, 0), v3(0, 0, 1), v3(1, 0, 0), rh, sideUp);
  return len(sub(f.at, at)) - her.reach[rh ? 1 : 0] * arm;
}

constexpr float kNearHead = 0.26f, kNearShoulder = 0.30f, kShoulderFrom = 0.40f;
inline Fit Try(Spot s, Her const& her, bool rh, float eyeUp, float from, bool fixed, bool comeDown = true) {
  bool head = s != Spot::Shoulder, low = comeDown && Low(her, eyeUp);
  static constexpr float kHeadLean[] = {6, 9, 12}, kShoulderLean[] = {3, 5}, kRises[] = {0, 0.5f, 1}, kZero[] = {0};
  static constexpr float kSideUps[] = {0.05f, 0.03f, 0.01f}, kOne[] = {0.03f};
  static constexpr float kBends[] = {15, 25, 35}, kCrouches[] = {0, 0.04f, 0.08f, 0.12f}, kLowLean[] = {0, 4};
  float const* leans = low ? kLowLean : head ? kHeadLean : kShoulderLean;
  int nLeans = low ? 2 : head ? 3 : 2;
  float const* ups = s == Spot::Side ? kSideUps : kOne;
  int nUps = s == Spot::Side ? 3 : 1;
  float const* bends = low ? kBends : kZero;
  float const* crouches = low ? kCrouches : kZero;
  int nBends = low ? 3 : 1, nCrouches = low ? 4 : 1;
  float const* rises = low ? kZero : kRises;
  int nRises = low ? 1 : 3;
  float dMin = fixed ? from : std::min(from, head ? kNearHead : kNearShoulder);
  if (low && !fixed) from = std::max(from, 0.60f);
  Fit best;
  best.spot = s, best.shortBy = 1e9f;
  for (int pass = 0; pass < 2; pass++)
    for (int ri = 0; ri < (pass ? nRises : 1); ri++)
      for (int bi = 0; bi < nBends; bi++)
        for (int ci = 0; ci < nCrouches; ci++)
          for (int k = 0; k < nLeans * 64; k++) {
            int li = pass ? k % nLeans : k / 64, di = pass ? k / nLeans : k % 64;
            float d = from - 0.02f * di;
            if (d < dMin - 1e-4f || li >= nLeans) continue;
            float rise = pass ? rises[ri] : 0, bend = bends[bi], crouch = crouches[ci];
            if (low && !FaceSeen(her, eyeUp, d, bend, crouch, leans[li])) continue;
            for (int ui = 0; ui < nUps; ui++) {
              float shrug = head && !low ? (rise > 0 ? 1.0f : 0.5f) : 0.0f;
              float past = Past(s, her, rh, eyeUp, d, rise, leans[li], shrug, ups[ui], kComfy, bend, crouch);
              float easy = Past(s, her, rh, eyeUp, d, rise, leans[li], shrug, ups[ui], kEasy, bend, crouch);
              if ((pass == 0 && easy <= 0) || (pass == 1 && (past < best.shortBy || past <= 0))) {
                best.stand = d, best.rise = rise, best.lean = leans[li], best.shrug = shrug, best.sideUp = ups[ui], best.shortBy = past;
                best.bend = bend, best.crouch = crouch;
                if (pass == 0 || past <= 0) return best.ok = true, best;
              }
            }
          }
  if (low) {
    Fit up = Try(s, her, rh, eyeUp, from, fixed, false);
    return best.shortBy <= kShort && best.shortBy <= up.shortBy ? best : up;
  }
  return best;
}

inline Fit Head(Her const& her, bool rh, float eyeUp, float from, bool fixed) {
  Fit top = Try(Spot::Top, her, rh, eyeUp, from, fixed);
  if (top.ok && top.rise <= 0.5f) return top;
  Fit side = Try(Spot::Side, her, rh, eyeUp, from, fixed);
  if (side.ok || side.shortBy <= kShort) return side.ok = true, side;
  return top.ok ? top : side;
}
inline Fit Choose(bool wantHead, Her const& her, bool rh, float eyeUp, float from, bool fixed) {
  if (wantHead)
    if (Fit h = Head(her, rh, eyeUp, from, fixed); h.ok) return h;
  Fit sh = Try(Spot::Shoulder, her, rh, eyeUp, fixed ? from : std::max(from, kShoulderFrom), fixed);
  if (!sh.ok && sh.shortBy <= kShort) sh.ok = true;
  if (!sh.ok && !wantHead)
    if (Fit h = Head(her, rh, eyeUp, from, fixed); h.ok) return h;
  return sh;
}

inline bool WantHead(int force, int last, int streak, float roll) {
  if (force) return force == 1;
  if (last >= 0 && streak >= 2) return last == 1;
  return roll < 0.5f;
}

struct Plan {
  float len = 0;
  int pats = 0;
  float at[5] = {}, lift[5] = {}, beat[5] = {};
  float side[5] = {};
  float strokeAt = 0, strokeLen = 0;
  float offAt = 0;
  float tilt = 0;
  Fit fit;
};

struct Pose {
  float x = 0, y = 0, z = 0, h = 0;
  float weight = 0, wrist = 0, lean = 0, tilt = 0, nod = 0, relaxed = 0.35f, rise = 0, shrug = 0;
  float bend = 0, crouch = 0;
};

namespace detail {
inline float Ease(float t) { t = std::clamp(t, 0.0f, 1.0f); return t * t * (3 - 2 * t); }
inline float Out(float t) { t = std::clamp(t, 0.0f, 1.0f); return 1 - (1 - t) * (1 - t); }
struct R {
  uint32_t s;
  float Next() { s = s * 1664525u + 1013904223u; return (s >> 8) * (1.0f / 16777216.0f); }
  float Range(float a, float b) { return a + (b - a) * Next(); }
};
constexpr float kReach = 0.55f;
constexpr float kSettle = 0.22f;
constexpr float kOff = 0.45f;
constexpr float kStroke = 0.06f;
}

inline Plan Make(float seconds, uint32_t seed, Fit const& fit) {
  using namespace detail;
  R r{seed * 2654435761u + 12345u};
  Plan p;
  p.fit = fit;
  p.len = std::max(1.2f, seconds);
  p.offAt = p.len - kOff;
  float from = kReach + kSettle, room = p.offAt - from;
  p.strokeLen = room > 1.1f ? r.Range(0.45f, 0.6f) : 0;
  float patRoom = room - p.strokeLen;
  p.pats = std::clamp((int)(patRoom / 0.42f), 1, 5);
  float sum = 0, w[5];
  for (int i = 0; i < p.pats; i++) sum += (w[i] = r.Range(0.8f, 1.25f));
  float t = from;
  for (int i = 0; i < p.pats; i++) {
    p.at[i] = t, p.beat[i] = patRoom * w[i] / sum, t += p.beat[i];
    p.lift[i] = (i == 0 ? r.Range(0.045f, 0.06f) : r.Range(0.025f, 0.042f)) * (i == p.pats - 1 && !p.strokeLen ? 0.8f : 1.0f);
    p.side[i] = r.Range(-0.018f, 0.018f);
  }
  p.strokeAt = t;
  p.tilt = (r.Next() < 0.5f ? -1.0f : 1.0f) * r.Range(7.0f, 12.0f) * (fit.spot == Spot::Shoulder ? 0.7f : 1.0f);
  return p;
}

inline Pose At(Plan const& p, float t) {
  using namespace detail;
  Pose o;
  float out = 1 - Ease((t - p.offAt) / kOff);
  o.tilt = p.tilt * Ease(t / 0.6f) * out;
  if (t <= 0 || t >= p.len) return o;
  float lean = p.fit.lean;
  o.rise = p.fit.rise * Ease(t / 0.5f) * out;
  o.shrug = p.fit.shrug * Ease(t / kReach) * out;
  float down = Ease(t / 0.6f) * out;
  o.bend = p.fit.bend * down, o.crouch = p.fit.crouch * down;
  if (t < kReach) {
    float u = t / kReach;
    o.weight = Ease(u);
    o.h = 1 + 0.5f * (1 - Out(u)), o.y = 0.04f * std::sin(u * 3.14159f);
    o.wrist = 20 * (1 - u);
    o.lean = lean * Ease(u) * 0.8f;
    return o;
  }
  o.weight = 1;
  if (t < kReach + kSettle) {
    float u = Out((t - kReach) / kSettle);
    o.h = 1 - u;
    o.lean = lean * (0.8f + 0.2f * u);
    return o;
  }
  o.lean = lean;
  for (int i = 0; i < p.pats; i++) {
    float u = (t - p.at[i]) / p.beat[i];
    if (u < 0 || u >= 1) continue;
    float lift = u < 0.35f ? Out(u / 0.35f) : 1 - Ease((u - 0.35f) / 0.4f);
    float prev = i ? p.side[i - 1] : 0;
    o.x = prev + (p.side[i] - prev) * Ease(u / 0.75f);
    o.y = p.lift[i] * lift;
    o.wrist = 16 * lift * (p.lift[i] / 0.05f);
    o.lean = lean - 1.2f * lift;
    o.nod = -2 * lift;
    return o;
  }
  float last = p.pats ? p.side[p.pats - 1] : 0;
  o.x = last;
  if (p.strokeLen > 0 && t < p.strokeAt + p.strokeLen) {
    float u = Ease((t - p.strokeAt) / p.strokeLen);
    o.z = kStroke * u, o.y = -0.006f * std::sin(u * 3.14159f);
    o.x = last * (1 - u);
    o.nod = 5 * std::sin(u * 3.14159f);
    o.relaxed = 0.5f;
    return o;
  }
  float z0 = p.strokeLen > 0 ? kStroke : 0;
  o.z = z0, o.x = p.strokeLen > 0 ? 0 : last;
  if (t < p.offAt) return o.relaxed = 0.5f, o;
  float u = (t - p.offAt) / kOff;
  o.y = 0.03f * Out(u / 0.4f), o.h = 1.5f * Out(u / 0.5f);
  o.weight = 1 - Ease((u - 0.4f) / 0.6f);
  o.wrist = 12 * Out(u / 0.5f);
  o.lean = lean * out;
  return o;
}

constexpr float kPalm = 0.04f, kThick = 0.015f;
struct Hand {
  M::V3 target, palm, fingers;
};
inline Hand Place(Frame const& f, Pose const& p) {
  using namespace M;
  Hand h;
  h.target = add(f.at, add(add(mul(f.out, p.y), mul(f.stroke, p.z * f.strokeLen)), add(mul(f.side, p.x), mul(f.hover, p.h))));
  float wr = p.wrist * DEG, c = std::cos(wr), s = std::sin(wr);
  h.fingers = norm(add(mul(f.fingers, c), mul(f.out, s)));
  h.palm = norm(add(mul(f.out, -c), mul(f.fingers, s)));
  h.target = sub(h.target, add(mul(h.fingers, kPalm), mul(h.palm, kThick)));
  return h;
}

}
