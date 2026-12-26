#include "Npc/Pat.hpp"

#include "Core/Context.hpp"

#include <algorithm>
#include <cmath>

#include "UnityEngine/Bounds.hpp"
#include "UnityEngine/Renderer.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/Transform.hpp"
#include "Npc/HeadShape.hpp"
#include "Npc/PlayerHands.hpp"
#include "logging.hpp"

namespace PalSaber {
using namespace M;

void PatDetector::CalibrateHeadTop(UnityEngine::GameObject* model, UnityEngine::Transform* head) {
  headTopUp = 0.22f;
  if (!model || !head) return;
  float top = -1e9f;
  for (auto r : model->GetComponentsInChildren<UnityEngine::Renderer*>(false))
    if (r && r->get_enabled()) top = std::max(top, r->get_bounds().get_max().y);
  float up = top - head->get_position().y;
  if (top > -1e8f) headTopUp = std::clamp(up, 0.15f, 0.35f);
}

float PatDetector::HeadDistance(V3 p, V3 headPivot) const {
  float y = std::clamp(p.y, headPivot.y + 0.14f, headPivot.y + std::max(0.15f, headTopUp));
  return len(sub(p, v3(headPivot.x, y, headPivot.z)));
}

void PatDetector::SetHead(std::string const& model, bool hat) {
  auto shape = HeadShape::Of(model, hat);
  headGrid = shape.grid;
  headScaleAt = shape.scale;
  headHat = hat;
}

float PatDetector::HeadGap(V3 grip, V3 along, V3 headAt, Q headRot, float headScale) const {
  float best = 9;
  float size = headGrid ? std::clamp(headScale / headScaleAt, 0.2f, 5.0f) : 1;
  if (len(sub(grip, headAt)) > 0.7f * std::max(1.0f, size)) return best;
  Q back = inv(headRot);
  int const n = len(along) > 0.5f ? 5 : 1;
  for (int i = 0; i < n; i++) {
    float z = n == 1 ? 0 : HeadShape::kStickBack + (HeadShape::kStickFront - HeadShape::kStickBack) * i / (n - 1);
    V3 p = add(grip, mul(along, z));
    float d = headGrid ? HeadShape::Distance(headGrid, mul(rot(back, sub(p, headAt)), 1 / size)) * size : HeadShape::Estimate(rot(back, sub(p, headAt)), headTopUp, headHat);
    best = std::min(best, d);
  }
  return best - HeadShape::kStickRadius;
}

void PatDetector::Update(float dt) {
  for (auto& t : atHead) t = std::max(0.0f, t - dt);
  PlayerHands::Update();
  for (int h : {0, 1}) {
    if (int g = PlayerHands::Generation(h); g != generation[h]) {
      generation[h] = g;
      waves[h] = {};
      beckons[h] = {};
    }
  }
}

std::vector<std::pair<V3, int>> const& PatDetector::Grips() const {
  int frame = UnityEngine::Time::get_frameCount();
  if (frame == gripsFrame) return grips;
  gripsFrame = frame;
  grips.clear();
  for (int h : {0, 1})
    if (auto c = PlayerHands::Get(h))
      grips.push_back({c->get_transform()->TransformPoint(v3(0, -0.01f, -0.045f)), (int)c->get_node().value__});
  return grips;
}

constexpr float kPoseGrace = 0.3f;
constexpr float kCurlFlick = 6.0f, kCurlFlickBack = 4.5f;
constexpr float kCurlPull = 0.015f, kCurlPullBack = 0.011f;
constexpr float kCurlQuick = 45.0f, kCurlQuickPull = 0.10f;
constexpr float kCurlMoving = 35.0f, kCurlMovingPull = 0.08f;
constexpr float kCurlFloor = -45.0f, kCurlConfirm = 0.2f;
constexpr float kPalmAway = 0.3f;

float PatDetector::PalmTowards(Q controller, V3 hand, V3 herHead) {
  V3 toHer = sub(herHead, hand);
  if (len(toHer) < 0.05f) return 0;
  return -dot(rot(controller, v3(0, 1, 0)), norm(toHer));
}

bool PatDetector::Waved(V3 playerHead, V3 playerForward, V3 herHead, float dt) {
  int frame = UnityEngine::Time::get_frameCount();
  bool gap = dt <= 0 || frame != lastFrame + 1;
  lastFrame = frame;
  if (gap) {
    for (auto& w : waves) w.seen = false;
    for (auto& b : beckons) b.seen = false;
  }
  if (dt <= 0) return false;
  waveCooldown -= dt;
  V3 fwdNow = norm(flat(playerForward));
  if (len(fwdNow) < 0.5f) return false;
  waveFwd = norm(lerp(waveFwd, fwdNow, gap ? 1.0f : damp(2.5f, dt)));
  V3 fwd = waveFwd;
  V3 right = v3(fwd.z, 0, -fwd.x);
  V3 herTop = add(herHead, v3(0, headTopUp, 0));
  waveClock += dt;
  for (int i : {0, 1}) {
    auto controller = PlayerHands::Get(i);
    if (!controller) continue;
    auto& w = waves[i];
    auto reset = [&] {
      w.reversals = 0;
      w.lastDir = 0;
    };
    auto t = controller->get_transform();
    V3 p = t->get_position();
    V3 rel = sub(p, playerHead);
    float ahead = dot(rel, fwd), lateral = dot(rel, right);
    Q r = t->get_rotation();
    V3 cf = rot(r, v3(0, 0, 1));
    char const* why = nullptr;
    if (rel.y <= -0.27f || rel.y >= 0.4f) why = "hand too low / high";
    else if (ahead <= -0.1f || ahead >= 0.65f || std::abs(lateral) >= 0.75f) why = "hand too far away";
    else if (len(rel) <= 0.15f) why = "hand at the headset";
    else if (cf.y <= 0.5f) why = "controller not upright";
    bool atHer = atHead[i] > 0 || len(sub(p, herHead)) <= 0.45f || len(sub(p, herTop)) <= 0.45f;
    if (atHer) why = "hand at companion head";
    float v = w.seen ? (lateral - w.lastLateral) / std::max(dt, 1e-3f) : 0;
    w.lastLateral = lateral;
    w.seen = true;
    auto note = [&](char const* what) {
      if (waveClock - w.logAt < 1.0f) return;
      w.logAt = waveClock;
      V3 toHer = sub(herHead, p);
      toHer = len(toHer) > 0.05f ? norm(toHer) : fwd;
    };
    bool swinging = std::abs(v) >= 0.35f;
    w.poseBad = why ? w.poseBad + dt : 0;
    if (why && (atHer || w.lastDir == 0 || w.poseBad > kPoseGrace)) {
      if (swinging || w.reversals > 0) note(why);
      reset();
      continue;
    }
    w.sinceTurn += dt;
    if (w.lastDir != 0 && w.sinceTurn > 0.9f) {
      if (w.reversals > 0) note("stalled, no turn for 0.9 s");
      reset();
    }
    if (w.lastDir != 0 && (lateral - w.peak) * w.lastDir > 0) w.peak = lateral;
    if (w.reversals >= 2 && !why && std::abs(w.peak - w.turnAt) >= 0.05f) {
      w.logAt = -99;
      if (palmRule && PalmTowards(r, p, herHead) < -kPalmAway) {
        note("palm faces away from companion");
        reset();
        continue;
      }
      note(waveCooldown > 0 ? "repeated within 4 s, ignored" : "recognised");
      reset();
      if (waveCooldown > 0) continue;
      waveCooldown = 4;
      return true;
    }
    if (!swinging) continue;
    float dir = v > 0 ? 1.0f : -1.0f;
    if (w.lastDir == 0) {
      w.lastDir = dir;
      w.turnAt = w.peak = lateral;
      w.sinceTurn = 0;
      continue;
    }
    if (dir == w.lastDir) continue;
    if (std::abs(w.peak - w.turnAt) < 0.07f) {
      note("stroke under 7 cm");
      if (w.reversals == 0) {
        w.turnAt = w.peak;
        w.peak = lateral;
        w.lastDir = dir;
        w.sinceTurn = 0;
      }
      continue;
    }
    w.reversals++;
    w.turnAt = w.peak;
    w.peak = lateral;
    w.lastDir = dir;
    w.sinceTurn = 0;
  }
  return false;
}

bool PatDetector::Beckoned(V3 playerHead, V3 playerForward, V3 herHead, float dt) {
  if (dt <= 0) return false;
  beckonCooldown -= dt;
  beckonClock += dt;
  V3 fwd = norm(flat(playerForward));
  if (len(fwd) < 0.5f) return false;
  V3 right = v3(fwd.z, 0, -fwd.x);
  bool waving = waveCooldown > 0;
  for (auto& w : waves)
    if (w.reversals > 0) waving = true;
  bool recognised = false;
  for (int i : {0, 1}) {
    auto controller = PlayerHands::Get(i);
    if (!controller) continue;
    V3 p = controller->get_transform()->get_position();
    Q r = controller->get_transform()->get_rotation();
    float trigger = controller ? controller->get_triggerValue() : 0;
    auto& b = beckons[i];
    char const* hand = PlayerHands::Name(i);
    auto reset = [&] {
      b.curls = 0;
      b.curled = false;
      b.pending = 0;
    };
    V3 rel = sub(p, playerHead);
    float ahead = dot(rel, fwd), lateral = dot(rel, right);
    V3 cf = rot(r, v3(0, 0, 1));
    V3 toHer = flat(sub(herHead, p));
    toHer = len(toHer) > 0.05f ? norm(toHer) : fwd;
    float towards = dot(cf, toHer), flatLen = len(flat(cf));
    bool pointsAtHer = flatLen > 0.05f && towards > 0.3f * flatLen;
    float pitch = std::atan2(cf.y, towards >= 0 ? flatLen : -flatLen) * RAD;
    if (Context::Current() == GameContext::Menu && atHead[i] <= 0 && !waving) {
      ScoopGesture::Input si;
      V3 cfl = flat(cf);
      float cosOff = len(cfl) > 0.05f ? dot(norm(cfl), toHer) : -1;
      si.off = std::acos(std::clamp(cosOff, -1.0f, 1.0f)) * RAD;
      si.pitch = std::atan2(cf.y, dot(cf, toHer)) * RAD;
      si.ahead = ahead, si.height = p.y;
      si.near = len(flat(sub(herHead, p)));
      si.trigger = trigger > 0.3f;
      ScoopGesture::Miss near;
      auto k = scoops[i].Update(si, dt, &near);
      if (k == ScoopGesture::Kind::Beckon) scoopCome = true;
      if (scoops[i].TakeFlick()) scoopFlick = true;
      bool sideways = near.why && near.over > 0;
      if (near.why && !sideways && beckonClock - scoopLogAt[i] > 1.5f) {
        scoopLogAt[i] = beckonClock;
      }
      if (k == ScoopGesture::Kind::Beckon && beckonCooldown <= 0) {
        beckonCooldown = 5;
        auto const& n = scoops[i].Taken();
        recognised = true;
      } else if (k == ScoopGesture::Kind::Beckon) {
      } else if (k == ScoopGesture::Kind::Shoo && beckonCooldown <= 0) {
        auto const& n = scoops[i].Taken();
        scoopShoo = true;
      }
    }
    float aheadV = b.seen ? (ahead - b.lastAhead) / dt : 0, lateralV = b.seen ? (lateral - b.lastLateral) / dt : 0;
    float pitchV = b.seen ? (pitch - b.lastPitch) / dt : 0;
    if (!b.seen) {
      reset();
      b.restPitch = pitch;
      b.restAhead = ahead;
    }
    b.lastAhead = ahead;
    b.lastLateral = lateral;
    b.lastPitch = pitch;
    b.seen = true;
    b.window -= dt;
    b.triggerQuiet -= dt;
    float flick = pitch - b.restPitch, pull = b.restAhead - ahead;
    b.restPitch = pitch < b.restPitch ? pitch : b.restPitch + (pitch - b.restPitch) * damp(2.0f, dt);
    b.restAhead = ahead > b.restAhead ? ahead : b.restAhead + (ahead - b.restAhead) * damp(2.0f, dt);

    bool moving = pitchV > kCurlMoving || aheadV < -kCurlMovingPull;
    if (pitchV > kCurlQuick || aheadV < -kCurlQuickPull) b.fastAt = beckonClock;
    auto miss = [&](char const* why) {
      if (moving && beckonClock - b.logAt > 1.0f) {
        b.logAt = beckonClock;
      }
    };
    if (!(ahead > 0.1f && ahead < 0.9f)) { miss("hand not in front of player"); reset(); continue; }
    if (!(rel.y > -0.65f && rel.y < 0.15f)) { miss("hand too high / too low"); reset(); continue; }
    if (std::abs(lateral) >= 0.5f) { miss("hand too far to the side"); reset(); continue; }
    if (atHead[i] > 0 || len(sub(p, herHead)) <= 0.3f) { miss("hand at companion head (pat)"); reset(); continue; }
    if (!pointsAtHer && cf.y <= 0.3f) { miss("not pointing at companion or up"); reset(); continue; }
    if (trigger > 0.3f && towards < 0.7f * std::max(flatLen, 0.05f)) b.triggerQuiet = 0.5f;
    if (b.triggerQuiet > 0) { miss("menu trigger click"); reset(); continue; }
    if (waving) { miss("a wave is in progress"); reset(); continue; }
    if (std::abs(lateralV) > 0.35f && std::abs(lateralV) > std::abs(aheadV)) { miss("sideways swing"); reset(); continue; }
    if (b.curls > 0 && b.window <= 0) {
      reset();
    }
    if (b.curled && beckonClock - b.curlAt > 0.6f) b.curled = false;
    if (b.curled && pitch < kCurlFloor) b.curled = false;
    if (b.pending > 0 && pitch < kCurlFloor) {
      b.pending = 0;
    } else if (b.pending > 0 && beckonClock - b.pendingAt >= kCurlConfirm) {
      b.curls += b.pending, b.pending = 0;
    }
    bool low = pitch < kCurlFloor || b.restPitch < kCurlFloor;
    if (!b.curled) {
      bool quick = beckonClock - b.fastAt < 0.25f;
      if ((flick >= kCurlFlick || pull >= kCurlPull) && quick && !low) {
        b.curled = true;
        b.curlAt = beckonClock;
        b.curlFlick = flick;
        b.curlPull = pull;
        b.byFlick = flick >= kCurlFlick;
        b.byPull = pull >= kCurlPull;
        b.maxPitch = pitch;
        b.minAhead = ahead;
        if (b.curls + b.pending == 0) b.window = 2.2f;
      } else if ((flick >= kCurlFlick || pull >= kCurlPull) && low) {
        miss("pointing far down: double flick, not a curl");
      } else if (flick >= kCurlFlick || pull >= kCurlPull) {
        miss("curl too slow: a raise, not a flick");
      } else if (moving && (flick > 0.5f * kCurlFlick || pull > 0.5f * kCurlPull)) {
        miss(flick > 0.5f * kCurlFlick ? "curl too small: wrist flick < 6 deg" : "curl too small: pull < 1.5 cm");
      }
    } else {
      if (flick >= kCurlFlick && !b.byFlick) b.byFlick = true, b.maxPitch = pitch;
      if (pull >= kCurlPull && !b.byPull) b.byPull = true, b.minAhead = ahead;
      b.maxPitch = std::max(b.maxPitch, pitch);
      b.minAhead = std::min(b.minAhead, ahead);
      b.curlFlick = std::max(b.curlFlick, pitch - b.restPitch);
      if ((b.byFlick && b.maxPitch - pitch >= kCurlFlickBack) || (b.byPull && ahead - b.minAhead >= kCurlPullBack)) {
        b.curled = false;
        b.pending++, b.pendingAt = beckonClock;
        b.restPitch = pitch;
        b.restAhead = ahead;
      }
    }
    if (b.curls >= 2) {
      reset();
      if (beckonCooldown > 0) {
        continue;
      }
      beckonCooldown = 5;
      recognised = true;
      for (auto& sc : scoops) sc.Reset();
    }
  }
  return recognised;
}
}
