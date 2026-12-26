#pragma once
#include <algorithm>
#include <cmath>

#include "Npc/StickMan.hpp"

namespace PalSaber::TipAnims {
struct Pose {
  StickMan::Input you, them;
  bool hasThem = true;
  bool saber[2] = {false, false};
  M::V3 saberFrom[2], saberTo[2];
  bool stub[2] = {false, false};
  M::V3 stubTo[2];
  enum Mark { None, Pause, Yes, No } mark = None;
  enum Arrow { NoArrow, UpDown, LeftRight } arrow = NoArrow;
  bool ball = false;
  M::V3 ballAt;
  bool phone = false;
  M::V3 phoneFrom, phoneTo;
  float flash = 0;
  bool popper = false;
  M::V3 popperFrom, popperTo;
  float burst = 0;
  M::V3 burstAt, burstDir;
  M::V3 aim[2] = {{0, 0, 1}, {0, 0, 1}};
  bool trigger = false;
};
using Anim = Pose (*)(float t);

namespace Detail {
using namespace M;
constexpr float kPi = 3.14159265f;
inline float ease(float t) { return smoothstep(clamp01(t)); }
inline float seg(float t, float a, float b) { return clamp01((t - a) / (b - a)); }
inline V3 mix(V3 a, V3 b, float t) { return lerp(a, b, ease(t)); }
inline StickMan::Input Person(float eyes, V3 feet, V3 fwd) {
  StickMan::Input in;
  in.head = add(feet, v3(0, eyes, 0)), in.forward = fwd, in.floorY = 0;
  return in;
}
inline V3 RightOf(V3 fwd) {
  V3 f = flat(fwd);
  f = len(f) > 0.1f ? norm(f) : v3(0, 0, 1);
  return v3(f.z, 0, -f.x);
}
inline V3 Rest(StickMan::Input const& p, int h) { return add(p.head, add(mul(RightOf(p.forward), (h ? 0.24f : -0.24f)), v3(0, -0.80f, 0))); }
inline V3 Shoulder(StickMan::Input const& p, int h) {
  V3 f = norm(flat(p.forward));
  return add(p.head, add(mul(RightOf(p.forward), h ? 0.17f : -0.17f), add(mul(f, -0.08f), v3(0, -0.19f, 0))));
}
inline V3 LookAt(V3 from, V3 to) { return norm(sub(to, from)); }
inline void Hands(StickMan::Input& p, V3 l, V3 r) { p.hand[0] = p.hand[1] = true, p.handAt[0] = l, p.handAt[1] = r; }
inline StickMan::Input Bowing(float eyes, V3 feet, V3 ahead, float deg) {
  StickMan::Input in = Person(eyes, feet, ahead);
  float hipY = eyes * 0.58f, r = eyes - hipY, a = deg * kPi / 180;
  in.hipsKnown = true, in.hipsAt = add(feet, v3(0, hipY, 0));
  in.head = add(in.hipsAt, add(mul(ahead, r * std::sin(a)), v3(0, r * std::cos(a), 0)));
  in.forward = add(mul(ahead, std::cos(a + 0.35f)), v3(0, -std::sin(a + 0.35f), 0));
  return in;
}
constexpr float kYou = 1.62f, kThem = 1.50f;
}

inline Pose SaberOut(float t) {
  using namespace Detail;
  Pose p;
  p.you = Person(kYou, v3(0, 0, 0), v3(0, 0, 1));
  p.them = Person(kThem, v3(0, 0, 1.15f), v3(0, 0, -1));
  p.you.forward = LookAt(p.you.head, p.them.head);
  float arm = 0.397f * kYou;
  V3 out = add(Shoulder(p.you, 1), mul(norm(v3(-0.08f, -0.28f, 1)), arm * 1.03f));
  float up = seg(t, 0.0f, 0.13f), down = seg(t, 0.82f, 0.94f);
  V3 hand = t < 0.5f ? mix(Rest(p.you, 1), out, up) : mix(out, Rest(p.you, 1), down);
  Hands(p.you, Rest(p.you, 0), hand);
  V3 grab = add(hand, v3(0.02f, 0.06f, 0.04f));
  float reach = seg(t, 0.45f, 0.74f), keep = seg(t, 0.88f, 0.99f);
  V3 theirs = t < 0.78f ? mix(Rest(p.them, 0), grab, reach) : mix(add(out, v3(0.02f, 0.06f, 0.10f)), Rest(p.them, 0), keep);
  Hands(p.them, theirs, Rest(p.them, 1));
  V3 dir = norm(v3(0, 1, 0.15f));
  if (t < 0.78f) {
    p.saber[1] = true, p.saberFrom[1] = hand, p.saberTo[1] = add(hand, mul(mix(v3(0, -0.4f, 1), dir, up), 0.5f));
  } else {
    p.saber[0] = true, p.saberFrom[0] = theirs, p.saberTo[0] = add(theirs, mul(dir, 0.5f));
  }
  return p;
}
constexpr float kSaberOutLoop = 3.6f;

inline Pose PauseSaber(float t) {
  Pose p = SaberOut(t);
  p.mark = Pose::Pause;
  return p;
}

inline Pose DeepBow(float t) {
  using namespace Detail;
  Pose p;
  float you = 80 * (ease(seg(t, 0.05f, 0.22f)) - ease(seg(t, 0.58f, 0.72f)));
  float them = 45 * (ease(seg(t, 0.66f, 0.80f)) - ease(seg(t, 0.88f, 0.98f)));
  p.you = Bowing(kYou, v3(0, 0, 0), v3(0, 0, 1), you);
  p.them = Bowing(kThem, v3(0, 0, 1.6f), v3(0, 0, -1), them);
  if (you < 1) p.you.forward = LookAt(p.you.head, p.them.head);
  return p;
}
constexpr float kDeepBowLoop = 3.6f;

inline Pose BowBack(float t) {
  using namespace Detail;
  Pose p;
  float them = 70 * (ease(seg(t, 0.04f, 0.18f)) - ease(seg(t, 0.40f, 0.52f)));
  float you = 58 * (ease(seg(t, 0.50f, 0.62f)) - ease(seg(t, 0.82f, 0.94f)));
  p.you = Bowing(kYou, v3(0, 0, 0), v3(0, 0, 1), you);
  p.them = Bowing(kThem, v3(0, 0, 1.6f), v3(0, 0, -1), them);
  if (you < 1) p.you.forward = LookAt(p.you.head, p.them.head);
  return p;
}
constexpr float kBowBackLoop = 3.6f;

inline Pose ComeHere(float t) {
  using namespace Detail;
  Pose p;
  p.you = Person(kYou, v3(0, 0, 0), v3(0, -0.15f, 1));
  float walk = ease(seg(t, 0.50f, 0.85f)) - ease(seg(t, 0.93f, 1.0f));
  V3 feet = v3(0, 0, 2.4f - 1.3f * walk);
  feet.y = 0.02f * std::fabs(std::sin(seg(t, 0.50f, 0.85f) * 4 * kPi));
  p.them = Person(kThem, feet, v3(0, 0, -1));
  p.you.forward = LookAt(p.you.head, p.them.head);
  V3 out = add(Shoulder(p.you, 1), v3(0.02f, -0.12f, 0.42f));
  float raise = seg(t, 0.0f, 0.10f), lower = seg(t, 0.62f, 0.75f);
  V3 hand = t < 0.4f ? mix(Rest(p.you, 1), out, raise) : mix(out, Rest(p.you, 1), lower);
  float pitch;
  if (t < 0.12f) pitch = 0;
  else if (t < 0.19f) pitch = -88 * ease(seg(t, 0.12f, 0.19f));
  else if (t < 0.38f) pitch = -88 + 80 * ease(seg(t, 0.19f, 0.38f));
  else if (t < 0.45f) pitch = -8 - 80 * ease(seg(t, 0.38f, 0.45f));
  else pitch = -88;
  float a = pitch * kPi / 180;
  V3 toThem = norm(flat(sub(p.them.head, hand)));
  p.aim[1] = add(mul(toThem, std::cos(a)), v3(0, std::sin(a), 0));
  hand = add(hand, mul(p.aim[1], 0.03f * std::sin(-a)));
  Hands(p.you, Rest(p.you, 0), hand);
  Hands(p.them, Rest(p.them, 0), Rest(p.them, 1));
  if (t < 0.6f) p.stub[1] = true, p.stubTo[1] = add(hand, mul(p.aim[1], 0.22f));
  return p;
}
constexpr float kComeHereLoop = 3.4f;

inline Pose RpsPump(float t) {
  using namespace Detail;
  Pose p;
  p.you = Person(kYou, v3(0, 0, 0), v3(0, -0.2f, 1));
  p.them = Person(kThem, v3(0, 0, 1.2f), v3(0, 0, -1));
  p.you.forward = LookAt(p.you.head, p.them.head);
  V3 palm = add(p.you.head, v3(-0.05f, -0.55f, 0.36f));
  float in = seg(t, 0.0f, 0.12f), out = seg(t, 0.88f, 1.0f);
  auto lift = [](float u, float hit) {
    float d = u - hit;
    if (d >= -0.05f && d <= 0) return -d / 0.05f;
    if (d > 0 && d < 0.1f) return ease(d / 0.1f);
    return 1.0f;
  };
  float h = std::min(lift(t, 0.32f), lift(t, 0.57f));
  V3 fist = add(palm, v3(0.03f, 0.08f + 0.16f * h, 0));
  V3 l = mix(Rest(p.you, 0), palm, in), r = mix(Rest(p.you, 1), fist, in);
  if (t > 0.88f) l = mix(palm, Rest(p.you, 0), out), r = mix(fist, Rest(p.you, 1), out);
  Hands(p.you, l, r);
  p.stub[0] = p.stub[1] = true, p.stubTo[0] = add(l, v3(0, 0, 0.12f)), p.stubTo[1] = add(r, v3(0, 0, 0.12f));
  V3 tp = add(p.them.head, v3(0.05f, -0.55f, -0.3f));
  float th = std::min(lift(t, 0.70f), lift(t, 0.82f));
  float tin = seg(t, 0.55f, 0.62f), tout = seg(t, 0.9f, 1.0f);
  V3 tl = mix(Rest(p.them, 0), tp, tin - tout), tr = mix(Rest(p.them, 1), add(tp, v3(-0.03f, 0.08f + 0.14f * th, 0)), tin - tout);
  Hands(p.them, tr, tl);
  return p;
}
constexpr float kRpsLoop = 3.0f;

inline Pose NodShake(float t) {
  using namespace Detail;
  Pose p;
  p.you = Person(kYou, v3(0, 0, 0), v3(0, 0, 1));
  p.them = Person(kThem, v3(0, 0, 1.1f), v3(0, 0, -1));
  V3 at = LookAt(p.you.head, p.them.head);
  float pitch = 0, yaw = 0;
  if (t >= 0.06f && t < 0.32f) pitch = 34 * std::sin(seg(t, 0.06f, 0.32f) * kPi);
  if (t >= 0.55f && t < 0.88f) {
    float u = seg(t, 0.55f, 0.88f);
    yaw = 28 * std::sin(u * 3 * kPi) * (u < 0.85f ? 1 : (1 - u) / 0.15f);
  }
  float pa = pitch * kPi / 180, ya = yaw * kPi / 180;
  V3 f = norm(add(mul(flat(at), std::cos(pa)), v3(0, at.y - std::sin(pa), 0)));
  p.you.forward = norm(v3(f.x * std::cos(ya) + f.z * std::sin(ya), f.y, -f.x * std::sin(ya) + f.z * std::cos(ya)));
  Hands(p.you, Rest(p.you, 0), Rest(p.you, 1));
  Hands(p.them, Rest(p.them, 0), Rest(p.them, 1));
  p.mark = t < 0.5f ? (t > 0.24f ? Pose::Yes : Pose::None) : (t > 0.80f ? Pose::No : Pose::None);
  p.arrow = t < 0.45f ? Pose::UpDown : Pose::LeftRight;
  return p;
}
constexpr float kNodShakeLoop = 3.6f;

inline Pose SendAway(float t) {
  using namespace Detail;
  Pose p;
  p.you = Person(kYou, v3(0, 0, 0), v3(0, -0.15f, 1));
  float walk = ease(seg(t, 0.50f, 0.80f)) - ease(seg(t, 0.92f, 1.0f));
  V3 feet = v3(0.0f, 0.02f * std::fabs(std::sin(seg(t, 0.50f, 0.80f) * 4 * kPi)), 1.1f + 1.2f * walk);
  p.them = Person(kThem, feet, v3(0, 0, -1));
  if (walk > 0.05f && t < 0.9f) p.them.forward = v3(0, 0, 1);
  p.you.forward = LookAt(p.you.head, p.them.head);
  V3 out = add(Shoulder(p.you, 1), v3(0.02f, -0.30f, 0.30f));
  float raise = seg(t, 0.0f, 0.10f), lower = seg(t, 0.62f, 0.75f);
  V3 hand = t < 0.4f ? mix(Rest(p.you, 1), out, raise) : mix(out, Rest(p.you, 1), lower);
  float pitch;
  if (t < 0.12f) pitch = -85;
  else if (t < 0.19f) pitch = -85 + 80 * ease(seg(t, 0.12f, 0.19f));
  else if (t < 0.38f) pitch = -5 - 78 * ease(seg(t, 0.19f, 0.38f));
  else if (t < 0.45f) pitch = -83 + 78 * ease(seg(t, 0.38f, 0.45f));
  else pitch = -5;
  float a = pitch * kPi / 180;
  V3 toThem = norm(flat(sub(p.them.head, hand)));
  p.aim[1] = add(mul(toThem, std::cos(a)), v3(0, std::sin(a), 0));
  Hands(p.you, Rest(p.you, 0), hand);
  Hands(p.them, Rest(p.them, 0), Rest(p.them, 1));
  if (t < 0.6f) p.stub[1] = true, p.stubTo[1] = add(hand, mul(p.aim[1], 0.22f));
  return p;
}
constexpr float kSendAwayLoop = 3.4f;

inline Pose FloorTap(float t) {
  using namespace Detail;
  Pose p;
  p.you = Person(kYou, v3(0, 0, 0), v3(0, -0.2f, 1));
  float come = ease(seg(t, 0.45f, 0.75f));
  V3 feet = v3(0.55f * come, 0, 1.6f - 1.0f * come);
  p.them = Person(come > 0.98f ? 0.95f : kThem, feet, come > 0.98f ? v3(-0.6f, 0, -1) : v3(0, 0, -1));
  p.you.forward = LookAt(p.you.head, p.them.head);
  if (t < 0.4f) p.you.forward = norm(v3(0.5f, -0.8f, 0.4f));
  V3 grip = add(Rest(p.you, 1), v3(0.10f, 0.12f, 0.05f));
  auto tap = [](float u, float at) { float d = (u - at) / 0.035f; return d > -1 && d < 1 ? 1 - std::fabs(d) : 0.0f; };
  float k = std::max(tap(t, 0.12f), tap(t, 0.29f)), in = seg(t, 0.0f, 0.06f), out = seg(t, 0.40f, 0.48f);
  float lift = 0.03f + 0.30f * (1 - k);
  float dy = clamp((lift - grip.y) / 1.0f, -0.99f, 0.0f), side = std::sqrt(1 - dy * dy);
  V3 dir = v3(side * 0.96f, dy, side * 0.28f);
  if (t > 0.4f) dir = norm(mix(dir, v3(0.2f, -1, 0.3f), out));
  dir = norm(mix(v3(0.2f, -1, 0.3f), dir, in));
  Hands(p.you, Rest(p.you, 0), grip);
  Hands(p.them, Rest(p.them, 0), Rest(p.them, 1));
  p.aim[1] = dir;
  p.saber[1] = true, p.saberFrom[1] = grip, p.saberTo[1] = add(grip, mul(dir, 1.0f));
  return p;
}
constexpr float kFloorTapLoop = 3.6f;

inline Pose BothSabers(float t) {
  using namespace Detail;
  Pose p;
  p.you = Person(kYou, v3(0, 0, 0), v3(0, 0, 1));
  p.them = Person(kThem, v3(0, 0, 1.15f), v3(0, 0, -1));
  p.you.forward = LookAt(p.you.head, p.them.head);
  float arm = 0.397f * kYou;
  V3 outL = add(Shoulder(p.you, 0), mul(norm(v3(0.10f, -0.28f, 1)), arm * 1.03f));
  V3 outR = add(Shoulder(p.you, 1), mul(norm(v3(-0.10f, -0.28f, 1)), arm * 1.03f));
  float up = seg(t, 0.0f, 0.13f), down = seg(t, 0.82f, 0.94f);
  V3 l = t < 0.5f ? mix(Rest(p.you, 0), outL, up) : mix(outL, Rest(p.you, 0), down);
  V3 r = t < 0.5f ? mix(Rest(p.you, 1), outR, up) : mix(outR, Rest(p.you, 1), down);
  Hands(p.you, l, r);
  float reach = seg(t, 0.45f, 0.74f), keep = seg(t, 0.88f, 0.99f);
  V3 tl = t < 0.78f ? mix(Rest(p.them, 1), add(l, v3(0, 0.06f, 0.04f)), reach) : mix(add(outL, v3(0, 0.06f, 0.10f)), Rest(p.them, 1), keep);
  V3 tr = t < 0.78f ? mix(Rest(p.them, 0), add(r, v3(0, 0.06f, 0.04f)), reach) : mix(add(outR, v3(0, 0.06f, 0.10f)), Rest(p.them, 0), keep);
  Hands(p.them, tr, tl);
  V3 dir = norm(v3(0, 1, 0.15f));
  for (int h : {0, 1}) {
    V3 from = t < 0.78f ? (h ? r : l) : (h ? tl : tr);
    p.saber[h] = true, p.saberFrom[h] = from, p.saberTo[h] = add(from, mul(t < 0.78f ? mix(v3(0, -0.4f, 1), dir, up) : dir, 0.5f));
  }
  return p;
}
constexpr float kBothSabersLoop = 3.6f;

inline Pose BehindYou(float t) {
  using namespace Detail;
  Pose p;
  p.you = Person(kYou, v3(0, 0, 0), v3(0, 0, 1));
  float go = ease(seg(t, 0.55f, 0.85f)) - ease(seg(t, 0.92f, 1.0f));
  p.them = Person(kThem, v3(0.25f * go, 0, 1.4f - 2.0f * go), v3(0, 0, -1));
  p.you.forward = LookAt(p.you.head, v3(0, kThem, 1.4f));
  V3 sh = Shoulder(p.you, 1);
  float arm = 0.397f * kYou * 1.02f;
  float yaw = 130 * ease(seg(t, 0.22f, 0.40f)), down = seg(t, 0.48f, 0.58f), raise = seg(t, 0.0f, 0.12f);
  float a = yaw * kPi / 180;
  V3 dir = norm(v3(std::sin(a), -0.25f, std::cos(a)));
  V3 hand = add(sh, mul(dir, arm));
  hand = mix(Rest(p.you, 1), hand, raise);
  if (t > 0.48f) hand = mix(hand, Rest(p.you, 1), down);
  Hands(p.you, Rest(p.you, 0), hand);
  Hands(p.them, Rest(p.them, 0), Rest(p.them, 1));
  V3 blade = norm(mix(v3(0, -0.6f, 1), dir, raise));
  p.aim[1] = blade;
  p.saber[1] = true, p.saberFrom[1] = hand, p.saberTo[1] = add(hand, mul(blade, 0.7f));
  p.saber[0] = true, p.saberFrom[0] = Rest(p.you, 0), p.saberTo[0] = add(Rest(p.you, 0), v3(0, -0.25f, 0.6f));
  return p;
}
constexpr float kBehindYouLoop = 3.0f;

inline Pose ThrowSaber(float t) {
  using namespace Detail;
  Pose p;
  p.you = Person(kYou, v3(0, 0, 0), v3(0, 0, 1));
  p.them = Person(kThem, v3(0.15f, 0, 2.0f), v3(0, 0, -1));
  p.you.forward = LookAt(p.you.head, p.them.head);
  V3 sh = Shoulder(p.you, 1);
  V3 back = add(sh, v3(0.05f, -0.05f, -0.35f)), out = add(sh, v3(0.0f, 0.10f, 0.50f));
  V3 hand = t < 0.22f ? mix(Rest(p.you, 1), back, seg(t, 0.05f, 0.20f)) : t < 0.36f ? mix(back, out, seg(t, 0.22f, 0.32f)) : mix(out, Rest(p.you, 1), seg(t, 0.40f, 0.55f));
  Hands(p.you, Rest(p.you, 0), hand);
  p.saber[0] = true, p.saberFrom[0] = Rest(p.you, 0), p.saberTo[0] = add(Rest(p.you, 0), v3(0, -0.25f, 0.6f));
  V3 catchAt = add(Shoulder(p.them, 1), v3(0, 0.05f, -0.40f));
  V3 theirs = mix(Rest(p.them, 1), catchAt, seg(t, 0.50f, 0.60f));
  float swing = t > 0.66f ? std::sin(seg(t, 0.66f, 0.96f) * 4 * kPi) : 0;
  if (t > 0.66f) theirs = add(catchAt, v3(0, 0.18f * swing, -0.08f * std::fabs(swing)));
  if (t > 0.96f) theirs = mix(theirs, Rest(p.them, 1), seg(t, 0.96f, 1.0f));
  Hands(p.them, Rest(p.them, 0), theirs);
  constexpr float kBlade = 0.7f;
  if (t < 0.30f) {
    V3 blade = norm(mix(v3(0, -0.4f, 1), v3(0, 0.6f, -0.5f), seg(t, 0.05f, 0.20f)));
    if (t > 0.22f) blade = norm(mix(v3(0, 0.6f, -0.5f), v3(0, 0.3f, 1), seg(t, 0.22f, 0.30f)));
    p.saber[1] = true, p.saberFrom[1] = hand, p.saberTo[1] = add(hand, mul(blade, kBlade));
    p.aim[1] = blade;
  } else if (t < 0.62f) {
    float u = (t - 0.30f) / 0.32f;
    V3 hilt = add(lerp(out, catchAt, u), v3(0, 0.45f * std::sin(u * kPi), 0));
    float a = 2 * 2 * kPi * u + 0.6f;
    V3 blade = v3(0, std::cos(a), std::sin(a));
    p.saber[1] = true, p.saberFrom[1] = hilt, p.saberTo[1] = add(hilt, mul(blade, kBlade));
  } else {
    V3 blade = norm(v3(0, 0.55f + 0.5f * swing, -1));
    p.saber[1] = true, p.saberFrom[1] = theirs, p.saberTo[1] = add(theirs, mul(blade, kBlade));
  }
  return p;
}
constexpr float kThrowSaberLoop = 3.6f;

inline Pose Ball(float t) {
  using namespace Detail;
  Pose p;
  p.you = Person(kYou, v3(0, 0, 0), v3(0, -0.1f, 1));
  p.them = Person(kThem, v3(0, 0, 2.0f), v3(0, 0, -1));
  V3 hip = add(Rest(p.you, 1), v3(0.05f, 0.08f, -0.05f)), up = add(Shoulder(p.you, 1), v3(0, 0.05f, 0.05f)), out = add(Shoulder(p.you, 1), v3(-0.05f, 0.10f, 0.50f));
  V3 hand;
  if (t < 0.20f) hand = mix(Rest(p.you, 1), hip, seg(t, 0.0f, 0.12f));
  else if (t < 0.40f) hand = mix(hip, up, seg(t, 0.20f, 0.36f));
  else if (t < 0.50f) hand = mix(up, out, seg(t, 0.40f, 0.48f));
  else hand = mix(out, Rest(p.you, 1), seg(t, 0.55f, 0.70f));
  p.you.forward = LookAt(p.you.head, p.them.head);
  if (t < 0.2f) p.you.forward = norm(v3(0.3f, -0.9f, 0.2f));
  Hands(p.you, Rest(p.you, 0), hand);
  V3 catchAt = add(p.them.head, v3(0, -0.35f, -0.35f));
  float c = seg(t, 0.60f, 0.70f);
  Hands(p.them, mix(Rest(p.them, 0), catchAt, c), mix(Rest(p.them, 1), catchAt, c));
  if (t >= 0.14f && t < 0.48f) p.ball = true, p.ballAt = hand;
  else if (t >= 0.48f && t < 0.70f) {
    float u = seg(t, 0.48f, 0.70f);
    p.ball = true, p.ballAt = add(lerp(out, catchAt, u), v3(0, 0.5f * std::sin(u * kPi), 0));
  } else if (t >= 0.70f && t < 0.95f) p.ball = true, p.ballAt = catchAt;
  return p;
}
constexpr float kBallLoop = 3.2f;

inline Pose Popper(float t) {
  using namespace Detail;
  Pose p;
  p.you = Person(kYou, v3(0, 0, 0), v3(0, -0.1f, 1));
  p.them = Person(kThem, v3(0, 0, 1.4f), v3(0, 0, -1));
  float cheer = 0.5f + 0.5f * std::sin(t * 4 * kPi);
  Hands(p.them, add(p.them.head, v3(-0.3f, 0.1f + 0.15f * cheer, 0)), add(p.them.head, v3(0.3f, 0.1f + 0.15f * cheer, 0)));
  p.you.forward = LookAt(p.you.head, p.them.head);
  V3 hip = add(Rest(p.you, 1), v3(0.05f, 0.08f, -0.05f)), aim = add(Shoulder(p.you, 1), v3(-0.05f, 0.05f, 0.45f));
  V3 hand = t < 0.18f ? mix(Rest(p.you, 1), hip, seg(t, 0.0f, 0.12f)) : t < 0.75f ? mix(hip, aim, seg(t, 0.18f, 0.32f)) : mix(aim, Rest(p.you, 1), seg(t, 0.75f, 0.88f));
  Hands(p.you, Rest(p.you, 0), hand);
  if (t >= 0.14f && t < 0.85f) {
    V3 d = norm(sub(add(p.them.head, v3(0, 0.3f, 0)), hand));
    p.popper = true, p.popperFrom = hand, p.popperTo = add(hand, mul(d, 0.16f));
    if (t >= 0.40f) p.burst = seg(t, 0.40f, 0.80f), p.burstAt = p.popperTo, p.burstDir = d;
  }
  return p;
}
constexpr float kPopperLoop = 3.0f;

inline Pose Phone(float t) {
  using namespace Detail;
  Pose p;
  p.you = Person(kYou, v3(0, 0, 0), v3(0, -0.1f, 1));
  p.them = Person(kThem, v3(0, 0, 0.9f), v3(0, 0, -1));
  p.you.forward = LookAt(p.you.head, p.them.head);
  V3 offered = add(p.them.head, v3(0.12f, -0.45f, -0.35f)), held = add(p.you.head, v3(0.12f, -0.25f, 0.38f));
  V3 hand;
  if (t < 0.25f) hand = mix(Rest(p.you, 1), offered, seg(t, 0.05f, 0.25f));
  else if (t < 0.40f) hand = mix(offered, held, seg(t, 0.28f, 0.40f));
  else if (t < 0.88f) hand = held;
  else hand = held;
  Hands(p.you, Rest(p.you, 0), hand);
  V3 theirs = t < 0.27f ? offered : mix(offered, Rest(p.them, 1), seg(t, 0.27f, 0.40f));
  Hands(p.them, Rest(p.them, 0), theirs);
  V3 ph = t < 0.27f ? offered : hand;
  p.phone = true, p.phoneFrom = add(ph, v3(0, -0.06f, 0)), p.phoneTo = add(ph, v3(0, 0.06f, 0));
  p.flash = std::max(1 - std::fabs(t - 0.55f) / 0.04f, 1 - std::fabs(t - 0.80f) / 0.04f);
  p.flash = clamp01(p.flash);
  if (t > 0.66f) p.you.forward = norm(sub(hand, p.you.head));
  return p;
}
constexpr float kPhoneLoop = 3.6f;
}
