#include "Npc/SaberPlay.hpp"

#include <algorithm>
#include <limits>

#include "Npc/SaberPlay/SpMath.hpp"

namespace PalSaber {
using namespace SP;

namespace {
enum class Role : uint8_t { Start, Wind, Cut, Follow, Turn, Ready, ReadyLeave, Pass };

struct Key {
  float t = 0;
  V p, v;
  Q q;
  V w;
  Role role = Role::Start;
  float body = 0;
  V shoulder;
  uint64_t nextId = 0;
  float nextNoteTime = 0;
  float nextAhead = 0;
  float nextTc = 0;
  uint8_t nextOc = 0;
  float noteTime = -1;
  float dirX = 0, dirY = -1;
};

struct Stroke {
  uint64_t id = 0;
  float tc = 0, noteTime = 0, aim = 0, postScale = 1;
  bool stack = false;
  float round = 1;
  float loop = 1;
  V N, u, D, A, H;
  Q qC;
  float ahead = 0;
  float windAhead = 0;
  float thPre = 0, thPost = 0, hPre = 0, hPost = 0, Tpre = 0, Tpost = 0, omega = 0;
  float dirX = 0, dirY = -1;
  bool chain = false;
  float flowAmt = 0, flowElev = 0, flowYaw = 0;
};

constexpr float kM = 1.875f;
constexpr float kOmegaMax = 40.0f;
constexpr float kOmegaMin = 7.0f;
constexpr float kGroupWindow = 0.045f;
constexpr float kSliderLength = 0.12f;
constexpr float kSliderPace = 2;
constexpr float kGroupTurn = 45 * DEG;
constexpr float kStackShare = 0.55f;
constexpr float kTpreMinFlick = 0.05f;
constexpr float kTpreMinReset = 0.055f;
constexpr float kReplanEvery = 0.1f;
constexpr float kMinSeg = 0.03f;
constexpr float kMaxPre = 150 * DEG;
constexpr float kMaxPost = 130 * DEG;
constexpr float kStackContactSpeed = 32.0f;
constexpr float kLeaveLead = 0.3f;
constexpr float kDodgeTime = 0.22f;
constexpr float kBombClear = 0.30f;
constexpr float kOmegaMove = 32.0f;
constexpr float kHandSpeed = 6.8f;
constexpr float kEasyTravel = 0.12f;
constexpr float kTorsoHalfW = 0.23f;
constexpr float kTorsoHalfD = 0.18f;
constexpr float kChestAside = 0.12f;
constexpr float Knob(char const*, float value) { return value; }
constexpr float kHeadUp = 0.28f;
constexpr float kHeadClear = 0.15f;
constexpr float kTilt = 0.35f;
constexpr float kDownAhead = 0.6f;
constexpr float kSideAhead = 0.3f;
constexpr float kHandAhead = 0.12f;
constexpr float kReachTilts[] = {0.6f, 0.85f, 1.1f, 1.4f};
constexpr float kSqueeze = 0.45f;
constexpr float kRoundSpin = 3.5f;
constexpr float kRoundTime = 0.55f;
constexpr float kRoundSpeed = 0.35f;
constexpr float kTurnToNext = 0.5f;

uint64_t NoteId(Song::NoteInfo const& n) {
  uint64_t h = mix64((uint64_t)(int64_t)std::lround(n.time * 2000.0f));
  return mix64(h ^ (uint64_t)(int64_t)(n.color * 131 + n.lineIndex * 17 + n.lineLayer * 5 + n.cutDirection * 1009 + 77));
}

bool DirVec(int dir, float& x, float& y) {
  constexpr float d = 0.70710678f;
  switch (dir) {
    case 0: x = 0, y = 1; return true;
    case 1: x = 0, y = -1; return true;
    case 2: x = -1, y = 0; return true;
    case 3: x = 1, y = 0; return true;
    case 4: x = -d, y = d; return true;
    case 5: x = d, y = d; return true;
    case 6: x = -d, y = -d; return true;
    case 7: x = d, y = -d; return true;
    default: return false;
  }
}

float SegSegDist(V p0, V p1, V q0, V q1) {
  V d1 = p1 - p0, d2 = q1 - q0, r = p0 - q0;
  float a = dot(d1, d1), e = dot(d2, d2), f = dot(d2, r);
  float s = 0, t = 0;
  if (a < 1e-8f && e < 1e-8f) return len(r);
  if (a < 1e-8f) {
    t = clampf(f / e, 0, 1);
  } else {
    float c = dot(d1, r);
    if (e < 1e-8f) {
      s = clampf(-c / a, 0, 1);
    } else {
      float b = dot(d1, d2), den = a * e - b * b;
      s = den > 1e-8f ? clampf((b * f - c * e) / den, 0, 1) : 0;
      t = (b * s + f) / e;
      if (t < 0) t = 0, s = clampf(-c / a, 0, 1);
      else if (t > 1) t = 1, s = clampf((b - c) / a, 0, 1);
    }
  }
  return len((p0 + d1 * s) - (q0 + d2 * t));
}

struct LiveSource final : SaberNoteSource {
  void Notes(float t0, float t1, int color, std::vector<Song::NoteInfo>& out) override {
    Song::NotesBetween(t0, t1, color, out);
  }
  UnityEngine::Vector3 CutPosition(Song::NoteInfo const& n) override { return Song::NoteCutPosition(n); }
  void Bombs(float t0, float t1, std::vector<Song::NoteInfo>& out) override { Song::BombsBetween(t0, t1, out); }
};
LiveSource liveSource;
}

struct SaberPlayer::Impl {
  SaberPlayConfig cfg;
  int color = 1;
  float side = 1;
  V pOrigin;
  Q pRot;
  bool active = false, finishing = false, dirty = true;
  float finishTime = 0;
  V shoulder;
  Q facing;
  bool haveShoulder = false;
  V lastPlanShoulder;
  V meetPoint;
  bool haveMeet = false;
  V middle;
  bool haveMiddle = false;
  V walkTo;
  float walkSpeed = 0;
  V bodyNow;
  V WalkBy(float in) const { return norm(walkTo, V{}) * std::min(len(walkTo), walkSpeed * std::max(0.0f, in)); }
  std::vector<float> farNotes;
  float lastPlanT = -1e9f;
  std::vector<Key> keys;
  size_t committed = 0;
  float committedNoteTime = -1e9f;
  std::vector<SaberNotePlan> notes;
  std::vector<Song::NoteInfo> buf, otherBuf;
  std::vector<V> otherPos;
  std::vector<float> otherTime;
  struct Dodge {
    float t = 0;
    int line = 0, layer = 0;
    V at, by;
    bool settled = false;
  };
  std::vector<Dodge> dodges;
  SaberNoteSource* source = nullptr;
  V shift, noteShift;
  V restP;
  Q restQ;
  float beginT = 0, nowT = 0;
  float lastCutDirX = 0, lastCutDirY = 1, lastCutT = -1e9f;
  float nextGap = 9;
  V lastCutH;
  mutable bool haveShown = false;
  mutable V shownP;
  mutable Q shownQ;
  mutable float shownT = -1e9f;

  SaberNoteSource& Src() { return source ? *source : liveSource; }
  V PlayerFwd() const { return rot(pRot, V{0, 0, 1}); }
  V ToWorld(V p) const { return pOrigin + rot(pRot, p); }
  V BodyFwd() const {
    V f = rot(facing, V{0, 0, 1});
    f.y = 0;
    return norm(f, PlayerFwd());
  }
  V BodyRight() const { return cross(V{0, 1, 0}, BodyFwd()); }
  float Floor() const { return pOrigin.y; }
  float Arm() const { return cfg.armLength; }

  V UpHint(V D) const {
    V up{0, 1, 0};
    float du = dot(D, up);
    float k = clampf((std::fabs(du) - 0.6f) * 2.5f, 0, 1);
    V alt = du > 0 ? -BodyFwd() : BodyFwd();
    return norm(up * (1 - k) + alt * k, up);
  }

  V KeyPos(Key const& k) const { return haveShoulder ? k.p + (shoulder - k.shoulder) * k.body : k.p; }

  void Sway(float t, float e, V& p, Q& q) const {
    if (e <= 0) return;
    float ph = (float)(cfg.seed % 97) * 0.37f;
    V off{std::sin(1.1f * t + ph) * 0.012f, std::sin(0.8f * t + 2 * ph) * 0.010f, std::sin(0.6f * t + ph) * 0.008f};
    p = p + off * e;
    Q r = qmul(axisAngle(V{0, 1, 0}, 2.5f * DEG * e * std::sin(0.7f * t + ph)),
               axisAngle(BodyRight(), 2.0f * DEG * e * std::sin(0.9f * t + 1 + ph)));
    q = qmul(r, q);
  }

  void Final(float t, V& p, Q& q) const;
  void ClearHead(V& p, Q& q) const {
    float clear = kHeadClear;
    if (clear <= 0) return;
    V head = (haveMiddle ? middle : shoulder - BodyRight() * (side * kChestAside)) + V{0, kHeadUp, 0};
    V D = fwdOf(q), palm = p - D * cfg.gripBack;
    float s = clampf(dot(head - palm, D), 0, cfg.bladeLength);
    float near = smooth01((s - 0.04f) / 0.08f);
    if (near <= 0) return;
    V off = (palm + D * s) - head;
    float need = clear - len(off);
    if (need <= 0) return;
    V away = off - D * dot(off, D);
    if (len(away) < 1e-3f) away = BodyFwd() - D * dot(BodyFwd(), D);
    away = norm(away, BodyFwd());
    q = qnorm(qmul(axisAngle(cross(D, away), near * std::min(std::atan2(need, s), 35 * DEG)), q));
    p = palm + fwdOf(q) * cfg.gripBack;
  }

  float CutFree(float t) const {
    float near = std::min(9.0f, std::fabs(lastCutT - t));
    for (auto const& k : keys)
      if (k.role == Role::Cut) near = std::min(near, std::fabs(k.t - t));
    float x = clampf((near - 0.035f) / 0.09f, 0, 1);
    return x * x * (3 - 2 * x);
  }
  V DodgeAt(float t, size_t until) const {
    V sum;
    float weights = 0;
    for (size_t i = 0; i < until && i < dodges.size(); i++) {
      float x = std::fabs(t - dodges[i].t) / kDodgeTime;
      if (x >= 1 || len(dodges[i].by) < 1e-4f) continue;
      float w = x < 0.25f ? 1.0f : (1 - (x - 0.25f) / 0.75f);
      w = w * w * (3 - 2 * w);
      sum = sum + dodges[i].by * (w * w), weights += w;
    }
    return weights > 1e-4f ? sum * (1 / weights) : V{};
  }
  void PlanDodges(float t) {
    V zf = PlayerFwd(), up{0, 1, 0}, out = BodyRight() * side;
    float njs = std::max(cfg.njs, 1.0f);
    constexpr int kSteps = 8;
    for (size_t i = 0; i < dodges.size(); i++) {
      auto& d = dodges[i];
      if (d.settled || d.t > t + 0.6f) continue;
      d.by = V{};
      if (d.t < t + kDodgeTime) {
        d.settled = true;
        continue;
      }
      if (d.t < t + kDodgeTime + 0.12f) d.settled = true;
      float before = lastCutT, after = 1e9f;
      for (auto const& k : keys)
        if (k.role == Role::Cut) {
          if (k.t <= d.t) before = std::max(before, k.t);
          else after = std::min(after, k.t);
        }
      float room = after - before, most = clampf(0.9f * (room - 0.1f), 0.0f, 0.4f);
      if (room < 0.25f) continue;
      V ps[kSteps], fs[kSteps], bombs[kSteps];
      float nearest = 1e9f;
      for (int n = 0; n < kSteps; n++) {
        float tau = d.t - 0.11f + 0.02f * (float)n;
        Q q;
        Eval(tau, ps[n], q);
        fs[n] = fwdOf(q);
        bombs[n] = d.at + zf * (njs * (d.t - tau));
        nearest = std::min(nearest, len(ps[n] + fs[n] * clampf(dot(bombs[n] - ps[n], fs[n]), 0, cfg.bladeLength) - bombs[n]));
        ps[n] = ps[n] + DodgeAt(tau, i) * CutFree(tau);
      }
      if (nearest > kBombClear + 0.4f) continue;
      auto closest = [&](V by, V* aside) {
        float best = 1e9f;
        for (int n = 0; n < kSteps; n++) {
          V p = ps[n] + by * CutFree(d.t - 0.11f + 0.02f * (float)n), f = fs[n];
          V off = p + f * clampf(dot(bombs[n] - p, f), 0, cfg.bladeLength) - bombs[n];
          if (len(off) >= best) continue;
          best = len(off);
          off = off - zf * dot(off, zf) - f * dot(off, f);
          if (aside) *aside = norm(off, norm(out * 0.5f + up, up));
        }
        return best;
      };
      auto fits = [&](V by) {
        for (int n = 0; n < kSteps; n += 3) {
          V p = ps[n] + by, palm = p - fs[n] * cfg.gripBack;
          float tx, tz;
          if (len(palm - shoulder) > Arm() || TorsoMetric(palm, tx, tz) < 1) return false;
          if ((p + fs[n] * cfg.bladeLength).y < Floor() - cfg.floorClip) return false;
        }
        return true;
      };
      V aside;
      float have = closest(V{}, &aside);
      if (have >= kBombClear) continue;
      float gained = have;
      for (V dir : {aside, up, out, aside * -1.0f}) {
        for (float l = std::min(most, kBombClear + 0.05f - (dir.x == aside.x && dir.y == aside.y ? have : 0)); l > 0.05f; l *= 0.7f) {
          if (!fits(dir * l)) continue;
          if (float c = closest(dir * l, nullptr); c > gained + 0.02f) gained = c, d.by = dir * l;
          break;
        }
        if (gained >= kBombClear) break;
      }
    }
  }

  static void SegPose(Key const& k0, Key const& k1, float t, V& p, Q& q) { SegPose(k0, k1, t, p, q, k0.p, k1.p); }
  static V RotRate(V r, V w) {
    float a = len(r);
    if (a < 1e-3f) return w;
    float c = 1 / (a * a) - std::cos(a * 0.5f) / (2 * a * std::max(std::sin(a * 0.5f), 1e-3f));
    V x = cross(r, w);
    return w - x * 0.5f + cross(r, x) * c;
  }
  static void SegPose(Key const& k0, Key const& k1, float t, V& p, Q& q, V p0, V p1) {
    float T = k1.t - k0.t;
    float s = T > 1e-6f ? clampf((t - k0.t) / T, 0, 1) : 1;
    Hermite5 h(s);
    p = p0 * h.h00 + k0.v * (T * h.h10) + p1 * h.h01 + k1.v * (T * h.h11);
    if (len(k1.w) > len(k0.w)) {
      V d0 = qlog(qmul(k0.q, qinv(k1.q)));
      V r = d0 * h.h00 + RotRate(d0, k0.w) * (T * h.h10) + k1.w * (T * h.h11);
      q = qmul(qexp(r), k1.q);
    } else {
      V d1 = qlog(qmul(k1.q, qinv(k0.q)));
      V r = k0.w * (T * h.h10) + d1 * h.h01 + RotRate(d1, k1.w) * (T * h.h11);
      q = qmul(qexp(r), k0.q);
    }
    q = qnorm(q);
  }
  static float smooth01(float x) {
    x = clampf(x, 0, 1);
    return x * x * (3 - 2 * x);
  }
  void Eval(float t, V& p, Q& q) const {
    if (keys.empty()) {
      p = restP, q = restQ;
      return;
    }
    if (t <= keys.front().t) {
      p = KeyPos(keys.front()), q = keys.front().q;
      return;
    }
    Key const& last = keys.back();
    if (t >= last.t) {
      p = KeyPos(last), q = last.q;
      if (last.role == Role::Ready) {
        Sway(t, smooth01((t - last.t) / 0.6f), p, q);
      }
      return;
    }
    auto it = std::upper_bound(keys.begin(), keys.end(), t, [](float tt, Key const& k) { return tt < k.t; });
    Key const& k1 = *it;
    Key const& k0 = *(it - 1);
    float T = k1.t - k0.t;
    float s = T > 1e-6f ? (t - k0.t) / T : 1;
    SegPose(k0, k1, t, p, q, KeyPos(k0), KeyPos(k1));
    if (k0.role == Role::Ready && k1.role == Role::ReadyLeave) {
      Sway(t, smooth01((t - k0.t) / 0.6f) * smooth01((k1.t - t) / kLeaveLead), p, q);
    }
  }

  float OutOfBody(V palm) const {
    V d = palm - (haveMiddle ? middle : shoulder - BodyRight() * (side * kChestAside));
    float up = smooth01((d.y + 0.75f) / 0.35f) * smooth01((0.55f - d.y) / 0.25f);
    float x = dot(d, BodyRight()) / lerpf(0.26f, 0.22f, smooth01((d.y + 0.02f) / 0.14f)), z = dot(d, BodyFwd());
    float u = 1 - x * x;
    if (up <= 0 || u <= 0) return 0;
    float in = 0.17f * smooth01(u) - z;
    in = 0.5f * (in + std::sqrt(in * in + 0.0016f));
    return in * up * smooth01(u * 3) * smooth01((z + 0.60f) / 0.45f);
  }

  void Constrain(V& p, Q const& q, bool torso = false) const {
    if (!haveShoulder) return;
    V palm = p - fwdOf(q) * cfg.gripBack;
    V ds = palm - shoulder;
    float r = len(ds), lim = Arm() * 0.97f;
    if (r > lim) palm = shoulder + ds * (lim / r);
    float rMin = Knob("RMIN", 0.45f) * Arm();
    if (r < rMin) {
      float out;
      V dir = OutOfBall(ds, r, rMin, out);
      palm = palm + dir * out;
    }
    float x, z, m = TorsoMetric(palm, x, z);
    if (torso && m < 1) {
      if (z < 0) z = -z * 0.3f;
      float l = std::sqrt(x * x + z * z);
      if (l < 1e-3f) x = 0, z = 1, l = 1;
      x /= l, z /= l;
      V centre = shoulder - BodyRight() * (side * 0.19f);
      V out = BodyRight() * (x * kTorsoHalfW) + BodyFwd() * (z * kTorsoHalfD);
      palm.x = centre.x + out.x, palm.z = centre.z + out.z;
    }
    palm = palm + BodyFwd() * OutOfBody(palm);
    p = palm + fwdOf(q) * cfg.gripBack;
  }

  V OutOfBall(V d, float r, float rMin, float& out) const {
    V dir = norm(d + BodyFwd() * (0.8f * rMin), BodyFwd());
    float b = dot(d, dir);
    out = -b + std::sqrt(std::max(0.0f, b * b - (r * r - rMin * rMin)));
    return dir;
  }

  float WristAxis(V a, V D, V& n) const {
    V fp = BodyFwd() - a * dot(a, BodyFwd());
    if (len(fp) < 1e-3f) fp = BodyRight() * side - a * dot(a, BodyRight() * side);
    V s = cross(a, D) + cross(a, norm(fp)) * 0.5f;
    float l = len(s);
    n = l > 1e-4f ? s * (1 / l) : V{1, 0, 0};
    return smooth01(l / 0.15f);
  }
  void KeepWrist(V& p, Q& q) const {
    float minA = Knob("WMIN", 40) * DEG * (Flow() > 0 ? 1.0f : 0.0f);
    if (minA <= 0 || !haveShoulder) return;
    V D = fwdOf(q), palm = p - D * cfg.gripBack, a = norm(palm - shoulder, BodyFwd());
    float ang = std::acos(clampf(dot(a, D), -1, 1));
    if (ang >= minA || len(palm - shoulder) < 0.1f) return;
    V n;
    float k = WristAxis(a, D, n);
    q = qnorm(qmul(axisAngle(n, (minA - ang) * k), q));
    p = palm + fwdOf(q) * cfg.gripBack;
  }

  float TorsoMetric(V palm, float& x, float& z) const {
    x = z = 10;
    if (!haveShoulder || palm.y < shoulder.y - 0.75f || palm.y > shoulder.y + 0.12f) return 10;
    V centre = shoulder - BodyRight() * (side * 0.19f);
    V d = palm - centre;
    x = dot(d, BodyRight()) / kTorsoHalfW;
    z = dot(d, BodyFwd()) / kTorsoHalfD;
    return x * x + z * z;
  }

  void ReadyPose(V& p, Q& q) const {
    V f = BodyFwd(), rt = BodyRight(), up{0, 1, 0};
    V palm = shoulder + rt * (side * 0.05f) + up * -0.27f + f * 0.27f;
    V D = norm(f * 0.75f + up * 0.5f + rt * (side * 0.15f));
    q = lookRot(D, UpHint(D));
    p = palm + D * cfg.gripBack;
    Constrain(p, q, true);
  }

  void PointAhead(V& p, Q& q, float amount) const {
    V D = fwdOf(q), f = BodyFwd();
    float z = dot(D, f), y = D.y;
    float down = smooth01((-y - 0.15f) / 0.45f) * (kDownAhead - z), aside = smooth01((0.75f - y) / 0.4f) * (kSideAhead - z);
    float more = std::max(down, aside) * amount;
    if (more <= 0) return;
    V rest = D - f * z;
    float to = z + more, l = len(rest);
    if (l < 1e-3f) return;
    V D2 = f * to + rest * (std::sqrt(std::max(0.0f, 1 - to * to)) / l);
    V palm = p - D * cfg.gripBack + f * (kHandAhead * std::min(more, 1.0f));
    q = lookRot(D2, UpHint(D2));
    p = palm + D2 * cfg.gripBack;
    Constrain(p, q);
  }

  void StrokePose(Stroke const& st, float sgn, float angle, float h, V& p, Q& q, float ahead = -1, float Tpre = -1) const {
    if (ahead < 0) ahead = sgn > 0 ? 1 : st.windAhead;
    float flowF = 0;
    if (sgn < 0 && st.flowAmt > 0) {
      flowF = st.flowAmt * smooth01(angle / std::max(Knob("FLOWREF", 0.2f) * st.thPre, 1e-3f));
      ahead *= 1 - flowF;
    }
    float maxTurn = std::max(angle, kOmegaMax * (Tpre > 0 ? Tpre : st.Tpre) / kM);
    float inShift = 0;
    if (flowF > 0) {
      V back = st.u * -1.0f;
      float in = std::max(0.0f, -dot(back, BodyRight() * side)), down = std::max(0.0f, -back.y);
      h *= 1 + Knob("FLOWH", 1.0f) * flowF * clampf(std::max(in, down), 0, 1);
      inShift = Knob("FLOWIN", 0.24f) * flowF * in;
    }
    for (int i = 0; i < 6; i++) {
      q = qmul(axisAngle(st.A, sgn * angle), st.qC);
      p = st.H + st.u * (sgn * h) - BodyRight() * (side * inShift);
      if (flowF > 0) FlowWind(st, flowF, maxTurn, p, q);
      Constrain(p, q);
      KeepWrist(p, q);
      if (ahead > 0) PointAhead(p, q, ahead);
      V tip = p + fwdOf(q) * cfg.bladeLength;
      if (tip.y >= Floor() - cfg.floorClip && p.y >= Floor() + 0.3f) break;
      angle *= 0.85f;
      h *= 0.85f;
      flowF *= 0.75f;
    }
  }

  float Flow() const { return clampf(Knob("FLOW", cfg.flow), 0, 1); }

  void FlowWind(Stroke const& st, float f, float maxTurn, V& p, Q& q) const {
    float fx = -st.dirX * side, fy = st.dirY;
    if (fx * fx + fy * fy < 0.25f) return;
    static constexpr float kTab[8][2] = {{7, 122}, {-38, 116}, {-45, 125}, {-33, -120}, {-8, -120}, {26, -127},
                                         {50, 140}, {35, 130}};
    float a = std::atan2(fy, fx) / (45 * DEG);
    if (a < 0) a += 8;
    int i0 = (int)a % 8, i1 = (i0 + 1) % 8;
    float w = a - std::floor(a);
    V up{0, 1, 0}, fw = BodyFwd(), rt = BodyRight() * side;
    auto dirOf = [&](float e, float y) {
      e *= DEG, y *= DEG;
      return up * std::sin(e) + (fw * std::cos(y) + rt * std::sin(y)) * std::cos(e);
    };
    float push = Knob("FLOWYAW", 20);
    auto row = [&](int i) { return dirOf(kTab[i][0], kTab[i][1] + (kTab[i][1] > 0 ? push : -push)); };
    V Dt = norm(row(i0) * (1 - w) + row(i1) * w, fw);
    {
      float e = std::asin(clampf(Dt.y, -1, 1)) / DEG + Knob("FLOWSE", 12) * st.flowElev;
      float y = std::atan2(dot(Dt, rt), dot(Dt, fw)) / DEG + Knob("FLOWSY", 10) * st.flowYaw;
      Dt = dirOf(clampf(e, -75, 75), y);
    }
    V Dc = fwdOf(st.qC);
    float full = angleBetween(Dc, Dt);
    if (full < 1e-3f) return;
    Q qf = qnorm(qmul(axisAngle(norm(cross(Dc, Dt), st.A), full), st.qC));
    V palm = p - fwdOf(q) * cfg.gripBack;
    float most = std::min(Knob("FLOWMAX", 165) * DEG, maxTurn);
    Q q2 = Slerp(q, qf, f);
    for (int i = 0; i < 10 && f > 0.01f && QAngle(qmul(st.qC, qinv(q2))) > most; i++) f *= 0.8f, q2 = Slerp(q, qf, f);
    q = q2;
    p = palm + fwdOf(q) * cfg.gripBack;
  }
  static Q Slerp(Q a, Q b, float t) {
    if (a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w < 0) b = Q{-b.x, -b.y, -b.z, -b.w};
    return qnorm(qmul(qexp(qlog(qmul(b, qinv(a))) * t), a));
  }
  static float QAngle(Q d) { return 2 * std::acos(clampf(std::fabs(d.w), 0, 1)); }

  float Tmove(V pa, Q qa, V pb, Q qb) const {
    float a = angleBetween(fwdOf(qa), fwdOf(qb));
    float d = len(pa - pb);
    return clampf(0.15f + 0.12f * a + 0.5f * d, 0.15f, 0.7f);
  }

  Key MakeKey(float t, V p, Q q, Role role, float body) const {
    Key k;
    k.t = t, k.p = p, k.q = q, k.role = role, k.body = body, k.shoulder = shoulder;
    return k;
  }

  void Record(Song::NoteInfo const& n, float aimTime, float cutTime, SaberNoteOutcome oc, V target, float reach) {
    SaberNotePlan r;
    r.noteTime = n.time, r.aimTime = aimTime, r.cutTime = cutTime, r.cutDirection = n.cutDirection, r.lineIndex = n.lineIndex,
    r.lineLayer = n.lineLayer, r.outcome = oc, r.target = toU(target), r.reach = reach;
    if (oc == SaberNoteOutcome::Unreachable) r.shift = toU(noteShift);
    notes.push_back(r);
  }

  V LimitAcross(V D) const {
    V Dp = rot(qinv(pRot), D);
    float towardsOther = color == 0 ? 1.0f : -1.0f;
    float maxAcross = cfg.tipAcross / std::max(0.75f * cfg.bladeLength, 0.1f);
    if (Dp.x * towardsOther > maxAcross) {
      Dp.x = maxAcross * towardsOther;
      D = norm(rot(pRot, Dp));
    }
    return D;
  }

  int GroupSize(Song::NoteInfo const* g, size_t left) {
    size_t n = 1;
    while (n < left && g[n].time - g[0].time < kGroupWindow) n++;
    while (n < left && g[n].time - g[n - 1].time < kGroupWindow && g[n].time - g[0].time < kSliderLength) {
      V a = fromU(Src().CutPosition(g[0])), b = fromU(Src().CutPosition(g[n - 1])), c = fromU(Src().CutPosition(g[n]));
      V so = b - a, on = c - b;
      so.z = on.z = 0;
      float cx = 0, cy = 0;
      bool arrow = false;
      for (size_t i = 0; i <= n && !arrow; i++) arrow = DirVec(g[i].cutDirection, cx, cy);
      if (len(on) > 0.1f && ((len(so) > 0.1f && dot(norm(so), norm(on)) < 0.7f) || (arrow && dot(norm(on), V{cx, cy, 0}) < 0.5f))) break;
      n++;
    }
    return (int)n;
  }

  void AlongGroup(Song::NoteInfo const* g, int count, bool arrow, float& cx, float& cy) {
    V line;
    bool inTime = false;
    int from = 0, to = 0;
    V at = fromU(Src().CutPosition(g[0]));
    for (int pass = 0; pass < 2; pass++) {
      V best = at;
      for (int i = 0; i < count; i++) {
        V p = fromU(Src().CutPosition(g[i]));
        p.z = at.z;
        if (len(p - at) > len(best - at) + 0.01f) best = p, to = i;
      }
      line = best - at;
      if (pass == 0) at = best, from = to, to = 0;
    }
    line.z = 0;
    inTime = std::fabs(g[to].time - g[from].time) > 0.01f;
    if (g[to].time < g[from].time) line = line * -1.0f;
    if (len(line) < 0.3f) return;
    bool isFar = len(line) > 0.75f;
    line = norm(line);
    V c{cx, cy, 0};
    if (arrow ? dot(line, c) < 0 : !inTime && dot(line, c) < 0) line = line * -1.0f;
    float off = std::acos(clampf(dot(line, c), -1, 1));
    if (!arrow) {
      if (off < 60 * DEG || isFar || inTime) cx = line.x, cy = line.y;
      return;
    }
    if (off > 75 * DEG) return;
    float a = std::min(off, kGroupTurn) * (c.x * line.y - c.y * line.x < 0 ? -1.0f : 1.0f);
    cx = c.x * std::cos(a) - c.y * std::sin(a), cy = c.x * std::sin(a) + c.y * std::cos(a);
  }

  bool MakeStroke(Song::NoteInfo const* g, int count, float lastDirX, float lastDirY, float lastCutT, V prevH,
                  float prevT, Key const* fixed, Stroke& st, SaberNoteOutcome& oc, float& reachOut) {
    Song::NoteInfo const& n0 = g[0];
    st.id = NoteId(n0);
    Rand r(st.id ^ ((uint64_t)cfg.seed * 0x9E3779B97F4A7C15ull));
    auto error = [&r] { return clampf(r.gauss(), -2, 2); };
    float gT = error(), gX = error(), gY = error(), gA = error();
    for (int i = 0; i < 3; i++) r.uniform();
    r.sign(), r.uniform();
    float g1 = r.gauss(), g2 = r.gauss(), g3 = r.gauss(), g4 = r.gauss();
    float uFlow = r.uniform(), gFlowE = r.gauss(), gFlowY = r.gauss();
    st.flowAmt = Flow() * lerpf(0.7f, 1.0f, uFlow), st.flowElev = gFlowE, st.flowYaw = gFlowY;
    float sk = clampf(cfg.skill, 0, 1);

    V P;
    float tMean = 0;
    int dir = 8;
    st.noteTime = n0.time;
    st.chain = false;
    for (int i = 0; i < count; i++) {
      P = P + fromU(Src().CutPosition(g[i]));
      tMean += g[i].time;
      st.noteTime = std::max(st.noteTime, g[i].time);
      if (dir == 8 && g[i].cutDirection >= 0 && g[i].cutDirection < 8) dir = g[i].cutDirection;
      st.chain = st.chain || g[i].chainHead;
    }
    P = P * (1.0f / count);
    tMean /= count;
    float cx, cy;
    bool arrow = DirVec(dir, cx, cy);
    if (!arrow) {
      if (tMean - lastCutT < 0.8f) cx = -lastDirX, cy = -lastDirY;
      else cx = 0, cy = -1;
    }
    if (count > 1) AlongGroup(g, count, arrow, cx, cy);
    float spread = 0;
    if (count > 1) {
      float lo = 1e9f, hi = -1e9f;
      for (int i = 0; i < count; i++) {
        V Pi = fromU(Src().CutPosition(g[i]));
        float a = Pi.x * cx + Pi.y * cy;
        lo = std::min(lo, a), hi = std::max(hi, a);
      }
      spread = hi - lo;
    }
    float njs = std::max(cfg.njs, 1.0f);
    float ahead = std::max(0.0f, cfg.meetAhead);
    if (fixed) ahead = fixed->nextAhead;
    else if (haveMeet) ahead = clampf(rot(qinv(pRot), meetPoint - pOrigin).z - P.z, -0.5f, 2.0f);
    st.ahead = ahead;
    P.z += ahead;
    tMean -= ahead / njs;
    st.dirX = cx, st.dirY = cy;

    float sigT = lerpf(0.035f, 0.006f, sk), sigX = lerpf(0.045f, 0.008f, sk), sigA = lerpf(12.0f, 2.5f, sk) * DEG;
    float dt = sigT * (0.6f * driftNoise(n0.time, cfg.seed, 2.3f) + 0.8f * gT);
    dt *= clampf((std::min(n0.time - lastCutT, nextGap) - 0.15f) / 0.3f, 0, 1);
    P.x += sigX * gX;
    P.y += sigX * gY;
    float ang = sigA * gA;
    float ca = std::cos(ang), sa = std::sin(ang);
    float ex = cx * ca - cy * sa, ey = cx * sa + cy * ca;
    oc = SaberNoteOutcome::Cut;
    if (fixed) {
      oc = (SaberNoteOutcome)fixed->nextOc;
      dt = fixed->nextTc - tMean;
    }
    st.aim = tMean;
    st.tc = tMean + dt;

    V N = ToWorld(P);
    V zf = PlayerFwd();
    V c = norm(rot(pRot, V{ex, ey, 0}));
    V cN = norm(rot(pRot, V{cx, cy, 0}));
    V S = shoulder;
    V toN = N - S;
    float dist = len(toN);
    V bf = BodyFwd();
    V bias = dot(zf, bf) > 0.2f ? zf : bf;
    auto fit = [&](V D, V& Dout, V& uOut, float tilt = kTilt) {
      float zD = dot(zf, D);
      if (zD < 0.3f) {
        Dout = norm(D - cN * dot(cN, D), bias);
        uOut = norm(c - Dout * dot(c, Dout), cN);
        return;
      }
      float cD = dot(cN, D), lim = tilt * zD;
      if (std::fabs(cD) > lim) D = norm(D - cN * (cD - clampf(cD, -lim, lim)));
      zD = dot(zf, D);
      Dout = D;
      uOut = norm(c - zf * (dot(c, D) / zD));
    };
    float L = cfg.bladeLength, dMin = 0.22f * L, dMax = 0.92f * L, rStar = 0.78f * Arm();
    float sweetAt = spread > 0.6f ? 0.8f : 0.55f;
    float dtPrev = st.tc - prevT;
    bool usePrev = dtPrev < 0.8f;
    auto solve = [&](V D, float& d, float& reach) {
      V O = N - D * cfg.gripBack;
      float best = 1e30f;
      for (int i = 0; i <= 16; i++) {
        float di = dMin + (dMax - dMin) * (float)i / 16.0f;
        V palm = O - D * di;
        float r = len(palm - S);
        float e = (r - rStar) / 0.12f, sweet = (di - sweetAt * L) / 0.45f;
        float behind = std::max(0.0f, 0.05f - dot(palm - S, bf)) / 0.1f;
        float tx, tz, inside = std::max(0.0f, 1.0f - TorsoMetric(palm, tx, tz)) / 0.35f;
        float over = std::max(0.0f, rot(qinv(pRot), D).x * (color == 0 ? 1.0f : -1.0f) * (L - di) - cfg.tipAcross + 0.02f) / 0.05f;
        float cost = 0.4f * e * e + 0.5f * sweet * sweet + behind * behind + inside * inside + over * over;
        if (usePrev) {
          float tr = len((N - D * di) - prevH) / (kEasyTravel * std::max(dtPrev, 0.1f));
          cost += tr * tr;
        }
        if (r > 0.93f * Arm()) {
          float over = (r - 0.93f * Arm()) / 0.01f;
          cost += over * over;
        }
        if (r > Arm()) cost += 1e6f + 1e4f * r;
        if (cost < best) best = cost, d = di, reach = r;
      }
    };
    float wBias = dist < 0.45f ? 0.7f : 0.4f;
    V D, u;
    fit(LimitAcross(norm(norm(toN) * (1 - wBias) + bias * wBias)), D, u);
    float d = dMin, reach = 1e9f;
    solve(D, d, reach);
    if (reach > Arm()) {
      V D2, u2;
      float d2 = dMin, reach2 = 1e9f;
      fit(LimitAcross(norm(toN)), D2, u2);
      solve(D2, d2, reach2);
      if (reach2 < reach) D = D2, u = u2, d = d2, reach = reach2;
      for (float tilt : kReachTilts) {
        if (reach <= Arm()) break;
        fit(LimitAcross(norm(toN)), D2, u2, tilt);
        solve(D2, d2, reach2);
        if (reach2 < reach) D = D2, u = u2, d = d2, reach = reach2;
      }
    }
    reachOut = reach;
    if (reach > Arm()) {
      V pd = (N - D * (d + cfg.gripBack)) - S;
      pd.y = 0;
      float need = reach - Arm() * 0.9f;
      V s = norm(pd, V{0, 0, 0}) * need;
      if (st.tc > nowT && len(s) > len(shift)) shift = s;
      noteShift = s;
      return false;
    }
    V A = norm(cross(D, u));
    st.N = N, st.D = D, st.u = u, st.A = A;
    st.H = N - D * d;
    st.qC = lookRot(D, UpHint(D));

    float sw = clampf(cfg.swing, 0.3f, 1.3f);
    st.thPre = std::min(kMaxPre, 100 * DEG * lerpf(0.85f, 1.05f, sk) * sw * (1 + 0.08f * g1));
    st.thPost = std::min(kMaxPost, 65 * DEG * lerpf(0.9f, 1.05f, sk) * sw * (1 + 0.10f * g2));
    st.hPre = 0.45f * clampf(1 + 0.28f * g3, 0.5f, 1.5f);
    st.windAhead = smooth01((st.tc - lastCutT - 0.5f) / 0.3f);
    st.hPost = 0.40f * clampf(1 + 0.28f * g2, 0.5f, 1.5f);
    st.Tpre = 0.75f * std::max(1.0f, sw) * lerpf(0.32f, 0.25f, sk) * (1 + 0.07f * g4);
    st.stack = spread > 0.1f;
    if (st.stack) st.windAhead = 0;
    st.loop = clampf(1 + 0.4f * g1, 0.3f, 1.7f);
    st.round = clampf(1 + 0.3f * g4, 0.5f, 1.5f);
    if (spread > 0.1f) {
      float lasts = g[count - 1].time - g[0].time;
      float speed = lasts > 0.01f ? std::min(kStackContactSpeed, kSliderPace * spread / lasts) : kStackContactSpeed;
      float omegaNeed = std::min(kOmegaMax, speed / std::max(d, 0.2f));
      st.Tpre = clampf(kM * st.thPre / omegaNeed, 0.12f, st.Tpre);
    }
    if (st.chain) {
      st.thPost = std::min(st.thPost * 1.6f, kMaxPost);
      st.hPost *= 1.8f;
    }
    return true;
  }

  void CutKeys(Stroke& st, Key const& W, float postScale, Key& C, Key& F) const {
    float Tpre = std::max(st.tc - W.t, 0.02f);
    V rv = qlog(qmul(st.qC, qinv(W.q)));
    float th = std::max(dot(rv, st.A), 0.0f);
    st.omega = clampf(kM * th / Tpre, kOmegaMin, kOmegaMax);
    float hEff = std::max(dot(st.H - W.p, st.u), 0.0f);
    C = MakeKey(st.tc, st.H, st.qC, Role::Cut, 0);
    C.v = st.u * std::min(kM * hEff / Tpre, 5.5f * clampf(Tpre / 0.15f, 0.5f, 1.0f));
    {
      V arm = st.H - fwdOf(st.qC) * cfg.gripBack - shoulder;
      float v = dot(C.v, norm(arm, BodyFwd())), room = std::max(0.0f, 0.97f * Arm() - len(arm)) / 0.08f;
      if (v > 0 && v > room) C.v = C.v * std::max(0.35f, room / v);
    }
    C.w = st.A * st.omega;
    C.noteTime = st.noteTime;
    C.dirX = st.dirX, C.dirY = st.dirY;
    float thPost = st.thPost * postScale;
    st.Tpost = clampf(kM * thPost / st.omega, 0.06f, 0.5f);
    thPost = st.omega * st.Tpost / kM;
    V p;
    Q q;
    StrokePose(st, +1, thPost, st.hPost * postScale, p, q);
    F = MakeKey(st.tc + st.Tpost, p, q, Role::Follow, 0.5f);
  }

  void RefollowKey(Stroke& st, float Tpost, Key& F, float ahead) const {
    float thPost = std::min({st.omega * Tpost / kM, kMaxPost, 1.5f * st.thPost});
    float k = st.Tpost > 1e-4f ? Tpost / st.Tpost : 1;
    V p;
    Q q;
    StrokePose(st, +1, thPost, st.hPost * st.postScale * std::min(1.0f, k), p, q, ahead);
    F = MakeKey(st.tc + Tpost, p, q, Role::Follow, 0.5f);
  }

  float ClashDist(Key const& a, Key const& b) const {
    float best = 1e9f;
    if (otherTime.empty()) return best;
    V zf = PlayerFwd();
    float njs = std::max(cfg.njs, 1.0f);
    for (size_t i = 0; i < otherTime.size(); i++) {
      float ot = otherTime[i];
      if (ot < a.t - 0.05f || ot > b.t + 0.25f) continue;
      for (int k = 1; k < 10; k++) {
        float tau = a.t + (b.t - a.t) * (float)k / 10.0f;
        if (tau < ot - 0.25f || tau > ot + 0.03f) continue;
        V p;
        Q q;
        SegPose(a, b, tau, p, q);
        V o = otherPos[i] + zf * (njs * (ot - tau));
        best = std::min(best, SegSegDist(p, p + fwdOf(q) * cfg.bladeLength, o, o));
      }
    }
    return best;
  }

  void PushCutAndFollow(Stroke& st) {
    Key W = keys.back();
    Key C, F;
    CutKeys(st, W, 1.0f, C, F);
    if (cfg.avoidOtherColour) {
      bool freshWind = W.role == Role::Wind && keys.size() - 1 >= committed;
      for (int i = 0; freshWind && i < 2 && ClashDist(W, C) < 0.3f; i++) {
        float k = i == 0 ? 0.6f : 0.35f;
        StrokePose(st, -1, st.thPre * k, st.hPre * k, W.p, W.q);
        keys.back() = W;
        CutKeys(st, W, 1.0f, C, F);
      }
      for (int i = 0; i < 2 && ClashDist(C, F) < 0.3f; i++) {
        st.postScale = i == 0 ? 0.55f : 0.3f;
        CutKeys(st, W, st.postScale, C, F);
      }
    }
    auto bows = [&](Key const& a, Key const& b) {
      for (float s : {0.3f, 0.5f, 0.7f}) {
        V p;
        Q q;
        SegPose(a, b, a.t + (b.t - a.t) * s, p, q);
        if (len(p - fwdOf(q) * cfg.gripBack - shoulder) > Arm() * 1.03f) return true;
      }
      return false;
    };
    for (int i = 0; i < 4 && bows(keys.back(), C); i++) {
      if (keys.size() > committed) keys.back().v = keys.back().v * 0.5f;
      C.v = C.v * 0.75f;
    }
    for (int i = 0; i < 3 && bows(C, F); i++) C.v = C.v * 0.75f;
    keys.push_back(C);
    keys.push_back(F);
  }

  void HoldPose(Stroke const& st, V& p, Q& q) const {
    StrokePose(st, -1, 0.95f * st.thPre, 0.95f * st.hPre, p, q, 1);
    Constrain(p, q, true);
  }
  bool RestsAt(V p, Q q) const {
    return len(KeyPos(keys.back()) - p) < 0.2f && len(qlog(qmul(q, qinv(keys.back().q)))) < 35 * DEG;
  }

  void MaybeRest(Stroke const& st, float tNext, V pn, Q qn, bool resting = false) {
    if (!resting && tNext - keys.back().t <= cfg.relaxGap) return;
    V pr;
    Q qr;
    HoldPose(st, pr, qr);
    if (keys.back().role == Role::Ready) {
      if (RestsAt(pr, qr)) {
        pr = KeyPos(keys.back()), qr = keys.back().q;
      } else {
        if (keys.back().t < nowT) AnchorNow(nowT);
        keys.back().role = Role::Start, resting = false;
      }
    }
    Key const L = keys.back();
    float Ta = L.role == Role::Ready ? 0 : Tmove(L.p, L.q, pr, qr);
    float Tb = Tmove(pr, qr, pn, qn);
    if (!resting && L.t + Ta + 0.25f + Tb > tNext) return;
    if (L.role != Role::Ready) keys.push_back(MakeKey(L.t + Ta, pr, qr, Role::Ready, 1));
    keys.push_back(MakeKey(tNext - Tb, pr, qr, Role::ReadyLeave, 1));
  }

  float WindAngle(Stroke const& st, float k, float Tpre) const {
    return std::min(st.thPre * k, kOmegaMax * Tpre / kM);
  }

  static float HandShare(Stroke const& st, float Tpre) { return clampf(Tpre / st.Tpre, 0.0f, 1.0f); }

  void KeepTurning(Key& k, Stroke const& st, float sgn, float T) const {
    V aside = st.A;
    if (dot(aside, BodyRight() * side + V{0, 0.35f, 0}) < 0) aside = aside * -1.0f;
    GoAside(k, aside * sgn, st.round, T);
  }
  void GoAside(Key& k, V aside, float share, float T) const {
    share *= std::min(1.0f, kRoundTime / std::max(T, 0.01f));
    V f = fwdOf(k.q);
    aside = norm(aside - f * dot(aside, f), V{});
    k.w = k.w + cross(f, aside) * (kRoundSpin * share);
    k.v = k.v + aside * (kRoundSpeed * share);
    StayInReach(k);
  }
  void StayInReach(Key& k) const {
    V arm = k.p - fwdOf(k.q) * cfg.gripBack - shoulder;
    V outward = norm(arm, BodyFwd());
    float room = std::max(0.0f, 0.92f * Arm() - len(arm)) / 0.08f, v = dot(k.v, outward);
    if (v > room) k.v = k.v - outward * (v - room);
  }

  void PushWind(Stroke const& st, SaberNoteOutcome oc, Key W) {
    Key const L = keys.back();
    float direct = len(qlog(qmul(W.q, qinv(L.q))));
    float viaFront = len(qlog(qmul(st.qC, qinv(L.q)))) + len(qlog(qmul(W.q, qinv(st.qC))));
    float past = -dot(qlog(qmul(st.qC, qinv(L.q))), st.A);
    if (past > 10 * DEG && viaFront > direct + 25 * DEG && direct > 60 * DEG && W.t - L.t > 3 * kMinSeg) {
      float f = clampf(len(qlog(qmul(st.qC, qinv(L.q)))) / std::max(viaFront, 1e-3f), 0.3f, 0.7f);
      Key M = MakeKey(L.t + (W.t - L.t) * f, lerp(KeyPos(L), W.p, f), st.qC, Role::Pass, L.body);
      Constrain(M.p, M.q);
      keys.push_back(M);
    }
    KeepTurning(W, st, -1, W.t - keys.back().t);
    W.nextId = st.id, W.nextNoteTime = st.noteTime, W.nextTc = st.tc, W.nextAhead = st.ahead, W.nextOc = (uint8_t)oc;
    keys.push_back(W);
  }

  void Commit(float t) {
    auto it = std::upper_bound(keys.begin(), keys.end(), t, [](float tt, Key const& k) { return tt < k.t; });
    size_t i = it - keys.begin();
    size_t j = i;
    if (i < keys.size()) {
      while (j < keys.size() && (keys[j].role == Role::Wind || keys[j].role == Role::Cut)) j++;
      if (j >= keys.size()) j = keys.size() - 1;
      if (keys[j].role == Role::Follow) {
        size_t n = j + 1;
        while (n < keys.size() && keys[n].role == Role::Pass) n++;
        if (n < keys.size() && keys[n].role == Role::Wind) j = n;
      }
      if (keys[j].role == Role::ReadyLeave && j == i) j--;
      committed = std::max(committed, j + 1);
    } else {
      committed = keys.size();
    }
    for (size_t k = 0; k < committed; k++)
      if (keys[k].role == Role::Cut) committedNoteTime = std::max(committedNoteTime, keys[k].noteTime);
    if (i >= 3) {
      size_t drop = i - 2;
      for (size_t k = 0; k < drop; k++)
        if (keys[k].role == Role::Cut)
          lastCutDirX = keys[k].dirX, lastCutDirY = keys[k].dirY, lastCutT = keys[k].t, lastCutH = keys[k].p;
      keys.erase(keys.begin(), keys.begin() + drop);
      committed -= drop;
    }
  }

  void AnchorNow(float t) {
    V const planning = shoulder;
    shoulder = bodyNow;
    Key k = keys.back();
    Eval(t, k.p, k.q);
    k.t = t, k.v = V{}, k.w = V{}, k.shoulder = shoulder;
    shoulder = planning;
    if (k.role == Role::ReadyLeave || k.role == Role::Pass) k.role = Role::Ready;
    keys.push_back(k);
    committed = keys.size();
  }

  void Rebuild(float t) {
    nowT = t;
    bodyNow = shoulder;
    keys.resize(committed);
    float t0 = std::max(committedNoteTime + 1e-4f, t - 0.5f);
    float t1 = t + cfg.horizon;
    if (finishing) {
      float wound = finishTime;
      for (size_t k = 0; k < committed; k++)
        if ((keys[k].role == Role::Turn || keys[k].role == Role::Wind) && keys[k].nextId)
          wound = std::max(wound, keys[k].nextNoteTime);
      t1 = std::min(t1, wound + 1e-4f);
    }
    farNotes.clear();
    for (auto const& n : notes)
      if (n.outcome == SaberNoteOutcome::Unreachable) farNotes.push_back(n.noteTime);
    notes.erase(std::remove_if(notes.begin(), notes.end(),
                               [&](SaberNotePlan const& n) { return n.noteTime >= t0 || n.noteTime < t - 4.0f; }),
                notes.end());
    shift = V{};
    buf.clear();
    if (t1 > t0) Src().Notes(t0, t1, color, buf);
    if (keys.back().t < t && keys.back().role != Role::Ready) AnchorNow(t);
    otherTime.clear(), otherPos.clear();
    if (cfg.avoidOtherColour && t1 > t0) {
      Src().Notes(t0 - 0.3f, t1 + 0.6f, 1 - color, otherBuf);
      for (auto const& n : otherBuf) {
        otherTime.push_back(n.time);
        otherPos.push_back(ToWorld(fromU(Src().CutPosition(n))));
      }
    }
    if (t1 > t0) {
      Src().Bombs(t - kDodgeTime, t + 0.8f, otherBuf);
      std::vector<Dodge> next;
      next.reserve(otherBuf.size());
      size_t from = 0;
      for (auto const& n : otherBuf) {
        Dodge d;
        while (from < dodges.size() && dodges[from].t < n.time - 1e-3f) from++;
        for (size_t k = from; k < dodges.size() && dodges[k].t < n.time + 1e-3f; k++)
          if (dodges[k].line == n.lineIndex && dodges[k].layer == n.lineLayer) d = dodges[k];
        d.t = n.time, d.line = n.lineIndex, d.layer = n.lineLayer;
        d.at = ToWorld(fromU(Src().CutPosition(n)));
        next.push_back(d);
      }
      dodges = std::move(next);
    }

    float lastDirX = lastCutDirX, lastDirY = lastCutDirY, lastCutT = this->lastCutT;
    V lastH = lastCutH;
    for (auto const& k : keys)
      if (k.role == Role::Cut) lastDirX = k.dirX, lastDirY = k.dirY, lastCutT = k.t, lastH = k.p;

    V const here = shoulder, middleHere = middle, meetHere = meetPoint;
    auto standAt = [&](float at) {
      V w = WalkBy(at - t);
      shoulder = here + w, middle = middleHere + w, meetPoint = meetHere + w;
    };
    float strokeAt = t;
    auto from = [&](float at, auto&& make) {
      if (walkSpeed > 0) standAt(at);
      make();
      if (walkSpeed > 0) standAt(strokeAt);
    };
    bool prevMod = false;
    Stroke prev;
    for (size_t gi = 0; gi < buf.size();) {
      size_t ge = gi + GroupSize(&buf[gi], buf.size() - gi);
      Song::NoteInfo const* g = &buf[gi];
      int count = (int)(ge - gi);
      gi = ge;
      nextGap = ge < buf.size() ? buf[ge].time - g[count - 1].time : 9;
      strokeAt = g[0].time;
      if (walkSpeed > 0) standAt(strokeAt);

      Stroke st;
      SaberNoteOutcome oc;
      float reach = 0;
      V hintH = lastH;
      float hintT = lastCutT;
      Key const& K = keys.back();
      Key const* fixed = nullptr;
      if ((K.role == Role::Turn || K.role == Role::Wind) && K.nextId == NoteId(g[0]) && committed == keys.size())
        hintH = K.p, hintT = K.t, fixed = &K;
      if (!MakeStroke(g, count, lastDirX, lastDirY, lastCutT, hintH, hintT, fixed, st, oc, reach)) {
        for (int i = 0; i < count; i++) Record(g[i], g[i].time, g[i].time, SaberNoteOutcome::Unreachable, ToWorld(fromU(Src().CutPosition(g[i]))), reach);
        continue;
      }
      auto skip = [&]() {
        bool wasFar = st.tc < t + 0.3f && std::any_of(farNotes.begin(), farNotes.end(), [&](float n) { return std::fabs(n - g[0].time) < 1e-4f; });
        if (wasFar) noteShift = V{};
        for (int i = 0; i < count; i++) Record(g[i], st.aim, st.tc, wasFar ? SaberNoteOutcome::Unreachable : SaberNoteOutcome::TooClose, st.N, reach);
      };

      Key& L = keys.back();
      if (prevMod) {
        float dT = st.tc - prev.tc;
        if (len(prev.H - st.H) > kHandSpeed * dT) {
          skip();
          continue;
        }
        bool sameWay = dot(prev.u, st.u) > 0.4f;
        float needMerge = prev.Tpost + st.Tpre;
        float handGap = len(prev.H - st.H);
        bool towardNext = dot(norm(st.H - prev.H, V{}), prev.u) > 0.5f;
        bool merge = !sameWay && handGap < 0.75f * kHandSpeed * dT && dT < (towardNext ? 2.4f : 1.6f) * needMerge;
        float followAhead = merge ? 1 : smooth01((dT - 0.3f) / 0.3f);
        float TpostN, TpreN, angK;
        if (merge) {
          float k = dT / needMerge;
          float lazy = st.stack ? 1.0f : (towardNext ? 1.6f : 1.15f);
          TpreN = std::min(k, lazy) * st.Tpre;
          if (st.stack) TpreN = std::max(TpreN, std::min(st.Tpre, kStackShare * dT));
          TpostN = dT - TpreN;
          angK = std::min(1.0f, std::pow(st.stack ? TpreN / st.Tpre : k, kSqueeze));
        } else {
          V pf, pw;
          Q qf, qw;
          from(prev.tc, [&] { StrokePose(prev, +1, prev.thPost, prev.hPost, pf, qf, followAhead); });
          StrokePose(st, -1, st.thPre, st.hPre, pw, qw);
          float Tm = Tmove(pf, qf, pw, qw);
          float need = prev.Tpost + Tm + st.Tpre;
          if (dT >= need) {
            TpostN = prev.Tpost, TpreN = st.Tpre, angK = 1;
          } else {
            float TmMin = std::max({0.08f, kM * std::min(handGap, len(pf - pw)) / kHandSpeed,
                                    kM * 0.5f * angleBetween(fwdOf(qf), fwdOf(qw)) / kOmegaMove});
            float TmN = std::max(TmMin, dT * std::min(Tm / need, 0.35f));
            float rest = std::max(0.0f, dT - TmN);
            TpostN = rest * prev.Tpost / needMerge;
            TpreN = rest * st.Tpre / needMerge;
            if (st.stack) TpreN = std::max(TpreN, std::min(st.Tpre, kStackShare * rest)), TpostN = rest - TpreN;
            angK = std::min(1.0f, std::pow(TpreN / st.Tpre, kSqueeze));
          }
        }
        if (dT <= 0 || TpreN < (merge ? kTpreMinFlick : kTpreMinReset)) {
          skip();
          continue;
        }
        Key F;
        from(prev.tc, [&] { RefollowKey(prev, TpostN, F, followAhead); });
        V pW;
        Q qW;
        StrokePose(st, -1, WindAngle(st, angK, TpreN), st.hPre * HandShare(st, TpreN), pW, qW, -1, TpreN);
        for (int i = 0; i < 4 && !merge; i++) {
          float turn = kM * angleBetween(fwdOf(F.q), fwdOf(qW)) / std::max(dT - TpostN - TpreN, 0.02f);
          if (turn <= kOmegaMax) break;
          angK *= std::max(0.5f, 0.97f * kOmegaMax / turn);
          StrokePose(st, -1, WindAngle(st, angK, TpreN), st.hPre * HandShare(st, TpreN), pW, qW, -1, TpreN);
        }
        if (merge) {
          Key M;
          from(F.t, [&] {
            float toNext = lerpf(kTurnToNext, Knob("FLOWTURN", 0.85f), st.flowAmt);
            M = MakeKey(F.t, lerp(F.p, pW, toNext), qslerp(F.q, qW, toNext), Role::Turn, 0.5f);
            Constrain(M.p, M.q);
            V go = st.H - prev.H;
            go = go - prev.u * dot(go, prev.u);
            M.v = go * (0.8f / std::max(dT, 0.1f)) + (BodyRight() * side * prev.loop - BodyFwd() * (2 - prev.loop)) * 0.56f;
            float longer = std::max(M.t - prev.tc, st.tc - M.t);
            if (len(go) > 0.15f) GoAside(M, norm(go), prev.round, longer);
            else KeepTurning(M, prev, 1, longer);
            if (float v = len(M.v); v > 1.5f) M.v = M.v * (1.5f / v);
            StayInReach(M);
          });
          M.nextId = st.id, M.nextNoteTime = st.noteTime, M.nextTc = st.tc, M.nextAhead = st.ahead, M.nextOc = (uint8_t)oc;
          if (st.tc - M.t < kMinSeg) {
            skip();
            continue;
          }
          L = M;
        } else {
          float tW = st.tc - TpreN;
          if (tW - F.t < kMinSeg) {
            skip();
            continue;
          }
          from(prev.tc, [&] { KeepTurning(F, prev, 1, tW - F.t); });
          L = F;
          MaybeRest(st, tW, pW, qW);
          PushWind(st, oc, MakeKey(tW, pW, qW, Role::Wind, 0.5f));
        }
      } else if ((L.role == Role::Turn || L.role == Role::Wind) && L.nextId != 0 && L.nextId != st.id &&
                 st.noteTime < L.nextNoteTime) {
        skip();
        continue;
      } else if ((L.role == Role::Turn || L.role == Role::Wind) && L.nextId == st.id) {
        if (st.tc - L.t < kMinSeg) {
          skip();
          continue;
        }
      } else {
        V pW;
        Q qW;
        StrokePose(st, -1, st.thPre, st.hPre, pW, qW);
        bool resting = keys.back().role == Role::Ready && keys.back().t < t;
        if (resting && st.tc < t + 0.15f) {
          skip();
          continue;
        }
        if (resting && st.tc - st.Tpre - Tmove(KeyPos(keys.back()), keys.back().q, pW, qW) < t + kLeaveLead + 0.05f) {
          AnchorNow(t);
          resting = false;
        }
        Key const L = keys.back();
        float dT = st.tc - L.t;
        float Tm = Tmove(KeyPos(L), L.q, pW, qW);
        float need = Tm + st.Tpre;
        float TpreN = st.Tpre;
        if (dT < need) {
          TpreN = dT * (1 - std::min(Tm / need, 0.45f));
          for (int it = 0; it < 2; it++) {
            float k = std::pow(std::max(TpreN, 0.01f) / st.Tpre, kSqueeze);
            StrokePose(st, -1, st.thPre * k, st.hPre * HandShare(st, TpreN), pW, qW, -1, TpreN);
            float TmMin = std::max({0.08f, kM * len(KeyPos(L) - pW) / kHandSpeed,
                                    kM * angleBetween(fwdOf(L.q), fwdOf(qW)) / kOmegaMove});
            TpreN = std::min(dT * (1 - std::min(Tm / need, 0.45f)), dT - TmMin);
          }
        }
        if (dT <= 0 || TpreN < kTpreMinReset) {
          skip();
          continue;
        }
        if (TpreN < st.Tpre) {
          float k = std::pow(TpreN / st.Tpre, kSqueeze);
          StrokePose(st, -1, WindAngle(st, k, TpreN), st.hPre * HandShare(st, TpreN), pW, qW, -1, TpreN);
        }
        float tW = st.tc - TpreN;
        if (tW - L.t < kMinSeg) {
          skip();
          continue;
        }
        MaybeRest(st, tW, pW, qW, resting);
        PushWind(st, oc, MakeKey(tW, pW, qW, Role::Wind, 0.5f));
      }

      PushCutAndFollow(st);
      for (int i = 0; i < count; i++)
        Record(g[i], st.aim, st.tc, i == 0 ? oc : SaberNoteOutcome::Grouped, st.N, reach);
      prev = st;
      prevMod = true;
      lastDirX = st.dirX, lastDirY = st.dirY, lastCutT = st.tc, lastH = st.H;
    }

    V pr;
    Q qr;
    if (walkSpeed > 0) standAt(t);
    ReadyPose(pr, qr);
    if (!finishing) {
      Src().Notes(std::max(t1, committedNoteTime + 1e-4f), t1 + 5, color, buf);
      size_t n = 0;
      if (!buf.empty()) n = GroupSize(&buf[0], buf.size());
      Stroke st;
      SaberNoteOutcome oc;
      float reach;
      V const s0 = shift, s1 = noteShift;
      if (n > 0 && MakeStroke(&buf[0], (int)n, lastDirX, lastDirY, lastCutT, lastH, lastCutT, nullptr, st, oc, reach)) HoldPose(st, pr, qr);
      shift = s0, noteShift = s1;
      if (n > 0 && keys.back().role == Role::Ready && keys.back().t < t && !RestsAt(pr, qr)) AnchorNow(t), keys.back().role = Role::Start;
    }
    Key const L = keys.back();
    if (L.role != Role::Ready) {
      float T = L.role == Role::ReadyLeave ? 0.3f : Tmove(L.p, L.q, pr, qr);
      keys.push_back(MakeKey(L.t + T, pr, qr, Role::Ready, 1));
    }
    PlanDodges(t);
  }
};

SaberPlayer::SaberPlayer() : impl(std::make_unique<Impl>()) {}
SaberPlayer::~SaberPlayer() = default;
SaberPlayer::SaberPlayer(SaberPlayer&&) noexcept = default;
SaberPlayer& SaberPlayer::operator=(SaberPlayer&&) noexcept = default;

void SaberPlayer::Begin(int color, SaberPlayConfig const& cfg, PlayerSpace player, float songTime, SaberPose current) {
  if (!impl) impl = std::make_unique<Impl>();
  SaberNoteSource* src = impl->source;
  *impl = Impl();
  Impl& m = *impl;
  m.source = src;
  m.cfg = cfg;
  m.color = color == 0 ? 0 : 1;
  m.side = cfg.hand != 0 ? (cfg.hand > 0 ? 1.0f : -1.0f) : (m.color == 0 ? -1.0f : 1.0f);
  m.pOrigin = fromU(player.origin);
  m.pRot = fromU(player.rotation);
  m.restP = fromU(current.position);
  m.restQ = fromU(current.rotation);
  m.facing = m.pRot;
  m.beginT = songTime;
  Key k;
  k.t = songTime, k.p = m.restP, k.q = m.restQ, k.role = Role::Start;
  m.keys.push_back(k);
  m.committed = 1;
  m.active = true;
}

void SaberPlayer::End() {
  if (!impl->active) return;
  V p = impl->shownP;
  Q q = impl->shownQ;
  if (!impl->haveShown) impl->Eval(impl->lastPlanT, p, q);
  impl->restP = p, impl->restQ = q;
  impl->keys.clear();
  impl->active = false;
}
bool SaberPlayer::Active() const { return impl->active; }

void SaberPlayer::SetBodyMiddle(UnityEngine::Vector3 betweenShoulders) {
  impl->middle = fromU(betweenShoulders);
  impl->haveMiddle = true;
}

void SaberPlayer::SetWalk(UnityEngine::Vector3 left, float speed) {
  impl->walkTo = fromU(left);
  impl->walkSpeed = len(impl->walkTo) > 0.02f ? speed : 0;
}

void SaberPlayer::SetMeetPoint(UnityEngine::Vector3 world) {
  impl->meetPoint = fromU(world);
  impl->haveMeet = true;
}

void SaberPlayer::Plan(float songTime, UnityEngine::Vector3 shoulder, UnityEngine::Quaternion facing) {
  Impl& m = *impl;
  if (!m.active) return;
  m.shoulder = fromU(shoulder);
  m.facing = fromU(facing);
  if (!m.haveShoulder) {
    m.haveShoulder = true;
    for (auto& k : m.keys) k.shoulder = m.shoulder;
  }
  if (songTime < m.keys.front().t - 0.25f) {
    V p = m.shownP;
    Q q = m.shownQ;
    if (!m.haveShown) m.Eval(m.keys.front().t, p, q);
    m.keys.clear();
    Key k = m.MakeKey(songTime, p, q, Role::Start, 0);
    m.keys.push_back(k);
    m.committed = 1;
    m.committedNoteTime = -1e9f;
    m.lastCutT = -1e9f;
    m.shownT = songTime;
    m.notes.clear();
    m.dodges.clear();
    m.dirty = true;
  }
  bool moved = len(m.shoulder - m.lastPlanShoulder) > (m.walkSpeed > 0 ? 0.12f : 0.04f);
  bool onTime = songTime >= m.lastPlanT && songTime < m.lastPlanT + kReplanEvery;
  if (!m.dirty && !moved && onTime) return;
  m.lastPlanT = songTime;
  m.lastPlanShoulder = m.shoulder;
  m.dirty = false;
  m.Commit(songTime);
  m.Rebuild(songTime);
}

void SaberPlayer::Finish(float songTime) {
  impl->finishing = true;
  impl->finishTime = songTime;
  impl->dirty = true;
}

bool SaberPlayer::AtRest(float t) const {
  Impl const& m = *impl;
  if (!m.active) return true;
  return m.finishing && !m.keys.empty() && m.keys.back().role == Role::Ready && t >= m.keys.back().t;
}

void SaberPlayer::Impl::Final(float t, V& p, Q& q) const {
  Eval(t, p, q);
  if (!haveShoulder || !active) return;
  if (!dodges.empty()) p = p + DodgeAt(t, dodges.size()) * CutFree(t);
  float ramp = clampf((t - beginT) / 0.4f, 0, 1);
  p = p + BodyFwd() * (0.5f * OutOfBody(p - fwdOf(q) * cfg.gripBack) * ramp);
  V palm = p - fwdOf(q) * cfg.gripBack;
  V d = palm - shoulder;
  float r = len(d);
  if (r > Arm()) p = p - d * ((1 - Arm() / r) * ramp);
  ClearHead(p, q);
}

SaberPose SaberPlayer::SaberAt(float t) const {
  V p;
  Q q;
  impl->Final(t, p, q);
  if (!impl->haveShown || t >= impl->shownT - 0.25f)
    impl->haveShown = true, impl->shownP = p, impl->shownQ = q, impl->shownT = t;
  return {toU(p), toU(q)};
}

SaberPose SaberPlayer::PoseAt(float t) const {
  V p;
  Q q;
  impl->Final(t, p, q);
  return {toU(p), toU(q)};
}

UnityEngine::Vector3 SaberPlayer::HandTarget(float t) const {
  V p;
  Q q;
  impl->Final(t, p, q);
  return toU(p - fwdOf(q) * impl->cfg.gripBack);
}

bool SaberPlayer::Busy(float t) const {
  auto const& keys = impl->keys;
  if (keys.size() < 2) return false;
  auto it = std::upper_bound(keys.begin(), keys.end(), t, [](float tt, Key const& k) { return tt < k.t; });
  if (it == keys.begin() || it == keys.end()) return false;
  Key const& k1 = *it;
  Key const& k0 = *(it - 1);
  if (k0.role == Role::Cut || k1.role == Role::Cut) return true;
  if ((k1.role == Role::Wind || k1.role == Role::Turn) && k1.t - t < 0.06f) return true;
  return false;
}

float SaberPlayer::NextNoteIn(float t) const {
  float best = 1e6f;
  for (auto const& n : impl->notes)
    if (n.noteTime > t) best = std::min(best, n.noteTime - t);
  return best;
}

UnityEngine::Vector3 SaberPlayer::SuggestedShoulderShift() const { return toU(impl->shift); }
std::vector<SaberNotePlan> const& SaberPlayer::Notes() const { return impl->notes; }

void SaberPlayer::SetSkill(float skill) {
  impl->cfg.skill = skill;
  impl->dirty = true;
}
void SaberPlayer::SetSwing(float swing) {
  impl->cfg.swing = swing;
  impl->dirty = true;
}
void SaberPlayer::SetPlayerSpace(PlayerSpace player) {
  impl->pOrigin = fromU(player.origin);
  impl->pRot = fromU(player.rotation);
  impl->dirty = true;
}
void SaberPlayer::SetNoteSource(SaberNoteSource* source) {
  impl->source = source;
  impl->dirty = true;
}
}
