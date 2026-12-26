#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "Interop/TriickSaberStyle.hpp"
#include "Utils/Math.hpp"

namespace PalSaber {

class SaberTricks {
 public:
  using V3 = M::V3;
  using Q = M::Q;
  struct Pose {
    V3 position;
    Q rotation;
  };
  class BladesApart {
   public:
    static constexpr float kNear = 0.05f;
    float least = 9, leastPlan = 9, at = 0;
    bool Step(bool trick, float t, Pose const (&shown)[2], Pose const (&plan)[2], float blade) {
      bool ended = on && !trick;
      if (trick && !on) least = leastPlan = 9;
      if (trick)
        for (int i = on ? 1 : kSteps; i <= kSteps; i++) {
          float k = i / float(kSteps), d = Gap(Mix(was[0], shown[0], k), Mix(was[1], shown[1], k), blade);
          if (d < least) least = d, at = t;
          leastPlan = std::min(leastPlan, Gap(Mix(wasPlan[0], plan[0], k), Mix(wasPlan[1], plan[1], k), blade));
        }
      for (int h : {0, 1}) was[h] = shown[h], wasPlan[h] = plan[h];
      on = trick;
      return ended && least < kNear;
    }
    static float Gap(Pose const& a, Pose const& b, float blade) {
      M::V3 u = M::rot(a.rotation, M::v3(0, 0, 1)), v = M::rot(b.rotation, M::v3(0, 0, 1)), r = M::sub(a.position, b.position);
      float c = M::dot(u, v), ur = M::dot(u, r), vr = M::dot(v, r), den = 1 - c * c;
      float s = den > 1e-5f ? std::clamp((c * vr - ur) / den, 0.0f, blade) : 0;
      float q = std::clamp(vr + s * c, 0.0f, blade);
      s = std::clamp(q * c - ur, 0.0f, blade);
      return M::len(M::sub(M::add(r, M::mul(u, s)), M::mul(v, q)));
    }

    static constexpr int kSteps = 4;
    static Pose Mix(Pose const& a, Pose const& b, float k) {
      M::Q p = a.rotation, q = b.rotation;
      float j = 1 - k, w = p.x * q.x + p.y * q.y + p.z * q.z + p.w * q.w < 0 ? -k : k;
      M::Q m(p.x * j + q.x * w, p.y * j + q.y * w, p.z * j + q.z * w, p.w * j + q.w * w);
      float l = std::sqrt(m.x * m.x + m.y * m.y + m.z * m.z + m.w * m.w);
      return {M::add(M::mul(a.position, j), M::mul(b.position, k)), M::Q(m.x / l, m.y / l, m.z / l, m.w / l)};
    }

   private:
    bool on = false;
    Pose was[2], wasPlan[2];
  };
  struct Sample {
    float t;
    V3 p;
    float r;
    V3 n{0, 0, 0};
  };
  struct Pace {
    float follow = 0;
    float slow = 1;
    float due = -1e9f;
    bool wantThrow = false;
    int last = -1;
    int turns = 1;
    float askedAt = -1e9f, askedBy = -1e9f, askedTook = -1;
    bool Asked(float t) const { return t >= askedAt && t <= askedBy; }
    void Ask(float t, float within) { askedAt = t, askedBy = t + within, askedTook = -1; }
    bool Dropped(float t) {
      if (askedBy < -1e8f || Asked(t)) return false;
      askedAt = askedBy = -1e9f;
      return true;
    }
    float each = kSpinGap;
  };
  struct Env {
    std::function<bool(float)> busy;
    std::function<Pose(float)> poseAt;
    std::function<bool(std::vector<Sample> const&)> clear;
    std::function<float(float)> nextCut;
    std::function<float(float)> cutNote;
    std::function<std::pair<Pose, Pose>(float)> other;
    Pace* pace = nullptr;
    bool ignoreYou = true;
    V3 awayFrom{0, 0, 0};
    V3 playerHead{0, 0, 0};
    float fromHead = kFromHead;
    bool hasBody = false;
    V3 herRoot{0, 0, 0};
    V3 herHead{0, 0, 0};
    float blade = 1.0f;
    float gripBack = 0.04f;
    Interop::TriickSaber::Style style;
    bool planHits = false;
    bool force = false;
    V3 lanesFwd{0, 0, 1};
  };
  enum class Kind : uint8_t { None, Spin, Throw };

  static constexpr float kSpinRate = 2000.0f / 360;
  static constexpr float kSpinGap = 1 / kSpinRate;
  static constexpr float kMargin = 0.04f;
  static constexpr float kFromHead = 0.9f;
  static constexpr float kSpinFromHead = 0.4f;
  static constexpr float kShortOfYou = 0.25f;
  static constexpr float kAfterCut = 0.05f;
  static constexpr float kThrowAfter = 0.04f;
  static constexpr float kPastNote = 0.05f;
  static constexpr float kAfterReal = 0.1f;
  static constexpr float kLeastLong = 0.8f;
  static constexpr float kMostLong = 1.3f, kMostEasy = 2;
  static constexpr float kOverCuts = 5;
  static constexpr float kEasy = 1.8f;
  static constexpr float kAlone = 2.5f, kMostAMinute = 30;
  static constexpr float kAskedOver = 1.5f;
  static constexpr float kThrowMid = 0.4f, kThrowFar = 5;
  static constexpr float kThrowSlow = 6, kThrowFast = 11;
  static constexpr float kBeforeCut = 0.15f;
  static constexpr float kEvery = 11, kEveryMore = 11, kSoon = 4, kSoonMore = 2, kSoonOdds = 0.15f;
  static constexpr float kFirst = 5, kFirstMore = 7;
  static constexpr float kThrowPatience = 8;
  static constexpr float kSamePatience = 6;
  static constexpr float kLeans[] = {15, -15, 30, -30, 45, -45, 60, -60};
  static constexpr char const* kThroughHer = "blade through the body";
  static constexpr char const* kNearYou = "too near player";
  static constexpr float kThrowShare = 0.5f;
  static constexpr float kAgain = 0.05f;
  static constexpr float kFlowLook = 0.6f;
  static constexpr float kFlowRate = 4.0f;
  static constexpr float kFarFromHead = 0.6f;
  static constexpr float kBesideSide = 0.35f, kBesideNear = 1.8f;
  static bool FarFromYou(V3 her, V3 head, V3 lanesFwd, bool rightHand) {
    V3 d = M::flat(M::sub(head, her));
    if (M::len(d) > kBesideNear) return false;
    float side = M::dot(d, M::v3(lanesFwd.z, 0, -lanesFwd.x));
    return std::fabs(side) >= kBesideSide && (side > 0) != rightHand;
  }
  static void FarHand(Env& env, V3 her, bool rightHand) {
    if (FarFromYou(her, env.playerHead, env.lanesFwd, rightHand)) env.fromHead = kFarFromHead;
  }

  Pose Apply(float t, float dt, Pose planned, Env const& env) {
    bool busyNow = env.busy(t);
    if (busyNow && !wasBusy) peak = handFast = 0;
    wasBusy = busyNow;
    Track(t, planned, env.blade, busyNow);
    if (env.pace->due < -1e8f || env.pace->due > t + 60) env.pace->due = t + kFirst + kFirstMore * Roll();
    if (float each = EachFor(*env.pace); each > 0) env.pace->due = std::min(env.pace->due, t + 1.6f * each);
    float next = env.nextCut(t);
    if (kind != Kind::None) {
      if (t >= end || t < start - 0.05f) Stop();
      else if (!env.planHits || kind == Kind::Throw) Early(t, planned, env, next);
    }
    if (waitCut < 1e8f && t >= waitCut) cutAt = lastCutAt = again = waitCut, throwTried = false;
    waitCut = next;
    if (kind == Kind::None && dt > 0 && cutAt > -1e8f && next < 1e8f) Between(t, next, planned, env);
    if (kind == Kind::None) return planned;
    return Shown(t, planned, env);
  }
  Kind Doing() const { return kind; }
  Pose At(float t, Pose planned, float blade, float gripBack) const {
    if (kind == Kind::None || t < start || t >= end) return planned;
    Env env;
    env.blade = blade, env.gripBack = gripBack;
    return Shown(t, planned, env);
  }
  float SpinWay() const { return spinWay; }
  int Turns() const { return turns; }
  float Lasts() const { return end - start; }
  bool SpinAside() const { return kind == Kind::Spin && spinAside; }
  bool Join(float t, Pose planned, Env const& env, float way) {
    if (kind != Kind::None) return false;
    float next = env.nextCut(t), free = next - kBeforeCut - t;
    if (next > 1e8f) return false;
    float justCut = waitCut <= t ? waitCut : lastCutAt;
    if (t < justCut + (env.planHits ? kAfterCut : kAfterReal) || (!env.planHits && env.cutNote && t < env.cutNote(t) + kPastNote)) return Refused("join: just cutting"), false;
    float need = Least(env) * env.pace->each;
    if (free < need && !env.planHits) return Refused("join: gap too short"), false;
    lastGap = free;
    return TrySpin(t, std::max(free, need), env, way);
  }
  std::string WhyNot() const {
    std::vector<std::pair<int, std::string>> v;
    for (auto& [k, n] : refused) v.push_back({n, k});
    std::sort(v.rbegin(), v.rend());
    std::string out;
    for (size_t i = 0; i < v.size() && i < 5; i++) out += (i ? ", " : "") + v[i].second + " " + std::to_string(v[i].first);
    return out.empty() ? "none" : out;
  }
  float Progress(float t) const { return kind == Kind::None ? 0 : std::clamp((t - start) / std::max(1e-3f, end - start), 0.0f, 1.0f); }
  char const* lastWhy = "";
  float lastGap = 0;
  float lastLate = 0;
  char const* throwWhy = "";
  int spins = 0, throws = 0, cut = 0;
  int asideSpins = 0;
  void Reset() {
    Stop();
    wasBusy = false, lastT = -1, peak = 0;
    waitCut = 1e9f, cutAt = lastCutAt = again = -1e9f, throwTried = false;
  }
  void ResetCounts() { spins = throws = cut = asideSpins = 0, refused.clear(); }
  void Seed(uint32_t s) { rng = s ? s : 1; }

 private:
  Kind kind = Kind::None;
  float start = 0, end = 0;
  int turns = 0;
  float spinEach = kSpinGap;
  float dirSign = 1, spinWay = 1;
  V3 axis{1, 0, 0}, out{0, 0, 0};
  float outShare = 0.6f;
  bool spinAside = false;
  bool returning = false;
  float retFrom = 0;
  V3 retOff{0, 0, 0};
  Q retRel{0, 0, 0, 1};
  bool wasBusy = false;
  uint32_t rng = 12345;
  float waitCut = 1e9f, cutAt = -1e9f, lastCutAt = -1e9f;
  float again = -1e9f;
  bool throwTried = false;
  std::map<std::string, int> refused;
  void Refused(char const* why) { lastWhy = why, refused[why]++; }
  float lastT = -1, peak = 0, handFast = 0;
  V3 lastTip{0, 0, 0}, peakDir{0, 0, 0}, lastHand{0, 0, 0};

  float Roll() {
    rng ^= rng << 13, rng ^= rng >> 17, rng ^= rng << 5;
    return (rng & 0xFFFFFF) / float(0x1000000);
  }
  static V3 Cross(V3 a, V3 b) { return M::v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
  static Q AxisAngle(V3 ax, float rad) {
    float s = std::sin(rad / 2);
    return Q(ax.x * s, ax.y * s, ax.z * s, std::cos(rad / 2));
  }
  static V3 TipOf(Pose const& p, float blade) { return M::add(p.position, M::rot(p.rotation, M::v3(0, 0, blade))); }
  void Track(float t, Pose const& p, float blade, bool busyNow) {
    V3 tip = TipOf(p, blade);
    if (lastT >= 0 && t > lastT && busyNow) {
      float v = M::len(M::sub(tip, lastTip)) / (t - lastT);
      if (v > peak) peak = v, peakDir = M::sub(tip, lastTip);
      handFast = std::max(handFast, M::len(M::sub(p.position, lastHand)) / (t - lastT));
    }
    if (t > lastT) lastT = t, lastTip = tip, lastHand = p.position;
  }
  bool LastCut(float, V3& dir) const {
    if (peak < 1.0f) return false;
    dir = M::norm(peakDir);
    return true;
  }
  void Stop() { kind = Kind::None, returning = false; }
  void Early(float t, Pose const& planned, Env const& env, float next) {
    float fb = next - kBeforeCut + kMargin < end + kMargin ? next - kBeforeCut + kMargin : -1;
    if (fb < 0) return;
    float deadline = fb - kMargin;
    if (deadline <= t + 0.005f) return Stop();
    if (returning && deadline >= end - 1e-4f) return;
    Pose now = Shown(t, planned, env);
    if (!returning) cut++;
    returning = true, retFrom = t, end = deadline;
    retOff = M::sub(now.position, planned.position);
    retRel = M::qmul(M::inv(planned.rotation), now.rotation);
    if (retRel.w < 0) retRel = Q(-retRel.x, -retRel.y, -retRel.z, -retRel.w);
  }
  void Between(float t, float next, Pose const& planned, Env const& env) {
    Pace& pace = *env.pace;
    float free = next - kBeforeCut - t, late = t - pace.due;
    bool const asked = pace.Asked(t);
    if (!env.force && !asked && late < 0) return;
    float const done = !env.planHits && env.cutNote ? std::max(cutAt + kAfterReal, env.cutNote(t) + kPastNote) : cutAt + kAfterReal;
    float const letGo = env.planHits ? cutAt + kThrowAfter : done;
    if (!throwTried && t >= letGo) {
      throwTried = true;
      if (t < letGo + 0.04f && (env.force || pace.wantThrow || asked) && ThrowOnCut(t, free, planned, env)) return Done(env, kThrowLook);
    }
    float const from = env.planHits ? cutAt + kAfterCut : done;
    if (t < from || t < again) return;
    again = t + kAgain;
    lastGap = free;
    float const need = Least(env) / env.style.spinRate;
    bool const over = free < need && env.planHits && (late >= Patient(pace, kOverCuts) || (asked && t - pace.askedAt >= kAskedOver));
    if (free < need && !over) {
      if (t < from + 0.03f) Refused("gap too short");
      cutAt = -1e9f;
      return;
    }
    if (!env.force && !asked && pace.wantThrow && late < Patient(pace, kThrowPatience)) return;
    if (TrySpin(t, over ? need + 0.55f * Roll() : free, env)) Done(env, Look(turns, spinWay));
  }
  static float EachFor(Pace const& pace) { return pace.follow > kAlone ? 60 / std::min(pace.follow, kMostAMinute) : 0; }
  static float Patient(Pace const& pace, float s) {
    float each = EachFor(pace);
    return each > 0 ? std::min(s, 0.25f * each) : s;
  }
  static constexpr int kThrowLook = 100;
  static int Look(int turns, float way) { return turns * 2 + (way > 0); }
  static int Least(Env const& env) {
    return std::max(env.style.spinRate < 3 ? 1 : 2, int(std::ceil(kLeastLong * env.style.spinRate - 0.05f)));
  }
  void Done(Env const& env, int look) {
    Pace& pace = *env.pace;
    cutAt = -1e9f;
    lastLate = std::max(0.0f, start - pace.due);
    pace.last = look, pace.turns = turns, pace.each = spinEach;
    bool const asked = pace.Asked(start);
    if (asked) pace.askedTook = start - pace.askedAt, pace.askedAt = pace.askedBy = -1e9f;
    float wait = !asked && Roll() < kSoonOdds ? kSoon + kSoonMore * Roll() : kEvery + kEveryMore * Roll();
    pace.due = end + pace.slow * wait;
    if (float each = EachFor(pace); each > 0) pace.due = std::min(pace.due, end + std::max(0.2f, each * (0.15f + 1.2f * Roll()) - (end - start)));
    pace.wantThrow = look != kThrowLook && Roll() < kThrowShare;
  }
  bool ThrowOnCut(float t, float free, Pose const& planned, Env const& env) {
    V3 cutDir;
    lastGap = free;
    if (free < kLeastLong) return Refused("throw: next cut too soon"), false;
    if (!LastCut(t, cutDir)) return Refused("throw: no real cut"), false;
    if (TryThrow(t, free, cutDir, planned, env)) return true;
    throwWhy = lastWhy;
    return false;
  }
  static float TurnAt(float c, Env const& env) {
    Q rel = M::qmul(M::inv(env.poseAt(c - 0.015f).rotation), env.poseAt(c + 0.015f).rotation);
    if (rel.w < 0) rel = Q(-rel.x, -rel.y, -rel.z, -rel.w);
    float rate = 2 * std::asin(std::clamp(rel.x, -1.0f, 1.0f)) / 0.03f;
    return std::fabs(rate) >= kFlowRate ? (rate > 0 ? 1.0f : -1.0f) : 0;
  }
  bool TrySpin(float t, float free, Env const& env, float wantWay = 0) {
    Pace const& pace = *env.pace;
    float each = wantWay != 0 ? pace.each : 1 / env.style.spinRate;
    int const least = Least(env);
    int most = std::max(least, int(std::min(free, std::max(free > kEasy ? kMostEasy : kMostLong, least * each)) / each + 1e-3f));
    int n = wantWay != 0 ? std::clamp(pace.turns, least, most) : least + int(Roll() * (most - least + 1));
    float nc = env.nextCut(t), next = nc < t + n * each + kFlowLook ? TurnAt(nc, env) : 0;
    if (wantWay != 0 && next != 0 && next != wantWay) return Refused("join: next cut turns the other way"), false;
    float dir = wantWay != 0 ? wantWay : next != 0 ? next : Roll() < 0.9f ? env.style.way : -env.style.way;
    if (wantWay == 0 && !env.force && Look(n, dir) == pace.last) {
      if (n < most) n++;
      else if (n > least) n--;
      else if (next == 0) dir = -dir;
      else if (t - pace.due < Patient(pace, kSamePatience)) return Refused("same as the last trick"), false;
    }
    float dur = n * each;
    Pose p0 = env.poseAt(t);
    V3 local = M::rot(M::inv(p0.rotation), M::sub(env.playerHead, Palm(p0, env)));
    local.z = 0;
    bool canAside = !env.ignoreYou && M::len(local) > kSpinFromHead;
    if (canAside) local = M::norm(local);
    std::vector<Sample> path;
    int const steps = std::max(6, int(dur / 0.01f));
    std::vector<Pose> poses(steps + 1);
    for (int i = 0; i <= steps; i++) poses[i] = env.poseAt(t + dur * i / steps);
    V3 leant = M::v3(1, 0, 0);
    bool aside = false, through = false;
    auto sweep = [&]() -> char const* {
      path.clear();
      for (int i = 0; i <= steps; i++) {
        float at = t + dur * i / steps;
        Pose const& p = poses[i];
        V3 c = Palm(p, env), nx = M::rot(p.rotation, aside ? local : leant);
        float r = env.blade + env.gripBack;
        if (env.hasBody && !through && i % 2 == 0 && ThroughHer(c, nx, r, env)) return kThroughHer;
        path.push_back({at, c, r, nx});
        if (env.ignoreYou) continue;
        V3 h = M::sub(env.playerHead, c);
        float across = M::dot(h, nx), inPlane = M::len(M::sub(h, M::mul(nx, across)));
        if (std::sqrt(across * across + std::pow(std::max(0.0f, inPlane - r), 2.0f)) < kSpinFromHead) return kNearYou;
        if (M::len(env.awayFrom) > 0.5f) {
          float side = std::sqrt(std::max(0.0f, 1 - std::pow(M::dot(nx, env.awayFrom), 2.0f)));
          if (M::dot(c, env.awayFrom) + r * side > M::dot(env.playerHead, env.awayFrom) - kShortOfYou) return "blade would reach player";
        }
      }
      return Clear(path, env) ? nullptr : "note in the blade path";
    };
    char const* why = sweep();
    if (why == kThroughHer)
      for (float a : kLeans) {
        leant = M::v3(std::cos(a * M::DEG), std::sin(a * M::DEG), 0);
        if (char const* w = sweep(); w != kThroughHer) {
          why = w;
          if (!w) break;
        }
      }
    if (why == kThroughHer) through = true, leant = M::v3(1, 0, 0), why = sweep();
    if (why && why == kNearYou && canAside) aside = true, why = sweep();
    if (why) return Refused(why), false;
    kind = Kind::Spin, start = t, end = t + dur, turns = n, spinEach = each;
    dirSign = spinWay = dir;
    axis = leant;
    spinAside = aside;
    if (aside) {
      axis = local;
      if (local.x < 0) dirSign = -dir;
    }
    if (Crosses(env)) return Stop(), again = t + 3 * kAgain, Refused("crosses the other blade"), false;
    asideSpins += aside;
    spins++;
    lastWhy = "spin";
    return true;
  }
  bool TryThrow(float t, float free, V3 dir, Pose const& planned, Env const& env) {
    dir = M::add(M::norm(dir), M::v3(0, 0.3f, 0));
    float into = M::dot(dir, env.lanesFwd);
    if (into > 0) dir = M::sub(dir, M::mul(env.lanesFwd, 0.85f * into));
    dir.y = std::clamp(dir.y, -0.2f, 0.6f);
    if (M::len(dir) < 0.35f) {
      if (!env.hasBody) return Refused("throw: last cut straight down"), false;
      V3 right = M::v3(env.lanesFwd.z, 0, -env.lanesFwd.x);
      dir = M::add(M::mul(right, M::dot(M::sub(planned.position, env.herRoot), right) > 0 ? 0.8f : -0.8f), M::v3(0, 0.5f, 0));
    }
    if (!env.ignoreYou && M::len(env.awayFrom) > 0.5f) {
      float towards = M::dot(dir, env.awayFrom);
      if (towards > 0) dir = M::sub(dir, M::mul(env.awayFrom, towards));
    }
    if (M::len(dir) < 0.35f) return Refused("throw: last cut towards player"), false;
    dir = M::norm(dir);
    dir.y = std::max(dir.y, -0.1f), dir = M::norm(dir);
    float dur = std::min(free, kLeastLong + kThrowMid * Roll()), outFor = dur - env.style.back;
    float dist = std::min(kThrowFar, std::clamp(env.style.throwSpeed * handFast, kThrowSlow, kThrowFast) * outFor), speed = dist / outFor;
    V3 fwd = M::rot(planned.rotation, M::v3(0, 0, 1)), ax = Cross(fwd, dir);
    ax = M::len(ax) < 0.3f ? fwd : M::norm(ax);
    int n = std::max(2, int(std::round((3.14f + std::min(2.5f * speed, 70.0f)) * dur / (2 * M::PI))));
    std::vector<Sample> path;
    int steps = std::max(10, int(dur / 0.01f));
    for (int i = 0; i <= steps; i++) {
      float u = i / float(steps), at = t + dur * u;
      Pose p = env.poseAt(at);
      V3 off = Offset(u, dir, dist, outFor / dur);
      V3 mid = M::add(M::add(p.position, M::rot(p.rotation, M::v3(0, 0, env.blade / 2))), off);
      if (!env.ignoreYou && M::len(M::sub(mid, env.playerHead)) < env.fromHead + env.blade / 2) return Refused("throw: too near player"), false;
      path.push_back({at, mid, env.blade / 2 - 0.05f});
    }
    if (!Clear(path, env)) return Refused("throw: notes in the way"), false;
    kind = Kind::Throw, start = t, end = t + dur, turns = n, axis = ax, out = M::mul(dir, dist), outShare = outFor / dur;
    if (Crosses(env)) return Stop(), Refused("throw: crosses the other blade"), false;
    throws++;
    lastWhy = "throw";
    return true;
  }
  static constexpr float kApart = 0.07f;
  bool Crosses(Env const& env) const {
    if (!env.other) return false;
    BladesApart apart;
    int steps = 13 * std::max(1, turns);
    for (int i = 0; i <= steps; i++) {
      float t = start + (end - start) * i / steps;
      Pose p = env.poseAt(t);
      auto [plan, now] = env.other(t);
      apart.Step(true, t, {Shown(t, p, env), now}, {p, plan}, env.blade);
    }
    return apart.least < kApart && apart.leastPlan >= BladesApart::kNear;
  }
  bool Clear(std::vector<Sample> const& path, Env const& env) const { return env.planHits || !env.clear || env.clear(path); }
  static V3 Offset(float u, V3 dir, float dist, float outShare) {
    return M::mul(dir, dist * std::clamp(u < outShare ? u / outShare : (1 - u) / (1 - outShare), 0.0f, 1.0f));
  }
  static constexpr float kTorsoSide = 0.155f, kTorsoDepth = 0.115f, kTorsoLow = 0.80f, kHipsUp = 0.9f, kHeadOver = 0.27f;
  static V3 HerHead(Env const& env) {
    return env.herHead.y > env.herRoot.y + 1.0f ? env.herHead : M::add(env.herRoot, M::v3(0, 1.42f, 0));
  }
  static V3 HerMiddle(float y, Env const& env) {
    V3 head = HerHead(env);
    float k = std::max(0.0f, (y - kHipsUp) / (head.y - env.herRoot.y - kHipsUp));
    return M::v3(env.herRoot.x + (head.x - env.herRoot.x) * k, env.herRoot.y + y, env.herRoot.z + (head.z - env.herRoot.z) * k);
  }
  static float HerTop(Env const& env) { return HerHead(env).y - env.herRoot.y + kHeadOver; }
  static bool ThroughHer(V3 c, V3 n, float r, Env const& env) {
    V3 right = M::v3(env.lanesFwd.z, 0, -env.lanesFwd.x);
    float const top = HerTop(env), a = M::dot(n, right) * kTorsoSide, b = M::dot(n, env.lanesFwd) * kTorsoDepth, ab = a * a + b * b;
    int const levels = int((top - kTorsoLow) / 0.05f) + 1;
    float was = 0;
    V3 wasAt{0, 0, 0};
    for (int i = 0; i <= levels; i++) {
      V3 m = HerMiddle(kTorsoLow + (top - kTorsoLow) * i / levels, env);
      float d = M::dot(M::sub(c, m), n);
      if (i > 0 && (d > 0) != (was > 0)) {
        float k = was / (was - d);
        if (M::len(M::sub(M::add(M::mul(wasAt, 1 - k), M::mul(m, k)), c)) < r) return true;
      }
      was = d, wasAt = m;
      if (d * d >= ab) continue;
      float x0 = a * d / ab, z0 = b * d / ab, half = std::sqrt(1 - d * d / ab), l = std::sqrt(ab);
      auto at = [&](float s) { return M::add(m, M::add(M::mul(right, (x0 - b / l * s) * kTorsoSide), M::mul(env.lanesFwd, (z0 + a / l * s) * kTorsoDepth))); };
      V3 p0 = at(-half), way = M::sub(at(half), p0);
      float s = std::clamp(M::dot(M::sub(c, p0), way) / std::max(1e-8f, M::dot(way, way)), 0.0f, 1.0f);
      if (M::len(M::sub(M::add(p0, M::mul(way, s)), c)) < r) return true;
    }
    return false;
  }
  static V3 Palm(Pose const& p, Env const& env) { return M::add(p.position, M::rot(p.rotation, M::v3(0, 0, -env.gripBack))); }
  Pose Shown(float t, Pose planned, Env const& env) const {
    float blade = env.blade;
    if (returning) {
      float k = M::smoothstep(std::clamp((t - retFrom) / std::max(1e-3f, end - retFrom), 0.0f, 1.0f)), w = 1 - k;
      Q q(retRel.x * w, retRel.y * w, retRel.z * w, retRel.w * w + k);
      float l = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
      q = Q(q.x / l, q.y / l, q.z / l, q.w / l);
      return {M::add(planned.position, M::mul(retOff, w)), M::qmul(planned.rotation, q)};
    }
    float u = Progress(t);
    if (kind == Kind::Spin) {
      Q r = M::qmul(planned.rotation, AxisAngle(axis, dirSign * turns * 2 * M::PI * u));
      return {M::add(Palm(planned, env), M::rot(r, M::v3(0, 0, env.gripBack))), r};
    }
    V3 mid = M::add(planned.position, M::rot(planned.rotation, M::v3(0, 0, blade / 2)));
    V3 dir = M::len(out) > 1e-4f ? M::norm(out) : M::v3(0, 0, 1);
    mid = M::add(mid, Offset(u, dir, M::len(out), outShare));
    Q r = M::qmul(AxisAngle(axis, turns * 2 * M::PI * u), planned.rotation);
    return {M::sub(mid, M::rot(r, M::v3(0, 0, blade / 2))), r};
  }
};

using BladesApart = SaberTricks::BladesApart;

class BladeByEyes {
 public:
  using Pose = SaberTricks::Pose;
  static constexpr float kNear = 0.2f;
  float least = 9, at = 0;
  bool Step(bool trick, float t, Pose shown, M::V3 eyes, float blade) {
    bool ended = on && !trick;
    if (trick && !on) least = 9;
    if (trick)
      for (int i = on ? 1 : BladesApart::kSteps; i <= BladesApart::kSteps; i++) {
        Pose p = BladesApart::Mix(was, shown, i / float(BladesApart::kSteps));
        M::V3 way = M::rot(p.rotation, M::v3(0, 0, 1)), to = M::sub(eyes, p.position);
        float d = M::len(M::sub(to, M::mul(way, std::clamp(M::dot(to, way), 0.0f, blade))));
        if (d < least) least = d, at = t;
      }
    was = shown, on = trick;
    return ended && least < kNear;
  }

 private:
  bool on = false;
  Pose was;
};

}
