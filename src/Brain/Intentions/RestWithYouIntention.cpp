#include <algorithm>
#include <cmath>

#include "Core/PrivateLog.hpp"
#include "Brain/BreakWish.hpp"
#include "Brain/Intention.hpp"
#include "Core/Exertion.hpp"
#include "Npc/FloorSit.hpp"
#include "Npc/SitPose.hpp"
#if __has_include("Npc/SofaSeat.hpp")
#include "Npc/SofaSeat.hpp"
#define PALSABER_SOFA_SEAT 1
#endif
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
using namespace M;
struct Brought {
  bool out = false;
  V3 home{0, 0, 0}, at{0, 0, 0};
  float homeYaw = 0, backAfter = 120;
} brought;
bool ChairAt(Actor const& a, V3 at, float within) {
  V3 c;
  float y;
  return a.ChairSpot(c, y) && len(flat(sub(c, at))) < within;
}
bool StillBrought(Actor const& a) {
  V3 c;
  float y;
  if (!a.ChairSpot(c, y)) return false;
  return len(flat(sub(c, brought.at))) < 0.2f || BreakWish::ClosestPass(c.x, c.z, brought.at.x, brought.at.z, brought.home.x, brought.home.z) < 0.15f;
}
bool OnChair(Actor const& a) {
  V3 c;
  float y;
  return a.Now().posture == Posture::Seated && !a.OnSofa() && a.ChairSpot(c, y) && len(flat(sub(a.Position(), c))) < 0.35f;
}
bool NearSofa(Actor const& a) {
  bool youOnSofa = false;
#ifdef PALSABER_SOFA_SEAT
  youOnSofa = SofaSeat::Active();
#endif
  return a.HasSofa() && (youOnSofa || (a.OnSofa() && len(flat(sub(a.Position(), a.PlayerHead()))) < 1.2f));
}
bool ChairBesideYou(Actor const& a) {
  return brought.out && ChairAt(a, brought.at, 0.15f) && len(flat(sub(brought.at, a.PlayerHead()))) < BreakWish::kBeside + 0.3f;
}
constexpr float kAwayAfter = 4;
V3 YourForward(Actor const& a) {
  V3 f = flat(sub(a.MenuScreens(), a.PlayerHead()));
  return len(f) > 0.1f ? norm(f) : v3(0, 0, 1);
}

class RestWithYou : public Intention {
 public:
  char const* Id() const override { return "rest-with-you"; }
  float Utility(Actor const& a) const override {
    auto& n = a.Now();
    V3 c;
    float y;
    if (n.context != GameContext::Menu || (!a.HasSofa() && !a.ChairSpot(c, y)) || !Exertion::Resting()) return 0;
    if (n.busyMoving && !a.OnSofa() && !OnChair(a)) return 0;
    float u = BreakWish::JoinRest(Exertion::Seated(), Exertion::RestSeconds(), Exertion::Level(), a.Feel().affection);
    if (u > 0 && Exertion::Seated() && !NearSofa(a) && !ChairBesideYou(a)) {
      bool chairAnyway = FloorSit::YouOnFloor() && BreakWish::ChairOnFloor(a.Feel().energy, FloorSit::SitRoll());
      if (Exertion::RestSeconds() < kAwayAfter || (!chairAnyway && (FloorSit::YouOnFloor() || FloorSit::YouHeight() < FloorSit::FloorLine()))) return 0;
    }
    return u;
  }
  float Cooldown() const override { return 90; }
  LeaveIt ForYou(Actor const&) const override { return phase == Phase::Going ? LeaveIt::Now : LeaveIt::Soon; }
  void WrapUp(Actor&) override {
    if (phase == Phase::Resting) Enter(Phase::GettingUp, "leaving the pose, player called");
  }

  void Begin(Actor& a) override {
    upFor = 0, said = Rng::Range(25, 60), tries = 0, retry = 0, drift = Rng::Range(6, 14), shut = 0;
    float aff = a.Feel().affection;
    float r = Rng::Range(0, 1);
    pose = {};
    pose.slouch = Rng::Range(0.45f, 0.85f);
    pose.legs = r < 0.4f ? SitPose::Legs::Stretched : r < 0.8f ? SitPose::Legs::AnklesCrossed : SitPose::Legs::AsClip;
    pose.rightOver = Rng::Chance(0.5f);
    pose.hands = Rng::Chance(0.65f) ? SitPose::Hands::Lap : SitPose::Hands::ArmOnBack;
    pose.lean = BreakWish::Leans(aff, Rng::Range(0, 1));
    pose.breath = Rng::Range(0.7f, 1.0f);
    where = a.HasSofa() ? Where::Sofa : Where::Chair;
    V3 chair;
    float chairYaw = 0;
    bool hasChair = a.ChairSpot(chair, chairYaw);
    V3 head = a.PlayerHead();
    bool nearSofa = NearSofa(a);
    if (hasChair && Exertion::Seated() && !nearSofa) {
      if (ChairBesideYou(a)) {
        where = Where::Chair;
      } else {
        V3 f = YourForward(a);
        auto p = BreakWish::ChairBeside(head.x, head.z, f.x, f.z, chair.x, chair.z);
        if (p.clearance >= 0.65f) {
          where = Where::Bring;
          bringTo = v3(p.x, chair.y, p.z), bringYaw = p.yaw;
          if (!brought.out || !StillBrought(a)) brought.home = chair, brought.homeYaw = chairYaw;
          brought.out = true, brought.at = bringTo;
        }
      }
    }
    Enter(Phase::Going, where == Where::Bring ? "bringing the chair to player" : where == Where::Sofa ? "going to the sofa to rest"
                                                                                                         : "resting on the chair");
    Go(a);
  }

  Status Tick(Actor& a, float dt) override {
    if (a.Now().context != GameContext::Menu) return Status::Done;
    t += dt;
    retry -= dt;
    upFor = Exertion::Resting() ? 0 : upFor + dt;
    if (upFor > 2.5f && phase != Phase::GettingUp) {
      if (phase == Phase::Resting && Rng::Chance(0.4f)) a.Say(Rng::Chance(0.5f) ? "all rested?" : "feeling better?");
      a.LookAtPlayer(2);
      Enter(Phase::GettingUp, "leaving the pose, player got up");
    }
    switch (phase) {
      case Phase::Going:
        if (a.Moving()) {
          if (t > 40) return Status::Done;
          break;
        }
        if (where == Where::Sofa ? !a.OnSofa() : !OnChair(a) || (where == Where::Bring && !ChairAt(a, bringTo, 0.15f))) {
          if (t > 40 || tries > 4) return Status::Done;
          if (retry <= 0) retry = 1, tries++, Go(a);
          break;
        }
        if (where == Where::Bring) ((void)0);
        a.Loop("Sitting_Idle_Loop", 0.5f);
        a.LookAtPlayer(2.5f);
        a.Face(Expression::Relaxed, 0.5f, 0);
        if (Rng::Chance(0.5f)) a.Say(Rng::Chance(0.5f) ? "let's rest together~" : "rest with me~");
        Enter(Phase::Resting, "resting with player");
        break;

      case Phase::Resting: {
        SitPose::Want(pose);
        float lean = SitPose::Leaning();
        if (lean > 0.3f) {
          step = "leaning on player";
          a.HeadTilt(4, (SitPose::YouOnHerRight() ? -12.0f : 12.0f) * lean, 0.5f);
          shut -= dt;
          if (shut <= 0) shut = Rng::Range(6, 14);
          if (shut > 3) a.CloseEyes(0.3f);
          else a.LookAt(add(a.PlayerHead(), v3(0, -0.2f, 0)), 0.5f);
        } else if ((drift -= dt) <= 0) {
          drift = Rng::Range(8, 18);
          a.LookAtPlayer(Rng::Range(1.5f, 3.0f));
          if (Rng::Chance(0.5f)) a.HeadTilt(3, Rng::Jitter(6), 2.5f);
        }
        if ((said -= dt) <= 0) {
          said = Rng::Range(60, 120);
          if (Rng::Chance(0.5f)) a.Say(Rng::Chance(0.5f) ? "this is nice~" : "mm...");
        }
        if (t > 480) Enter(Phase::GettingUp, "rested enough");
        break;
      }

      case Phase::GettingUp:
        if ((SitPose::LegsOff() && !SitPose::Active()) || t > 3.5f) return Status::Done;
        break;
    }
    return Status::Running;
  }

  void End(Actor& a) override {
    a.CloseEyes(0);
    a.Face(Expression::Relaxed, 0.3f, 1.5f);
  }

 private:
  enum class Phase { Going, Resting, GettingUp };
  enum class Where { Sofa, Bring, Chair };
  void Go(Actor& a) {
    if (where == Where::Sofa) {
      if (a.OnSofa()) return;
      if (a.Now().posture == Posture::Seated) a.StandUp();
      else a.WalkToSofaAndSit();
    } else if (where == Where::Bring && !ChairAt(a, bringTo, 0.15f)) {
      a.MoveSeatTo(bringTo, bringYaw);
    } else if (!OnChair(a)) {
      if (a.Now().posture == Posture::Seated) a.StandUp();
      else a.WalkToSeatAndSit();
    }
  }
  Where where = Where::Sofa;
  V3 bringTo{0, 0, 0};
  float bringYaw = 0;
  void Enter(Phase p, char const* what) {
    phase = p;
    step = what;
    t = 0;
  }
  Phase phase = Phase::Going;
  SitPose::Pose pose;
  float t = 0, upFor = 0, said = 30, retry = 0, drift = 10, shut = 0;
  int tries = 0;
};
PALSABER_INTENTION(RestWithYou);

class ChairHome : public Intention {
 public:
  char const* Id() const override { return "chair-home"; }
  float Utility(Actor const& a) const override {
    auto& n = a.Now();
    if (!brought.out || n.context != GameContext::Menu || n.busyMoving) return 0;
    if (!StillBrought(a)) {
      brought.out = false;
      return 0;
    }
    if (Exertion::Resting() || Exertion::SinceRest() < brought.backAfter || !ClearOfYou(a)) return 0;
    return 0.3f;
  }
  float Cooldown() const override { return 30; }
  void Begin(Actor& a) override {
    t = 0, tries = 0, retry = 0;
    step = "taking the chair back";
    if (ClearOfYou(a)) a.MoveSeatTo(brought.home, brought.homeYaw);
  }
  Status Tick(Actor& a, float dt) override {
    t += dt, retry -= dt;
    if (a.Now().context != GameContext::Menu || Exertion::Resting() || t > 45) return Status::Done;
    if (a.Moving()) return Status::Running;
    if (ChairAt(a, brought.home, 0.15f)) {
      brought.out = false;
      return Status::Done;
    }
    if (tries > 4 || !ClearOfYou(a)) return Status::Done;
    if (retry <= 0) retry = 1, tries++, a.MoveSeatTo(brought.home, brought.homeYaw);
    return Status::Running;
  }
  static bool ClearOfYou(Actor const& a) {
    V3 c, h = a.PlayerHead();
    float y;
    return a.ChairSpot(c, y) && BreakWish::ClosestPass(h.x, h.z, c.x, c.z, brought.home.x, brought.home.z) >= 0.75f;
  }
  void End(Actor& a) override { brought.backAfter = Rng::Range(90, 240); }

 private:
  float t = 0, retry = 0;
  int tries = 0;
};
PALSABER_INTENTION(ChairHome);
}
}
