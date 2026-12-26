#include "Npc/Motion.hpp"

#include <cmath>
#include <utility>

#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
using namespace M;

namespace {
constexpr float kWalkSpeed = 0.85f;
constexpr float kTurnSpeed = 200.0f;
constexpr float kQuickTurn = 340.0f;
constexpr float kJogFrom = 1.3f;
constexpr float kJogLeast = 1.0f;
constexpr float kJogClip = 2.4f;
constexpr float kStepMost = 1.3f;
constexpr float kApproach = 0.38f;
constexpr float kSitDuration = 1.6f;
constexpr float kMinRadiusDefault = 1.0f;

float WrapDeg(float a) {
  while (a > 180) a -= 360;
  while (a < -180) a += 360;
  return a;
}
float AngleOf(V3 p) { return std::atan2(p.x, p.z) * RAD; }
float RadiusOf(V3 p) { return std::sqrt(p.x * p.x + p.z * p.z); }
bool SeatClip(std::string const& s) { return s.rfind("Sitting_", 0) == 0 || s.rfind("Nap_", 0) == 0 || s.rfind("Phone_Sit", 0) == 0; }
V3 FromPolar(float angleDeg, float radius) { return v3(std::sin(angleDeg * DEG) * radius, 0, std::cos(angleDeg * DEG) * radius); }
}

float Motion::Yaw() const { return root ? root->get_eulerAngles().y : 0; }
void Motion::Face(float yaw) {
  if (root) root->set_rotation(euler(0, yaw, 0));
}

void Motion::ClearPush() {
  pushAfterWalk = false;
  pushed = nullptr;
}

void Motion::ClearLie() {
  lying = standAfterLying = false;
  lieBlend = 0;
  if (body) body->SetLieBlend(0);
}

void Motion::PlaceStanding(Spot s) {
  if (!root) return;
  ClearPush();
  ClearLie();
  if (jog) EndJog();
  root->set_position(s.pos);
  Face(s.yaw);
  posture = Posture::Standing;
  phase = Phase::Still;
  stepLoop.clear(), afterStand.clear();
  lastMove = "placed standing";
  if (body) body->SetSeatBlend(0);
  Loop("Idle_Loop", 0);
}

Spot Motion::Free(Spot s, float need) const {
  auto r = around;
  r.keep = minRadius;
  s.pos = SeatSpace::Free(seats, s.pos, r, need);
  return s;
}

bool Motion::StandsInSeat() const {
  return root && phase == Phase::Still && posture == Posture::Standing && !seats.empty() &&
         SeatSpace::Clear(seats, root->get_position()) < SeatSpace::kTouch;
}

void Motion::StepOut(float speed) {
  if (!root || phase != Phase::Still || posture != Posture::Standing || seats.empty()) return;
  std::string on = loop;
  auto r = around;
  r.keep = minRadius;
  Spot to{SeatSpace::Free(seats, root->get_position(), r, SeatSpace::kStand, rot(root->get_rotation(), v3(0, 0, 1))), Yaw()};
  if (len(flat(sub(to.pos, root->get_position()))) < 0.02f) return;
  WalkStraight(to, speed);
  if (phase != Phase::Walking) return;
  route = {straightFrom, to.pos}, pathLen = std::max(0.05f, SeatSpace::Length(route));
  lastMove = "stepped out of a seat";
  stepLoop = on;
}

void Motion::LoopOwnerGone() {
  afterStand.clear();
  if (!stepLoop.empty()) stepLoop = "Idle_Loop";
}

void Motion::StopHere() {
  if (!root || phase == Phase::SittingDown || phase == Phase::StandingUp || posture != Posture::Standing || phase == Phase::Still) return;
  PlaceStanding({flat(root->get_position()), Yaw()});
  lastMove = "stopped on the way";
}

void Motion::PlaceSeated(Spot s) {
  if (!root) return;
  if (jog) EndJog();
  ClearPush();
  ClearLie();
  seat = s;
  root->set_position(s.pos);
  Face(s.yaw);
  posture = Posture::Seated;
  phase = Phase::Still;
  if (body) body->SetSeatBlend(1);
  Loop("Sitting_Idle_Loop", 0);
}

void Motion::Loop(char const* state, float fade) {
  if (lying) return;
  if (!stepLoop.empty() && (phase == Phase::Walking || phase == Phase::Turning)) return void(stepLoop = state);
  if (!SeatClip(state)) {
    if (phase == Phase::SittingDown) return;
    if (phase == Phase::StandingUp) return void(afterStand = state);
    if (posture == Posture::Seated) {
      if (std::strcmp(state, "Idle_Loop") != 0) ((void)0);
      state = "Sitting_Idle_Loop";
    }
  }
  bool same = fade > 0 && loop == state && onceLeft <= 0 && phase == Phase::Still;
  loop = state;
  onceLeft = 0;
  if (same) return;
  if (body) body->CrossFade(state, fade);
}

void Motion::Once(char const* state, float fade) {
  if (!body || lying || !body->HasState(state)) return;
  if (!SeatClip(state) && (posture == Posture::Seated || phase == Phase::SittingDown)) return ((void)0);
  body->CrossFade(state, fade);
  onceLeft = body->StateLength(state, 1.2f);
  onceState = state;
}

void Motion::StopOnce(char const* state) {
  if (!body || !state || onceLeft <= 0 || onceState != state) return;
  onceLeft = 0;
  body->CrossFade(loop.c_str(), 0.35f);
}

void Motion::StartWalk(Spot s, bool thenSit) {
  if (!root) return;
  lastMove = thenSit ? "walked to a seat" : pushAfterWalk ? "walked to push the chair" : "walked";
  stepLoop.clear();
  V3 from = root->get_position();
  float least = minRadius;
  if (!thenSit && !pushAfterWalk && !seats.empty()) {
    float need = len(flat(sub(s.pos, from))) < 0.15f ? SeatSpace::kTouch : SeatSpace::kStand;
    V3 end = RadiusOf(s.pos) < minRadius ? FromPolar(AngleOf(s.pos), minRadius) : s.pos;
    if (SeatSpace::Clear(seats, end) < need) s = Free({end, s.yaw}, need), least = std::min(least, RadiusOf(s.pos));
  }
  target = s;
  sitAfterWalk = thenSit;
  fromAngle = AngleOf(from);
  float diff = WrapDeg(AngleOf(s.pos) - fromAngle);
  float a0 = WrapDeg(fromAngle), a1 = WrapDeg(AngleOf(s.pos));
  bool crossesFront = (a0 < 0) != (a1 < 0) && std::abs(a0) + std::abs(a1) < 180;
  if (crossesFront && !passFront) diff = diff > 0 ? diff - 360 : diff + 360;
  else if (crossesFront) ((void)0);
  toAngle = fromAngle + diff;
  fromRadius = RadiusOf(from);
  toRadius = std::max(least, RadiusOf(s.pos));
  float mid = (fromRadius + toRadius) * 0.5f;
  pathLen = std::max(0.05f, std::hypot(std::abs(toAngle - fromAngle) * DEG * mid, toRadius - fromRadius));
  travelled = 0;
  if (jog) EndJog();
  straight = sideways = false;
  walkSpeed = kWalkSpeed;
  GoRound(FromPolar(toAngle, toRadius));
  phase = Phase::Walking;
  Loop(HasAnim("Walk_Loop") ? "Walk_Loop" : "Idle_Loop", 0.3f);
}

void Motion::GoRound(V3 goal) {
  route.clear();
  if (seats.empty()) return;
  V3 from = root->get_position();
  std::vector<V3> way;
  int n = straight ? 1 : std::clamp((int)(pathLen / 0.1f), 1, 100);
  way.push_back(from);
  for (int i = 1; i <= n; i++) {
    float t = (float)i / n;
    way.push_back(straight ? goal : FromPolar(fromAngle + (toAngle - fromAngle) * t, fromRadius + (toRadius - fromRadius) * t));
  }
  if (!SeatSpace::Blocked(seats, way)) return;
  auto r = around;
  r.keep = std::max(minRadius, 0.6f * std::min(RadiusOf(from), RadiusOf(goal)));
  route = SeatSpace::Route(seats, from, goal, r);
  if (route.empty() && r.keep > minRadius) r.keep = minRadius, route = SeatSpace::Route(seats, from, goal, r);
  if (route.empty() && r.lane > 0) r.lane = 0, route = SeatSpace::Route(seats, from, goal, r);
  if (route.empty()) return WARN("Motion: no path around the seats ({:.2f}, {:.2f}) -> ({:.2f}, {:.2f}): direct path used", from.x, from.z, goal.x, goal.z);
  float was = pathLen;
  pathLen = std::max(0.05f, SeatSpace::Length(route));
}

void Motion::WalkStraight(Spot s, float speed) {
  if (!root || phase == Phase::SittingDown || phase == Phase::StandingUp || phase == Phase::Pushing) return;
  if (posture == Posture::Seated) {
    StandUp();
    return;
  }
  lastMove = "walked straight";
  stepLoop.clear();
  if (SeatSpace::Clear(seats, s.pos) < (len(flat(sub(s.pos, root->get_position()))) < 0.15f ? SeatSpace::kTouch : SeatSpace::kStand)) s = Free(s);
  target = s;
  sitAfterWalk = false;
  pushAfterWalk = false;
  pushed = nullptr;
  if (jog) EndJog();
  straight = true, sideways = false;
  straightFrom = root->get_position();
  pathLen = std::max(0.05f, len(flat(sub(s.pos, straightFrom))));
  travelled = 0;
  walkSpeed = speed > 0.05f ? speed : kWalkSpeed;
  GoRound(s.pos);
  phase = Phase::Walking;
  Loop(HasAnim("Walk_Loop") ? "Walk_Loop" : "Idle_Loop", 0.3f);
}

void Motion::WalkTo(Spot s) {
  if (phase == Phase::SittingDown || phase == Phase::StandingUp || phase == Phase::Pushing) return;
  ClearPush();
  if (posture == Posture::Seated) {
    StandUp();
    return;
  }
  StartWalk(s, false);
}

void Motion::StepTo(Spot s, float speed) {
  WalkTo(s);
  if (phase != Phase::Walking || sitAfterWalk) return;
  walkSpeed = speed;
  char const* run = body ? body->RunState() : "Jog_Fwd_Loop";
  jog = speed >= kJogFrom && pathLen > kJogLeast && HasAnim(run);
  sideways = !jog && std::abs(toAngle - fromAngle) < 100;
  if (jog) {
    Loop(run, 0.15f);
  } else if (sideways) {
    walkSpeed = std::min(speed, kStepMost);
    Loop("Idle_Loop", 0.25f);
  }
}

void Motion::EndJog() {
  jog = false;
  if (body) body->SetSpeed(1), body->SetRun(false, 0);
}

V3 Motion::StepLeft(float& speed) const {
  speed = jog ? curSpeed : walkSpeed;
  if (phase != Phase::Walking || (!sideways && !jog) || !root) return v3(0, 0, 0);
  return flat(sub(FromPolar(toAngle, toRadius), root->get_position()));
}

bool Motion::Dashing() const {
  return phase == Phase::Walking && !jog && !sideways && (!straight || !stepLoop.empty()) && walkSpeed >= kJogFrom && pathLen <= kJogLeast;
}

void Motion::WalkToSeat(Spot s) {
  if (phase == Phase::SittingDown || phase == Phase::StandingUp) return;
  if (lying) return SitUp();
  if (posture == Posture::Seated && phase == Phase::Still) return;
  ClearPush();
  seat = s;
  Spot approach{add(s.pos, rot(euler(0, s.yaw, 0), v3(0, 0, kApproach))), s.yaw};
  StartWalk(approach, true);
}

void Motion::StandUp() {
  if (!root || posture != Posture::Seated || phase == Phase::StandingUp) return;
  if (lying) return SitUp(true);
  onceLeft = 0;
  afterStand.clear();
  lastMove = "got up";
  phase = Phase::StandingUp;
  phaseTime = 0;
  standFrom = root->get_position();
  standTo = add(standFrom, rot(root->get_rotation(), v3(0, 0, kApproach)));
  if (HasAnim("Sitting_Exit")) {
    body->CrossFade("Sitting_Exit", 0.2f);
    phaseLength = body->StateLength("Sitting_Exit", kSitDuration);
  } else {
    phaseLength = 0.8f;
  }
}

namespace {
float UpTime(float t) {
  constexpr float kDown[] = {0, 0.9f, 1.9f, 2.6f, 3.4f}, kUp[] = {3.0f, 2.1f, 1.3f, 0.7f, 0};
  for (int i = 1; i < 5; i++)
    if (t < kDown[i]) return kUp[i - 1] + (kUp[i] - kUp[i - 1]) * (t - kDown[i - 1]) / (kDown[i] - kDown[i - 1]);
  return 0;
}
}

void Motion::LieDown() {
  if (!root || !body || lying || posture != Posture::Seated || phase != Phase::Still || !HasAnim("Nap_Down") ||
      !HasAnim("Nap_Loop") || !HasAnim("Nap_Up"))
    return;
  onceLeft = 0;
  lying = true;
  standAfterLying = false;
  phase = Phase::LyingDown;
  phaseTime = 0;
  phaseLength = body->StateLength("Nap_Down", 3.4f);
  body->CrossFade("Nap_Down", 0.3f);
}

void Motion::SitUp(bool thenStand) {
  if (!lying || !body) return;
  standAfterLying = standAfterLying || thenStand;
  if (phase == Phase::SittingUp) return;
  phaseTime = phase == Phase::LyingDown ? UpTime(phaseTime) : 0;
  phase = Phase::SittingUp;
  phaseLength = body->StateLength("Nap_Up", 3.0f);
  body->CrossFade("Nap_Up", 0.3f, phaseTime);
}

namespace {
constexpr float kPushSpeed = 0.45f;
constexpr float kBehindSeat = 0.55f;
}

void Motion::PushSeat(UnityEngine::Transform* prop, Spot from, Spot to, bool sitAfter) {
  if (posture == Posture::Seated) {
    StandUp();
    return;
  }
  if (phase == Phase::SittingDown) return;
  pushed = prop;
  pushSits = sitAfter;
  pushFrom = from;
  pushTo = to;
  V3 travel = sub(to.pos, from.pos);
  float yaw = std::atan2(travel.x, travel.z) * RAD;
  Spot behind{sub(from.pos, mul(norm(flat(travel)), kBehindSeat)), yaw};
  pushAfterWalk = true;
  StartWalk(behind, false);
}

void Motion::Hold() {
  if (jog) EndJog();
  ClearLie();
  pushed = nullptr;
  pushAfterWalk = false;
  phase = Phase::Still;
  posture = Posture::Standing;
  lastMove = "led by the hand";
  if (body) body->SetSeatBlend(0);
}

void Motion::Update(float dt) {
  if (!root) return;
  if (paced && (phase != Phase::Walking || jog || sideways)) {
    paced = false;
    if (body) body->SetSpeed(1);
  }
  if (onceLeft > 0) {
    onceLeft -= dt;
    if (onceLeft <= 0 && body) body->CrossFade(loop.c_str(), 0.3f);
  }
  if (float want = lying && phase != Phase::SittingUp ? 1.0f : 0.0f; lieBlend != want) {
    lieBlend += std::clamp(want - lieBlend, -dt / 2, dt / 2);
    if (body) body->SetLieBlend(smoothstep(lieBlend));
  }
  switch (phase) {
    case Phase::Still:
      break;

    case Phase::Walking: {
      float pace = 1;
      if (sideways) pace = std::min({1.0f, 0.4f + travelled / 0.2f, 0.3f + (pathLen - travelled) / 0.25f});
      float speed = walkSpeed;
      if (!jog && !sideways && std::abs(clipSpeed - 1) < 0.01f) {
        if (tiredPace < 0.97f) speed *= tiredPace;
        if (!stepLoop.empty()) pace = std::min({1.0f, 0.35f + travelled / 0.15f, 0.35f + (pathLen - travelled) / 0.2f});
        paced = true;
        if (body) body->SetSpeed(speed * pace / body->WalkClipSpeed());
      }
      if (jog) {
        float clip = body ? body->RunClipSpeed() : 0, left = pathLen - travelled;
        speed = clip > 1 ? clip : kJogClip;
        pace = std::min({1.0f, 0.45f + travelled / 0.5f, 0.35f + left / 0.6f});
        float lean = travelled < 0.5f ? 0.07f * (1 - travelled / 0.5f) : left < 0.6f ? -0.05f * (1 - left / 0.6f) : 0.02f;
        if (body) body->SetSpeed(pace), body->SetRun(true, lean);
      }
      curSpeed = speed * pace;
      travelled += curSpeed * dt;
      float t = std::min(1.0f, travelled / pathLen);
      float a = fromAngle + (toAngle - fromAngle) * t;
      float r = fromRadius + (toRadius - fromRadius) * t;
      V3 next = !route.empty() ? SeatSpace::Along(route, t * pathLen) : straight ? lerp(straightFrom, target.pos, t) : FromPolar(a, r);
      V3 here = root->get_position();
      V3 step = sub(next, here);
      if (len(step) > 1e-4f) {
        float want = sideways ? target.yaw : std::atan2(step.x, step.z) * RAD, turn = (sideways || jog ? kQuickTurn : kTurnSpeed) * tiredPace;
        float yaw = Yaw();
        float diff = WrapDeg(want - yaw);
        Face(yaw + std::clamp(diff, -turn * dt, turn * dt));
      }
      root->set_position(next);
      if (t >= 1) {
        phase = Phase::Turning;
        bool ran = jog;
        if (jog) EndJog(), sideways = true;
        std::string then = std::exchange(stepLoop, {});
        Loop("Idle_Loop", ran ? 0.2f : 0.35f);
        stepLoop = then;
      }
      break;
    }

    case Phase::Turning: {
      float yaw = Yaw();
      float diff = WrapDeg(target.yaw - yaw), turn = (sideways ? kQuickTurn : kTurnSpeed) * tiredPace;
      Face(yaw + std::clamp(diff, -turn * dt, turn * dt));
      if (std::abs(diff) < 2) {
        if (sitAfterWalk) {
          phase = Phase::SittingDown;
          phaseTime = 0;
          standFrom = root->get_position();
          standTo = seat.pos;
          if (HasAnim("Sitting_Enter")) {
            body->CrossFade("Sitting_Enter", 0.2f);
            phaseLength = body->StateLength("Sitting_Enter", kSitDuration);
          } else {
            phaseLength = 0.8f;
          }
        } else if (pushAfterWalk && pushed) {
          pushAfterWalk = false;
          phase = Phase::Pushing;
          pushT = 0;
          pushLen = std::max(0.1f, len(sub(pushTo.pos, pushFrom.pos)));
          Loop(HasAnim("Push_Loop") ? "Push_Loop" : "Walk_Loop", 0.3f);
        } else {
          phase = Phase::Still;
          if (!stepLoop.empty()) Loop(std::exchange(stepLoop, {}).c_str(), 0.4f);
        }
      }
      break;
    }

    case Phase::Pushing: {
      pushT = std::min(1.0f, pushT + kPushSpeed * dt / pushLen);
      float e = smoothstep(pushT);
      V3 chairPos = lerp(pushFrom.pos, pushTo.pos, e);
      V3 travel = norm(flat(sub(pushTo.pos, pushFrom.pos)));
      float yawNow = pushFrom.yaw + WrapDeg(pushTo.yaw - pushFrom.yaw) * smoothstep((pushT - 0.5f) * 2);
      if (pushed) {
        pushed->set_position(chairPos);
        pushed->set_rotation(euler(0, yawNow, 0));
      }
      root->set_position(sub(chairPos, mul(travel, kBehindSeat)));
      seat = {chairPos, yawNow};
      seatMoved = true;
      if (pushT >= 1) {
        seat = pushTo;
        pushed = nullptr;
        phase = Phase::Still;
        if (pushSits) WalkToSeat(pushTo);
        else Loop("Idle_Loop", 0.3f);
      }
      break;
    }

    case Phase::LyingDown:
    case Phase::SittingUp:
      phaseTime += dt;
      if (phaseTime < phaseLength) break;
      if (phase == Phase::LyingDown) {
        phase = Phase::Still;
        if (body) body->CrossFade("Nap_Loop", 0.25f);
      } else {
        phase = Phase::Still;
        lying = false;
        loop.clear();
        Loop("Sitting_Idle_Loop", 0.3f);
        if (standAfterLying) StandUp();
        standAfterLying = false;
      }
      break;

    case Phase::SittingDown:
    case Phase::StandingUp: {
      phaseTime += dt;
      float t = std::min(1.0f, phaseTime / std::max(0.2f, phaseLength));
      float e = smoothstep(t);
      root->set_position(lerp(standFrom, standTo, e));
      bool down = phase == Phase::SittingDown;
      if (body) body->SetSeatBlend(down ? e : 1 - e);
      if (t >= 1) {
        posture = down ? Posture::Seated : Posture::Standing;
        phase = Phase::Still;
        std::string next = std::exchange(afterStand, {});
        Loop(down ? "Sitting_Idle_Loop" : next.empty() ? "Idle_Loop" : next.c_str(), 0.3f);
        if (!down && SeatSpace::Clear(seats, root->get_position()) < SeatSpace::kStand) {
          StepOut(Rng::Range(0.5f, 0.65f));
          lastMove = "got up";
        }
      }
      break;
    }
  }
}

bool Motion::LookAhead(V3& out) const {
  if (phase != Phase::Walking || sideways || !root) return false;
  out = add(root->get_position(), add(rot(root->get_rotation(), v3(0, 0, 2.0f)), v3(0, 1.3f, 0)));
  return true;
}

std::string Motion::PhaseName() const {
  switch (phase) {
    case Phase::LyingDown: return "lying down";
    case Phase::SittingUp: return "sitting up";
    case Phase::Still: return lying ? "lying" : posture == Posture::Seated ? "seated" : "standing";
    case Phase::Walking: return "walking";
    case Phase::Turning: return "turning";
    case Phase::SittingDown: return "sitting down";
    case Phase::StandingUp: return "standing up";
    case Phase::Pushing: return "pushing the seat";
  }
  return "?";
}
}
