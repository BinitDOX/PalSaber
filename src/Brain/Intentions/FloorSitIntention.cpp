#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>
#include <string_view>

#include "Brain/BreakWish.hpp"
#include "Brain/Intention.hpp"
#include "Core/LevelPicker.hpp"
#include "Npc/FloorSit.hpp"
#include "Npc/HandOver.hpp"
#include "Npc/RestLook.hpp"
#include "Npc/SofaSeat.hpp"
#include "Npc/Voice.hpp"
#include "Utils/Math.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
using namespace M;
using FloorSit::Way;

constexpr float kFromYou = 1.25f, kFromMiddle = 1.1f, kFromChair = 0.9f;
constexpr float kNearChair = 0.7f;
constexpr float kReach = 0.8f;
constexpr float kEnterLen = 1.3f, kExitLen = 1.03f;

char const* Name(Way w) { return w == Way::Cross ? "cross-legged" : w == Way::Hug ? "hugging knees" : "leaning back on hands"; }

class FloorSitIntention : public Intention {
 public:
  char const* Id() const override { return "sit-floor"; }
  float Utility(Actor const& a) const override {
    auto const& w = a.Now();
    if (w.context != GameContext::Menu || w.busyMoving || a.HoldingHands() || a.Lying()) return 0;
    bool with = WithYouNow(a);
    if ((!with && w.posture != Posture::Standing) || !ScreenOk(with) || HandOver::KeepsHerUp()) return 0;
    if (!a.HasAnim("Sitting_Enter") || !a.HasAnim("Sitting_Exit") || !a.HasAnim("Sitting_Idle_Loop")) return 0;
    if (with && w.posture == Posture::Seated && len(flat(sub(a.Position(), a.PlayerHead()))) < 1.3f) return 0;
    if (with) {
      V3 spot;
      float yaw;
      return SpotWithYou(a, spot, yaw) ? 1.1f + 0.3f * a.Feel().affection : 0;
    }
    if (Clock() - lastAlone < kAloneEvery) return 0;
    if (w.sinceLastMove < 20 || w.sinceNudge < 15) return 0;
    auto const& m = a.Feel();
    if (m.arousal > 0.75f) return 0;
    V3 spot;
    float yaw;
    if (!Spot(a, spot, yaw, 0)) return 0;
    return std::max(0.0f, 0.18f + 0.3f * (1 - m.energy) + 0.12f * m.valence - 0.25f * m.arousal + 0.1f * w.nightFactor);
  }
  static bool ScreenOk(bool together) {
    return !LevelPicker::Busy() && (LevelPicker::InMainMenu() || (together && LevelPicker::SoloOpen()));
  }
  static bool WithYouNow(Actor const& a) {
    return FloorSit::YouOnFloor() && !SofaSeat::Busy() && !BreakWish::ChairOnFloor(a.Feel().energy, FloorSit::SitRoll());
  }
  static float Clock() {
    static auto const start = std::chrono::steady_clock::now();
    return std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count();
  }
  static bool SpotWithYou(Actor const& a, V3& at, float& yaw, bool closer = false, FloorSit::CallTo const* call = nullptr) {
    V3 you = flat(call ? call->you : FloorSit::YouSatAt()), f = call ? flat(call->facing) : FloorSit::YouFacing();
    f = len(f) > 0.1f ? norm(f) : v3(0, 0, 1);
    V3 right = v3(f.z, 0, -f.x);
    float side = closer ? 0.8f : 0.95f;
    float near = dot(sub(flat(a.Position()), you), right) >= 0 ? 1.0f : -1.0f;
    if (float tapped = call ? dot(sub(flat(call->at), you), right) : 0; std::fabs(tapped) > 0.2f) near = tapped > 0 ? 1.0f : -1.0f;
    for (float s : {near, -near}) {
      V3 p;
      for (float ahead : {0.1f, -0.35f, 0.6f})
        if (p = add(you, add(mul(right, s * side), mul(f, ahead))); len(flat(p)) > 0.52f) break;
      V3 chair;
      float chairYaw;
      if (a.ChairSpot(chair, chairYaw) && len(flat(sub(chair, p))) < (call ? kNearChair : kFromChair)) continue;
      if (a.SeatNear(p, 0.3f)) continue;
      at = v3(p.x, a.Position().y, p.z);
      yaw = std::atan2(f.x, f.z) * RAD - s * 20;
      return true;
    }
    return false;
  }
  static bool Spot(Actor const& a, V3& at, float& yaw, int side) {
    V3 you = flat(a.PlayerHead()), ahead = flat(sub(a.MenuScreens(), a.PlayerHead()));
    ahead = len(ahead) > 0.1f ? norm(ahead) : v3(0, 0, 1);
    V3 right = v3(ahead.z, 0, -ahead.x);
    for (int tries = 0; tries < 8; tries++) {
      float s = side ? (float)side : Rng::Chance(0.5f) ? 1.0f : -1.0f, ang = Rng::Range(65, 115) * DEG, d = Rng::Range(1.7f, 2.1f);
      V3 dir = add(mul(ahead, std::cos(ang)), mul(right, s * std::sin(ang)));
      V3 p = add(you, mul(dir, d));
      V3 toYou = sub(you, p);
      float y = std::atan2(toYou.x, toYou.z) * RAD + s * Rng::Range(15, 35);
      V3 feet = add(p, mul(v3(std::sin(y * DEG), 0, std::cos(y * DEG)), kReach));
      if (std::min(len(sub(p, you)), len(sub(feet, you))) < kFromYou || std::min(len(flat(p)), len(flat(feet))) < kFromMiddle) continue;
      V3 chair;
      float chairYaw;
      if (a.ChairSpot(chair, chairYaw) && len(flat(sub(chair, p))) < kFromChair) continue;
      at = v3(p.x, a.Position().y, p.z), yaw = y;
      return true;
    }
    return false;
  }
  void Begin(Actor& a) override {
    phase = Phase::Done;
    FloorSit::CallTo call;
    calledAway = false;
    called = FloorSit::TakeCall(call);
    withYou = called ? FloorSit::YouSitting() : WithYouNow(a);
    leans = withYou && BreakWish::Leans(a.Feel().affection, Rng::Range(0, 1));
    if (called ? !SpotWithYou(a, spot, yaw, leans, &call) : withYou ? !SpotWithYou(a, spot, yaw, leans) : !Spot(a, spot, yaw, 0)) {
      if (called) ((void)0), a.LookAtPlayer(2);
      return;
    }
    if (!withYou && !called) lastAlone = Clock();
    way = called ? Way::Cross : PickWay(a), sat = 0, life = 0, upSeen = -1, nestleW = 0, nestleLeft = 0, nestleNext = leans ? Rng::Range(4, 12) : 1e9f;
    sitFor = withYou ? 600 : called ? Rng::Range(60, 120) : Rng::Range(35, 110) * (1.3f - 0.6f * a.Feel().energy);
    tries = 0, retry = 0.3f;
    a.WalkTo(spot, yaw);
    if (withYou || called) a.Face(Expression::Joy, 0.4f, 3), a.LookAtPlayer(2);
    Enter(Phase::Walk, "walking to a spot on the floor");
  }
  static Way PickWay(Actor const& a) {
    using P = RestLook::Pose;
    auto mood = RestLook::PoseOf(a.Feel());
    if (Rng::Chance(0.75f)) return Way::Cross;
    if (mood == P::Tired) return Way::Back;
    if (mood == P::Sulking) return Way::Hug;
    return Rng::Chance(0.6f) ? Way::Back : Way::Hug;
  }
  bool Interruptible() const override { return phase == Phase::Walk && !withYou && !called; }
  LeaveIt ForYou(Actor const&) const override { return phase == Phase::Walk || phase == Phase::Done ? LeaveIt::Now : LeaveIt::Soon; }
  void WrapUp(Actor&) override { calledAway = true; }
  float Cooldown() const override { return 20; }

  Status Tick(Actor& a, float dt) override {
    t += dt, life += dt;
    auto const& w = a.Now();
    if (w.context != GameContext::Menu) return Status::Done;
    switch (phase) {
      case Phase::Walk:
        if (a.Moving() && t < 20) return Status::Running;
        if ((len(flat(sub(a.Position(), spot))) > 0.3f || w.posture != Posture::Standing) && tries < 4 && t < 20) {
          if ((retry -= dt) <= 0) retry = 0.3f, tries++, a.WalkTo(spot, yaw);
          return Status::Running;
        }
        if (len(flat(sub(a.Position(), spot))) > 0.3f || !Still(a) || w.posture != Posture::Standing)
          return ((void)0), Status::Done;
        if (called && !withYou && FloorSit::YouSitting()) withYou = true, sitFor = 600;
        if (withYou && !called && !FloorSit::YouSitting()) return ((void)0), Status::Done;
        if (char const* why = WhyUp(a)) return ((void)0), Status::Done;
        a.AnimSpeed(FloorSit::kDownSpeed);
        a.Loop("Sitting_Enter", 0.25f);
        downLen = kEnterLen / FloorSit::kDownSpeed;
        Enter(Phase::Down, "getting down onto the floor");
        break;
      case Phase::Down:
        Send(FloorSit::Down(std::min(1.0f, t / downLen), way), dt);
        if (t >= downLen) {
          a.AnimSpeed(1);
          a.Loop("Sitting_Idle_Loop", 0.3f);
          if (Rng::Chance(0.4f)) Voice::Play(a.Feel().energy < 0.4f ? Voice::Sound::Sigh : Voice::Sound::Hm);
          Enter(Phase::Settle, std::string("settling, ") + Name(way));
        }
        break;
      case Phase::Settle:
        Send(FloorSit::Settle(std::min(1.0f, t / FloorSit::kSettle), way), dt);
        if (t >= FloorSit::kSettle) Enter(Phase::Sit, std::string("on the floor, ") + Name(way)), next = Rng::Range(2, 5);
        else if (GetUpNow(a, FloorSit::Settle(std::min(1.0f, t / FloorSit::kSettle), way).settle)) break;
        break;
      case Phase::Sit: {
        FloorSit::Pose pose = FloorSit::Settle(1, way);
        pose.nestle = Nestle(a, dt);
        Send(pose, dt);
        sat += dt;
        if (!withYou && WithYouNow(a)) withYou = true, sitFor = 600, ((void)0);
        if (GetUpNow(a, 1)) break;
        if ((next -= dt) <= 0 && nestleW < 0.01f && nestleLeft <= 0) Life(a);
        break;
      }
      case Phase::Change:
        Send(FloorSit::Gather(std::min(1.0f, t / FloorSit::kGather), way), dt);
        if (t >= FloorSit::kGather) way = changeTo, Enter(Phase::Settle, std::string("settling, ") + Name(way));
        else if (GetUpNow(a, FloorSit::Gather(std::min(1.0f, t / FloorSit::kGather), way).settle)) break;
        break;
      case Phase::Gather:
        Send(FloorSit::Gather(std::min(1.0f, t / FloorSit::kGather), way), dt);
        if (t >= FloorSit::kGather) {
          a.AnimSpeed(FloorSit::kUpSpeed);
          a.Loop("Sitting_Exit", 0.2f);
          upLen = kExitLen / FloorSit::kUpSpeed;
          Enter(Phase::Up, "standing up");
        }
        break;
      case Phase::Up:
        Send(FloorSit::Up(std::min(1.0f, t / upLen), way), dt);
        if (t >= upLen) {
          a.AnimSpeed(1);
          a.Loop("Idle_Loop", 0.4f);
          FloorSit::Release();
          phase = Phase::Done;
          return Status::Done;
        }
        break;
      case Phase::Done: return Status::Done;
    }
    return Status::Running;
  }
  void End(Actor& a) override {
    if (phase != Phase::Walk && phase != Phase::Done) a.AnimSpeed(1), a.Loop("Idle_Loop", 0.3f);
    FloorSit::Release();
    FloorSit::leaving = false;
    phase = Phase::Done;
  }

 private:
  enum class Phase { Walk, Down, Settle, Sit, Change, Gather, Up, Done };
  void Enter(Phase p, std::string const& what) { phase = p, t = 0, step = what, FloorSit::leaving = p == Phase::Gather || p == Phase::Up; }
  bool GetUpNow(Actor& a, float settled) {
    char const* why = WhyUp(a);
    if (!why) return false;
    Enter(Phase::Gather, std::string("getting up: ") + why);
    float y = 1 - std::clamp(settled, 0.0f, 1.0f);
    t = (0.5f - std::sin(std::asin(1 - 2 * y) / 3)) * FloorSit::kGather;
    return true;
  }
  static bool Still(Actor const& a) { return !a.Moving() && !a.Now().busyMoving; }
  char const* WhyUp(Actor const& a) const {
    auto const& w = a.Now();
    if (char const* asked = FloorSit::TakeAskUp()) return asked;
    if (calledAway) return "player called";
    if (!ScreenOk(withYou || called)) return "song starting or screen opened";
    if (HandOver::HasPending()) return "a saber is held out";
    if (HandOver::KeepsHerUp()) return "holding a player saber";
    if (w.sinceNudge < 0.5f && std::string_view(w.nudge) != "a pat" && std::string_view(w.nudge) != "a tap on the floor") return "player interaction";
    if (withYou && FloorSit::YouUp()) {
      if (upSeen < 0) upSeen = life + Rng::Range(0.6f, 1.6f);
      if (life >= upSeen) return "player stood up";
    } else {
      upSeen = -1;
    }
    if (!withYou && !called) {
      V3 you = flat(a.PlayerHead()), root = flat(a.Position()), feet = add(root, mul(v3(std::sin(yaw * DEG), 0, std::cos(yaw * DEG)), kReach));
      V3 seg = sub(feet, root);
      float u = std::clamp(dot(sub(you, root), seg) / std::max(1e-4f, dot(seg, seg)), 0.0f, 1.0f);
      if (len(sub(you, add(root, mul(seg, u)))) < 0.6f) return "player came close";
    }
    if (sat > sitFor) return "time is up";
    return nullptr;
  }
  void Send(FloorSit::Pose p, float dt) {
    if (phase != Phase::Sit) nestleW += (0 - nestleW) * damp(4.5f, dt), nestleLeft = 0, p.nestle = nestleW;
    FloorSit::Want(p);
  }
  float Nestle(Actor& a, float dt) {
    bool may = leans && LevelPicker::InMainMenu() && FloorSit::YouSitting();
    bool startled = FloorSit::YouMoving() > 0.45f || FloorSit::YouTurning() > 60;
    nestleNext -= dt;
    if (nestleLeft > 0) {
      nestleLeft -= dt;
      if (!may || startled) {
        nestleLeft = 0, nestleNext = startled ? 90 : 30;
        if (startled) a.LookAtPlayer(1.5f), a.Face(Expression::Relaxed, 0.3f, 1);
      } else if (nestleLeft <= 0) {
        nestleNext = Rng::Range(20, 60);
      }
    } else if (may && !startled && nestleNext <= 0 && sat > 3) {
      if (Rng::Chance(0.75f)) {
        nestleLeft = Rng::Range(15, 60);
        a.LookAt(add(a.Position(), add(mul(v3(std::sin(yaw * DEG), 0, std::cos(yaw * DEG)), 1.5f), v3(0, 0.3f, 0))), nestleLeft);
        if (Rng::Chance(0.5f)) a.CloseEyes(std::min(nestleLeft, Rng::Range(2.0f, 6.0f)));
        a.Face(Expression::Relaxed, 0.5f, nestleLeft);
      } else {
        nestleNext = Rng::Range(15, 40);
      }
    }
    float want = nestleLeft > 0 ? 1.0f : 0.0f;
    nestleW += (want - nestleW) * damp(want > nestleW ? 1.8f : 4.5f, dt);
    return nestleW;
  }
  void Life(Actor& a) {
    next = Rng::Range(3, 8);
    float r = Rng::Range(0, 1);
    auto const& m = a.Feel();
    if (r < (withYou ? 0.55f : 0.4f)) a.LookAtPlayer(Rng::Range(1.5f, 4));
    else if (r < 0.6f) a.LookAt(add(a.Position(), v3(Rng::Jitter(2.5f), Rng::Range(0.2f, 1.6f), Rng::Jitter(2.5f))), Rng::Range(1.5f, 3));
    else if (r < 0.7f) a.HeadTilt(Rng::Range(-6, 4), Rng::Jitter(12), Rng::Range(2, 4));
    else if (r < 0.78f) Voice::Play(m.valence > 0.55f ? Voice::Sound::Hum : Voice::Sound::Sigh);
    else if (r < 0.84f && m.energy < 0.45f) a.CloseEyes(Rng::Range(1.5f, 3.5f));
    else if (r < 0.9f && sat > 25 && nestleW < 0.01f && !called) {
      Way w = PickWay(a);
      if (w != way) changeTo = w, Enter(Phase::Change, std::string("shifting, to ") + Name(w)), next = Rng::Range(6, 12);
    }
  }

  Phase phase = Phase::Done;
  Way way = Way::Hug, changeTo = Way::Hug;
  V3 spot{0, 0, 0};
  float yaw = 0, t = 0, sat = 0, sitFor = 60, next = 3, downLen = 2, upLen = 2;
  float nestleW = 0, nestleLeft = 0, nestleNext = 30;
  mutable float upSeen = -1;
  float life = 0;
  int tries = 0;
  float retry = 0;
  bool called = false;
  bool calledAway = false;
  bool withYou = false, leans = false;
  static inline float lastAlone = -1e9f;
  static constexpr float kAloneEvery = 300;
};
PALSABER_INTENTION(FloorSitIntention);
}
}
