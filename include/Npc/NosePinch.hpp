#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>

#include "Core/Characters.hpp"
#include "Npc/HeadPat.hpp"
#include "Utils/Math.hpp"

namespace PalSaber::NosePinch {
using namespace M;

inline V3 Tip(bool eyes, float eyesUp, float top) {
  float s = std::clamp(top / 0.22f, 0.7f, 1.6f);
  if (!eyes || eyesUp < 0.01f * s || eyesUp > 0.12f * s) eyesUp = 0.05f * s;
  return v3(0, eyesUp - 0.029f * s, 0.109f * s);
}
constexpr float kOn = 0.035f, kOff = 0.055f;
constexpr float kSlip = 0.13f;
constexpr float kFrontFrom = 0.035f, kFrontTo = 0.065f, kFrontRadius = 0.025f;

inline float Distance(V3 grip, V3 along, V3 nose, V3 faceFwd) {
  bool known = len(along) > 0.5f;
  V3 a = known ? add(grip, mul(along, kFrontFrom)) : grip, b = known ? add(grip, mul(along, kFrontTo)) : grip;
  V3 ab = sub(b, a);
  float n = dot(ab, ab), u = n > 1e-8f ? std::clamp(dot(sub(nose, a), ab) / n, 0.0f, 1.0f) : 0.0f;
  if (dot(sub(grip, nose), faceFwd) < (known ? 0.02f : -0.01f)) return 9;
  return std::max(0.0f, len(sub(nose, add(a, mul(ab, u)))) - kFrontRadius);
}

using Characters::Manner;
enum class Phase { None, Held, Free, After, Lean, Boop };
enum class Cue {
  None, Start, Muffled, Puff, HandUp, WindUp, BreakFree,
  Giggle, Pout, Sulk,
  LeanIn, BoopWind, Boop, Done
};
inline char const* Name(Cue c) {
  constexpr char const* k[] = {"-", "a start", "muffled", "cheeks puffed, head shake", "hand raised", "winding up", "breaks free",
                               "rubs nose, giggles", "rubs nose, pouts", "guards nose", "leans in",
                               "boop wind-up", "boops nose", "done"};
  return k[(int)c];
}

struct BoopPlan {
  float bend = 0, crouch = 0;
  float lean = 1;
};
struct Feeling {
  float fond = 0.5f, valence = 0.6f, mischief = 0.35f;
  float shy = 0, pranks = 1;
  bool nearYou = false;
  int force = 0;
};

struct Pose {
  float pitch = 0, yaw = 0, roll = 0;
  float back = 0, side = 0, twist = 0;
  float lift = 0;
  float swat = 0, rub = 0, guard = 0, boop = 0;
  float tap = 0;
  float rx = 0, ry = 0;
  float peek = 0;
  float reach = 0, touch = 0;
  float bend = 0, crouch = 0;
  float close = 0;
};

class Pinch {
 public:
  Phase phase = Phase::None;
  float t = 0;
  float annoyed = 0;
  float guardLeft = 0;
  bool handRight = true;
  int count = 0;
  BoopPlan boop;

  static constexpr float kCalm = 20;

  bool Busy() const { return phase != Phase::None; }
  bool Held() const { return phase == Phase::Held; }
  bool Guarding() const { return guardLeft > 0; }
  void Seed(uint32_t s) { rng = s * 2654435761u + 12345u; }

  void Start(Manner m, Feeling const& f, bool rightHand) {
    manner = m, feel = f, handRight = rightHand;
    count++, annoyed += 1;
    Enter(Phase::Held);
    bool dry = m == Manner::Dry;
    startle = R(0.8f, 1.25f) * (dry ? 0.45f : 1.0f);
    turn = R(0, 1) < 0.5f ? -1.0f : 1.0f;
    eyes = Differ(lastEyes, 3);
    puffAt = R(0.9f, 1.6f), handAt = puffAt + R(0.25f, 0.8f), freeAt = R(3.6f, 4.7f);
    if (R(0, 1) < 0.25f) std::swap(puffAt, handAt);
    float at = puffAt + 0.15f;
    for (nShakes = 0; nShakes < 4 && at < freeAt - 0.7f; nShakes++) {
      auto& k = shakes[nShakes];
      k = {at, R(0.35f, 0.7f), R(2.3f, 3.3f), R(8, 13) * (dry ? 0.4f : 1.0f), R(0, 1) < 0.5f ? -1.0f : 1.0f};
      at += k.len + R(0.25f, 0.75f);
    }
    at = handAt + 0.35f;
    int most = dry ? 2 : 9;
    for (nTaps = 0; nTaps < most && at < freeAt - 0.15f; nTaps++) {
      taps[nTaps] = {at, dry ? R(0.7f, 1.0f) : R(0.20f, 0.36f), R(0.7f, 1.0f)};
      at += taps[nTaps].len + (R(0, 1) < 0.25f ? R(0.25f, 0.5f) : 0.0f);
    }
    said = 0;
  }
  void LetGo() {
    if (phase != Phase::Held) return;
    heldFor = t;
    After_(heldFor < 0.35f ? R(0.8f, 1.2f) : R(1.3f, 2.3f));
    next = std::exchange(cue, Cue::None);
  }
  void Drop() { phase = Phase::None, guardLeft = 0, cue = next = Cue::None; }
  void Stop() { Drop(), now = {}; }

  Cue Step(float dt, V3 off) {
    annoyed = std::max(0.0f, annoyed - dt / kCalm);
    guardLeft = std::max(0.0f, guardLeft - dt);
    cue = std::exchange(next, Cue::None);
    if (phase != Phase::None) t += dt;
    Pose want;
    switch (phase) {
      case Phase::None: break;
      case Phase::Held: want = Held_(off); break;
      case Phase::Free: want = Free_(); break;
      case Phase::After: want = Rub_(); break;
      case Phase::Lean: want = Lean_(); break;
      case Phase::Boop: want = Boop_(); break;
    }
    if (Guarding() && phase != Phase::Held) {
      float in = std::min(1.0f, guardLeft / 0.5f);
      if (phase != Phase::After || t > rubFor * 0.6f) want.guard = in, want.rub *= 1 - in;
      want.pitch += 4 * in, want.yaw += 5 * turn * in;
      if ((peekAt -= dt) < -peekFor) peekAt = R(1.8f, 4.5f), peekFor = R(0.6f, 1.2f);
      if (peekAt < 0) {
        float u = -peekAt / peekFor, w = Ease(u / 0.35f) * (1 - Ease((u - 0.8f) / 0.2f)) * in;
        want.peek = w, want.pitch -= 6 * w, want.yaw -= 6 * turn * w, want.roll += 3 * turn * w;
      }
    }
    float h = damp(phase == Phase::Boop ? 40.0f : 30.0f, dt), a = damp(13, dt);
    auto to = [](float& v, float w, float k) { v += (w - v) * k; };
    to(now.pitch, want.pitch, h), to(now.yaw, want.yaw, h), to(now.roll, want.roll, h);
    to(now.back, want.back, h), to(now.side, want.side, h), to(now.twist, want.twist, h), to(now.lift, want.lift, h);
    to(now.swat, want.swat, a), to(now.rub, want.rub, a), to(now.guard, want.guard, a), to(now.boop, want.boop, a);
    to(now.tap, want.tap, h), to(now.rx, want.rx, h), to(now.ry, want.ry, h), to(now.reach, want.reach, h), to(now.touch, want.touch, h), to(now.bend, want.bend, a), to(now.crouch, want.crouch, a), to(now.peek, want.peek, h);
    if (phase == Phase::Boop) now.close = want.close;
    return cue;
  }
  Pose const& Now() const { return now; }
  int Eyes() const { return eyes; }
  float HeldFor() const { return heldFor; }
  float Pull() const { return std::clamp(std::abs(now.yaw) / 12 + 0.4f * now.tap * now.swat + std::max(0.0f, now.back - 2) / 8, 0.0f, 1.0f); }
  int Differ(int& last, int n) {
    int p = std::min((int)(R(0, 1) * (last < 0 ? n : n - 1)), n - 1);
    if (last >= 0 && p >= last) p++;
    return last = std::min(p, n - 1);
  }

 private:
  struct Shake { float at, len, hz, deg, dir; };
  struct Tap { float at, len, hard; };
  Manner manner = Manner::Playful;
  Feeling feel;
  uint32_t rng = 1;
  Cue cue = Cue::None, next = Cue::None;
  Pose now;
  float startle = 1, turn = 1, puffAt = 1, handAt = 1.5f, freeAt = 4, heldFor = 0, rubFor = 1.5f, leanFor = 1.8f;
  int eyes = 0, lastEyes = -1, said = 0, nShakes = 0, nTaps = 0, nStrokes = 0;
  float peekAt = 3, peekFor = 1;
  bool leanNext = false, boopNext = false;
  Shake shakes[4] = {};
  Tap taps[9] = {}, strokes[7] = {};

  float R(float a, float b) {
    rng = rng * 1664525u + 1013904223u;
    return a + (b - a) * ((rng >> 8) * (1.0f / 16777216.0f));
  }
  static float Ease(float x) { return smoothstep(clamp01(x)); }
  static float Bump(float x) { return x <= 0 || x >= 1 ? 0.0f : std::sin(x * PI); }
  void Enter(Phase p) { phase = p, t = 0; }
  void Say(int nth, float at, Cue c) {
    if (cue == Cue::None && !(said >> nth & 1) && t >= at) said |= 1 << nth, cue = c;
  }

  static void Follow(Pose& p, V3 off, float w) {
    float l = len(off);
    if (l < 1e-4f) return;
    V3 o = mul(off, w * 0.045f * std::tanh(l / 0.045f) / l);
    p.side += o.x / 0.4f * RAD, p.back -= o.z / 0.4f * RAD;
    p.roll -= o.x * 110, p.yaw += o.x * 90, p.pitch -= o.y * 220;
  }

  Pose Held_(V3 off) {
    Pose p;
    float back = Ease(t / 0.09f) * (t < 0.09f ? 1.0f : 0.4f + 0.6f * std::exp(-(t - 0.09f) * 6)) * startle;
    p.pitch = -10 * back, p.back = 7 * back, p.lift = 11 * back, p.roll = 2.5f * turn * back;
    if (t > 0.12f) p.yaw += 2.2f * startle * std::sin((t - 0.12f) * 36) * std::exp(-(t - 0.12f) * 5);
    Follow(p, off, 1);
    for (int i = 0; i < nShakes; i++) {
      auto& k = shakes[i];
      float u = (t - k.at) / k.len, e = Bump(u);
      if (e <= 0) continue;
      float s = k.dir * std::sin(2 * PI * k.hz * (t - k.at));
      p.yaw += k.deg * e * s, p.roll -= 0.35f * k.deg * e * s, p.twist += 0.3f * k.deg * e * s;
    }
    float strain = Ease((t - puffAt) / std::max(0.5f, freeAt - puffAt));
    p.back += 2.5f * strain, p.lift += 4 * strain;
    if (t > handAt) {
      p.swat = Ease((t - handAt) / 0.3f);
      for (int i = 0; i < nTaps; i++) {
        float u = (t - taps[i].at) / taps[i].len;
        if (u < 0 || u >= 1) continue;
        p.tap = taps[i].hard * (manner == Manner::Dry ? Ease(u / 0.35f) * (1 - Ease((u - 0.75f) / 0.25f)) : u < 0.3f ? Ease(u / 0.3f) : 1 - Ease((u - 0.42f) / 0.58f));
        p.twist += (handRight ? -1.0f : 1.0f) * 2 * p.tap;
      }
    }
    if (float w = (t - (freeAt - 0.26f)) / 0.26f; w > 0)
      p.pitch += 9 * Ease(w), p.back -= 6 * Ease(w), p.lift += 5 * Ease(w), p.yaw -= 6 * turn * Ease(w);
    Say(0, 0, Cue::Start), Say(1, 0.28f, Cue::Muffled), Say(2, puffAt, Cue::Puff), Say(3, handAt, Cue::HandUp), Say(4, freeAt - 0.26f, Cue::WindUp);
    if (t >= freeAt) heldFor = t, Enter(Phase::Free), cue = Cue::BreakFree;
    return p;
  }
  Pose Free_() {
    Pose p;
    float big = manner == Manner::Dry ? 0.5f : 1.0f;
    float s = std::sin(2 * PI * 3.1f * t) * std::exp(-t * 3.0f);
    p.yaw = 21 * big * turn * s, p.roll = -7 * big * turn * s, p.twist = 7 * big * turn * s;
    p.back = 11 * big * std::exp(-t * 4) * Ease(t / 0.07f), p.pitch = -5 * big * std::exp(-t * 5), p.lift = 8 * big * (1 - Ease(t / 0.5f));
    if (t > (manner == Manner::Dry ? 0.45f : 0.7f)) After_(R(1.4f, 2.4f));
    return p;
  }

  void After_(float rub) {
    Enter(Phase::After);
    rubFor = 0.3f + rub;
    float at = 0.32f;
    for (nStrokes = 0; nStrokes < 7 && at < rubFor - 0.1f; nStrokes++) {
      strokes[nStrokes] = {at, R(0.22f, 0.42f), R(0.6f, 1.2f)};
      at += strokes[nStrokes].len * (R(0, 1) < 0.2f ? 1.6f : 1.0f);
    }
    leanNext = boopNext = false;
    if (feel.force == 3 || annoyed > R(3.4f, 4.3f)) {
      cue = Cue::Sulk, guardLeft = rubFor * 0.6f + R(9, 15), annoyed = 1.5f;
      return;
    }
    bool freed = heldFor >= freeAt - 0.01f;
    float giggle = std::clamp(0.2f + 0.45f * feel.valence + 0.45f * (feel.fond - 0.4f) - (freed ? 0.45f : 0.0f) - 0.12f * annoyed - 0.1f * feel.shy, 0.05f, 0.92f);
    if (manner == Manner::Dry) giggle *= 0.5f;
    cue = R(0, 1) < giggle ? Cue::Giggle : Cue::Pout;
    if (feel.force == 2 || (!feel.force && feel.fond > 0.6f && feel.nearYou && annoyed < 2.6f && R(0, 1) < std::min(0.4f, 0.125f * feel.pranks))) boopNext = true;
    else if (feel.force == 1 || (manner == Manner::Playful && feel.fond > 0.75f && !freed && annoyed < 2.2f && cue == Cue::Giggle && R(0, 1) < 0.25f)) leanNext = true;
  }
  Pose Rub_() {
    Pose p;
    float in = Ease(t / 0.3f), out = 1 - Ease((t - rubFor) / 0.35f), w = in * out;
    p.rub = w;
    p.pitch = 8 * w + 4 * Bump(t / 0.3f), p.roll = (handRight ? 4.0f : -4.0f) * w * turn, p.lift = 4 * w;
    for (int i = 0; i < nStrokes; i++) {
      float u = (t - strokes[i].at) / strokes[i].len;
      if (u < 0 || u >= 1) continue;
      float s = std::sin(2 * PI * u) * strokes[i].hard;
      p.rx = 0.011f * s, p.ry = 0.005f * Bump(u) * strokes[i].hard;
      p.yaw = (handRight ? 2.0f : -2.0f) * s, p.pitch += 1.5f * Bump(u);
    }
    if (t >= rubFor + 0.3f) {
      if (boopNext) Enter(Phase::Boop), cue = Cue::BoopWind;
      else if (leanNext) Enter(Phase::Lean), cue = Cue::LeanIn, leanFor = R(1.5f, 2.6f);
      else Enter(Phase::None), cue = Cue::Done;
      leanNext = boopNext = false;
    }
    return p;
  }
  Pose Lean_() {
    Pose p;
    float w = Ease(t / 0.45f) * (1 - Ease((t - leanFor) / 0.4f));
    p.back = -9 * w, p.pitch = -7 * w, p.roll = 6 * turn * w;
    p.yaw = 3 * std::sin((t - 0.6f) * 13) * Bump((t - 0.6f) / 0.6f);
    if (t >= leanFor + 0.4f) Enter(Phase::None), cue = Cue::Done;
    return p;
  }
  Pose Boop_() {
    Pose p;
    float const wind = boop.bend > 1 || boop.crouch > 0.01f ? 0.95f : 0.55f, there = wind + 0.22f, tap = there + 0.12f, off = tap + 0.36f;
    float down = Ease(t / (wind + 0.1f)) * (1 - Ease((t - off - 0.1f) / 0.6f));
    p.bend = boop.bend * down, p.crouch = boop.crouch * down;
    float go = Ease((t - wind) / 0.22f), back = Ease((t - off) / 0.45f);
    p.boop = Ease((t - wind + 0.5f) / 0.35f) * (1 - Ease((t - off - 0.15f) / 0.4f));
    p.reach = go * (1 - back) - 0.12f * Bump((t - wind + 0.25f) / 0.3f);
    p.touch = Ease((t - tap) / 0.07f) * (1 - Ease((t - tap - 0.20f) / 0.1f));
    p.close = std::clamp((0.3f - boop.lean) / 0.4f, 0.0f, 1.0f);
    p.back = 3 * Ease(t / wind) * (1 - go) - 13 * boop.lean * go * (1 - back), p.twist = (handRight ? -8.0f : 8.0f) * go * (1 - back);
    p.pitch = -0.85f * p.bend - 2 * p.touch;
    p.roll = 6 * turn * Ease(t / 0.4f) * (1 - back), p.lift = 3 * go * (1 - back);
    Say(8, tap + 0.06f, Cue::Boop);
    if (t >= off + 0.75f) Enter(Phase::None), cue = Cue::Done;
    return p;
  }
};

struct Hand {
  V3 wrist, elbow, palm, fingers;
};
struct Her {
  V3 nose, faceFwd, faceUp, faceRight, right;
  float palm = 0.07f, finger = 0.15f;
  float arm = 0.42f;
};
inline Hand Blend(Hand const* h, float const* w, int n) {
  Hand o{v3(0, 0, 0), v3(0, 0, 0), v3(0, 0, 0), v3(0, 0, 0)};
  float sum = 0;
  for (int i = 0; i < n; i++) sum += w[i];
  for (int i = 0; i < n; i++) {
    if (w[i] <= 0 || sum <= 0) continue;
    float k = w[i] / sum;
    o.wrist = add(o.wrist, mul(h[i].wrist, k)), o.elbow = add(o.elbow, mul(h[i].elbow, k));
    o.palm = add(o.palm, mul(h[i].palm, k)), o.fingers = add(o.fingers, mul(h[i].fingers, k));
  }
  return o;
}
inline Hand Swat(Her const& h, V3 grip, V3 along, bool rh, float tap) {
  V3 arm = mul(h.right, rh ? 1.0f : -1.0f), up = v3(0, 1, 0);
  V3 on = add(grip, mul(along, 0.02f)), n = norm(add(arm, mul(up, 0.45f)));
  Hand o;
  o.palm = mul(n, -1);
  V3 f = norm(add(add(mul(h.faceFwd, 0.75f), mul(up, 0.55f)), mul(arm, -0.15f)));
  o.fingers = norm(sub(f, mul(n, dot(f, n))));
  o.fingers = norm(add(o.fingers, mul(n, 0.35f * (1 - tap))));
  o.wrist = sub(add(on, mul(n, 0.08f + 0.06f * (1 - tap))), mul(o.fingers, 1.15f * h.palm));
  o.elbow = norm(add(mul(arm, 0.7f), mul(up, -0.8f)));
  return o;
}
inline Hand Rub(Her const& h, bool rh, float rx, float ry) {
  V3 arm = mul(h.faceRight, rh ? 1.0f : -1.0f);
  Hand o;
  o.fingers = norm(add(add(mul(h.faceUp, 0.55f), mul(arm, -0.8f)), mul(h.faceFwd, -0.1f)));
  o.palm = mul(h.faceFwd, -1);
  V3 at = add(h.nose, add(add(mul(h.faceRight, rx), mul(h.faceUp, ry)), mul(h.faceFwd, 0.014f)));
  o.wrist = sub(at, mul(o.fingers, 1.9f * h.palm));
  o.elbow = norm(add(mul(h.right, rh ? 0.75f : -0.75f), v3(0, -0.75f, 0)));
  return o;
}
inline Hand Guard(Her const& h, bool rh, float peek) {
  V3 arm = mul(h.faceRight, rh ? 1.0f : -1.0f);
  Hand o;
  o.fingers = norm(add(add(mul(h.faceUp, 0.3f), mul(arm, -0.95f)), mul(h.faceFwd, -0.15f)));
  o.palm = mul(h.faceFwd, -1);
  o.wrist = sub(add(h.nose, add(mul(h.faceFwd, 0.018f), mul(h.faceUp, -0.012f - 0.035f * peek))), mul(o.fingers, 0.95f * h.palm));
  o.elbow = norm(add(mul(h.right, rh ? 0.75f : -0.75f), v3(0, -0.75f, 0)));
  return o;
}
constexpr float kDown = 0.07f, kAhead = 0.155f, kBefore = 0.0535f, kStop = 0.15f;
constexpr float kWristMost = 60;
inline V3 BoopFinger(V3 toYou, V3 arm) { return norm(add(add(mul(toYou, 0.50f), v3(0, 0.74f, 0)), mul(arm, -0.45f))); }
inline BoopPlan PlanBoop(HeadPat::Her const& her, bool rh, float eyeUp, float stand, float tipLen, float armLen, bool mayBend) {
  BoopPlan b;
  if (mayBend && eyeUp < her.eyes.y - 0.08f) {
    float best = 1e9f;
    for (float bend : {0.0f, 10.0f, 16.0f, 22.0f, 28.0f})
      for (float crouch : {0.0f, 0.04f, 0.08f, 0.12f, 0.15f}) {
        V3 e = HeadPat::Bent(her.eyes, her, bend, crouch, 0);
        if (stand - e.z < 0.30f) continue;
        float cost = 4 * std::max(0.0f, e.y - eyeUp - 0.05f) + 0.004f * bend + 0.7f * crouch;
        if (cost < best) best = cost, b.bend = bend, b.crouch = crouch;
      }
  }
  V3 sh = HeadPat::Bent(her.shoulder[rh], her, b.bend, b.crouch, 0);
  V3 tip = v3(0, eyeUp - kDown, stand - kAhead - kBefore), wrist = sub(tip, mul(BoopFinger(v3(0, 0, 1), v3(rh ? 1.0f : -1.0f, 0, 0)), tipLen));
  b.lean = std::clamp((len(sub(wrist, sh)) - 0.82f * armLen) / 0.09f, -0.7f, 1.0f);
  return b;
}
inline Hand Boop(Her const& h, V3 shoulder, V3 eye, bool rh, Pose const& p) {
  V3 up = v3(0, 1, 0), toHer = flat(sub(h.nose, eye)), arm = mul(h.right, rh ? 1.0f : -1.0f);
  toHer = len(toHer) > 0.01f ? norm(toHer) : mul(h.faceFwd, -1);
  V3 on = add(eye, add(mul(toHer, kAhead), mul(up, -kDown))), before = add(on, mul(toHer, kBefore));
  V3 start = add(shoulder, add(add(mul(toHer, -0.20f), mul(up, -0.06f)), mul(arm, 0.03f)));
  V3 tip = lerp(start, before, p.reach);
  tip = add(sub(tip, mul(up, 0.04f * std::sin(clamp01(p.reach) * PI))), mul(sub(on, before), p.touch));
  tip.y = std::min(tip.y, eye.y - kDown);
  if (V3 d = sub(tip, eye); len(d) < kStop) tip = add(eye, mul(norm(add(d, mul(toHer, 1e-3f))), kStop));
  Hand o;
  o.fingers = BoopFinger(mul(toHer, -1), arm);
  o.elbow = norm(add(mul(arm, 0.6f + 0.4f * p.close), mul(up, -0.85f + 0.5f * p.close)));
  for (int i = 0; i < 4; i++) {
    o.wrist = sub(tip, mul(o.fingers, h.finger));
    V3 to = sub(o.wrist, shoulder), dir = norm(to), pole = norm(sub(o.elbow, mul(dir, dot(o.elbow, dir))));
    float half = 0.5f * h.arm, d = std::min(len(to), 0.998f * h.arm);
    V3 fore = norm(sub(o.wrist, add(shoulder, add(mul(dir, 0.5f * d), mul(pole, std::sqrt(std::max(0.0f, half * half - 0.25f * d * d)))))));
    float bent = std::acos(std::clamp(dot(fore, o.fingers), -1.0f, 1.0f)) * RAD;
    if (bent <= kWristMost) break;
    o.fingers = norm(lerp(o.fingers, fore, (bent - kWristMost + 2) / bent));
  }
  o.wrist = sub(tip, mul(o.fingers, h.finger));
  o.palm = norm(sub(mul(up, -1), mul(o.fingers, dot(mul(up, -1), o.fingers))));
  return o;
}
inline Hand ArmFor(Pose const& o, Her const& h, V3 grip, V3 along, V3 shoulder, V3 eye, bool rh, float& weight) {
  Hand hands[4] = {Swat(h, grip, along, rh, o.tap), Rub(h, rh, o.rx, o.ry), Guard(h, rh, o.peek), Boop(h, shoulder, eye, rh, o)};
  float w[4] = {o.swat, o.rub, o.guard, o.boop};
  weight = std::min(1.0f, o.swat + o.rub + o.guard + o.boop);
  return Blend(hands, w, 4);
}
}
