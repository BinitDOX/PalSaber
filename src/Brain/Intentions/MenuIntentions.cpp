#include "Brain/Intention.hpp"
#include "Brain/Personality.hpp"
#include "Npc/RestLook.hpp"
#include "Npc/SitPose.hpp"
#include <algorithm>
#include <chrono>
#include <string_view>

#include "Utils/Rng.hpp"

namespace PalSaber {
namespace {
bool InMenu(Actor const& a) { return a.Now().context == GameContext::Menu; }
bool Standing(Actor const& a) { return a.Now().posture == Posture::Standing && !a.Now().busyMoving; }
bool Seated(Actor const& a) { return a.Now().posture == Posture::Seated && !a.Now().busyMoving; }
float Night(Actor const& a) { return a.Now().nightFactor; }

char const* FirstOf(Actor& a, std::initializer_list<char const*> states) {
  for (auto s : states)
    if (a.HasAnim(s)) return s;
  return nullptr;
}

struct KeptSitting {
  SitPose::Pose pose;
  RestLook::Pose mood = RestLook::Pose::Calm;
  char const* legs = "as the clip";
  float since = 0, lasts = 90;
  bool set = false;
} kept;

class SitIdle : public Intention {
 public:
  char const* Id() const override { return "sit-idle"; }
  float Utility(Actor const& a) const override {
    if (!InMenu(a) || !Seated(a)) return 0;
    auto& m = a.Feel();
    return 0.35f + 0.35f * (1 - m.energy) + 0.2f * (1 - m.boredom);
  }
  void Begin(Actor& a) override {
    timer = Rng::Range(12, 40);
    bool chatty = a.Feel().arousal > 0.5f && Rng::Chance(0.35f);
    if (auto s = FirstOf(a, chatty ? std::initializer_list<char const*>{"Sitting_Talking_Loop", "Sitting_Idle_Loop"}
                                   : std::initializer_list<char const*>{"Sitting_Idle_Loop"}))
      a.Loop(s, 0.6f);
    step = chatty ? "fidgeting" : "sitting";
    body = RestLook::BodyFor(a.Feel());
    if (body.speed != 1) a.AnimSpeed(body.speed);
    auto mood = RestLook::PoseOf(a.Feel());
    auto const& w = a.Now();
    float now = Clock(), age = now - kept.since;
    bool frozen = a.HoldingHands() || (std::string_view(w.nudge) == "a pat" && w.sinceNudge < 4);
    bool fresh = !kept.set || SitPose::SinceUp() < age;
    if (frozen && (!kept.set || fresh)) {
      sit = {}, sit.slouch = 0, sit.legs = SitPose::Legs::AsClip, sit.hands = SitPose::Hands::AsClip, sit.breath = 0;
      legsName = "as the clip";
    } else if (!frozen && (fresh || age > (mood == kept.mood ? kept.lasts : 30.0f))) {
      PickSitting(mood, chatty);
      kept = {sit, mood, legsName, now, Rng::Range(60, 150), true};
    } else {
      sit = kept.pose, legsName = kept.legs;
      if (chatty) sit.hands = SitPose::Hands::AsClip;
    }
    step = std::string(step) + ", " + RestLook::Name(mood) + ", " + legsName;
  }
  static float Clock() {
    static auto const start = std::chrono::steady_clock::now();
    return std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count();
  }
  void PickSitting(RestLook::Pose mood, bool talking) {
    using P = RestLook::Pose;
    using L = SitPose::Legs;
    sit = {};
    sit.rightOver = Rng::Chance(0.5f);
    sit.hands = SitPose::Hands::AsClip;
    sit.breath = 0.3f;
    sit.slouch = 0.2f;
    float r = Rng::Range(0, 1);
    switch (mood) {
      case P::Tired: sit.legs = r < 0.7f ? L::Stretched : L::AsClip, sit.slouch = 0.5f, sit.hands = SitPose::Hands::Lap, sit.breath = 1; break;
      case P::Sulking: sit.legs = r < 0.75f ? L::KneeOver : L::AsClip, sit.slouch = 0.1f; break;
      case P::Hyped: sit.legs = r < 0.6f ? L::Swing : L::AsClip, sit.slouch = 0; break;
      case P::Content:
        sit.legs = r < 0.3f ? L::KneeOver : r < 0.55f ? L::AnklesCrossed : r < 0.7f ? L::Stretched : L::AsClip;
        sit.slouch = 0.35f;
        if (Rng::Chance(0.5f)) sit.hands = SitPose::Hands::Lap;
        break;
      default: sit.legs = r < 0.2f ? L::AnklesCrossed : r < 0.35f ? L::KneeOver : L::AsClip; break;
    }
    if (talking) sit.hands = SitPose::Hands::AsClip;
    legsName = sit.legs == L::Stretched ? "legs out" : sit.legs == L::AnklesCrossed ? "ankles crossed" : sit.legs == L::KneeOver ? "knee over knee"
             : sit.legs == L::Swing ? "legs swinging" : "as the clip";
  }
  Status Tick(Actor& a, float dt) override {
    SitPose::Want(sit);
    if (body.slouch > 0) a.Lean(body.slouch * 0.7f);
    if (body.headDown > 0) a.RestHead(body.headDown);
    return (timer -= dt) > 0 ? Status::Running : Status::Done;
  }
  void End(Actor& a) override {
    if (body.speed != 1) a.AnimSpeed(1);
  }
  float Cooldown() const override { return 2; }

 private:
  float timer = 0;
  RestLook::Body body;
  SitPose::Pose sit;
  char const* legsName = "as the clip";
};
PALSABER_INTENTION(SitIdle);

class StandUp : public Intention {
 public:
  char const* Id() const override { return "stand-up"; }
  float Utility(Actor const& a) const override {
    if (!InMenu(a) || !Seated(a)) return 0;
    auto& m = a.Feel();
    if (a.Now().sinceLastMove < 20) return 0;
    return 0.1f + 0.45f * m.energy * m.boredom + 0.25f * m.arousal;
  }
  void Begin(Actor& a) override {
    a.StandUp();
    step = "getting up";
  }
  Status Tick(Actor& a, float) override { return a.Moving() ? Status::Running : Status::Done; }
  void End(Actor& a) override { a.Feel().On(Feel::StoodUp, CurrentPersonality().mood); }
  bool Interruptible() const override { return false; }
  LeaveIt ForYou(Actor const&) const override { return LeaveIt::Now; }
  float Cooldown() const override { return 20; }
};
PALSABER_INTENTION(StandUp);

class StandIdle : public Intention {
 public:
  char const* Id() const override { return "stand-idle"; }
  float Utility(Actor const& a) const override {
    if (!InMenu(a) || !Standing(a)) return 0;
    auto& m = a.Feel();
    return 0.3f + 0.3f * (1 - m.boredom);
  }
  void Begin(Actor& a) override {
    timer = Rng::Range(8, 25);
    using P = RestLook::Pose;
    pose = RestLook::PoseOf(a.Feel());
    body = RestLook::BodyFor(a.Feel());
    float happy = a.Feel().valence;
    bool sulk = pose == P::Sulking, hyped = pose == P::Hyped, tired = pose == P::Tired;
    std::pair<char const*, float> idles[] = {
        {"Idle_Loop", tired ? 1.0f : 0.3f},
        {"Idle_FoldArms_Loop", sulk ? 1.5f : tired ? 0 : 0.04f},
        {"Idle_Talking_Loop", sulk || tired ? 0 : 0.12f},
        {"Idle_Female_Loop", sulk ? 0.1f : 0.2f},
        {"Idle_Catwalk_Loop", sulk || tired ? 0 : 0.1f},
        {"Idle_Happy_Loop", hyped ? 1.2f : sulk || tired ? 0 : 0.2f * happy},
    };
    float sum = 0;
    for (auto& [name, w] : idles)
      if (a.HasAnim(name)) sum += w;
    float r = Rng::Range(0, sum);
    char const* s = "Idle_Loop";
    for (auto& [name, w] : idles) {
      if (!a.HasAnim(name) || w <= 0) continue;
      s = name;
      if ((r -= w) <= 0) break;
    }
    a.Loop(s, 0.8f);
    if (body.speed != 1) a.AnimSpeed(body.speed);
    step = std::string(s) + ", " + RestLook::Name(pose);
  }
  Status Tick(Actor& a, float dt) override {
    if (body.slouch > 0) a.Lean(body.slouch);
    if (body.headDown > 0) a.RestHead(body.headDown);
    return (timer -= dt) > 0 ? Status::Running : Status::Done;
  }
  void End(Actor& a) override {
    if (body.speed != 1) a.AnimSpeed(1);
  }
  float Cooldown() const override { return 2; }

 private:
  float timer = 0;
  RestLook::Pose pose = RestLook::Pose::Calm;
  RestLook::Body body;
};
PALSABER_INTENTION(StandIdle);

class Wander : public Intention {
 public:
  char const* Id() const override { return "wander"; }
  float Utility(Actor const& a) const override {
    if (!InMenu(a) || !Standing(a)) return 0;
    auto& m = a.Feel();
    return 0.1f + 0.55f * m.boredom + 0.2f * m.energy - 0.3f * Tiredness(m.energy);
  }
  void Begin(Actor& a) override {
    a.WalkToRandomStandSpot();
    step = "walking";
  }
  Status Tick(Actor& a, float) override {
    if (a.Moving()) return Status::Running;
    a.Feel().On(Feel::Wandered, CurrentPersonality().mood);
    return Status::Done;
  }
  float Cooldown() const override { return 15; }
};
PALSABER_INTENTION(Wander);

class GoSit : public Intention {
 public:
  char const* Id() const override { return "go-sit"; }
  float Utility(Actor const& a) const override {
    if (!InMenu(a) || !Standing(a)) return 0;
    auto& m = a.Feel();
    if (a.Now().sinceLastMove < 25) return 0;
    return 0.1f + 0.5f * (1 - m.energy) + 0.2f * Night(a) + 0.15f * (a.Now().sinceLastMove > 60 ? 1 : 0);
  }
  void Begin(Actor& a) override {
    if (a.HasSofa() && Rng::Chance(0.35f + 0.25f * Night(a))) a.WalkToSofaAndSit();
    else a.WalkToSeatAndSit();
    step = "going to sit";
  }
  Status Tick(Actor& a, float) override { return a.Moving() ? Status::Running : Status::Done; }
  void End(Actor& a) override { a.Feel().On(Feel::WentToSit, CurrentPersonality().mood); }
  bool Interruptible() const override { return false; }
  LeaveIt ForYou(Actor const&) const override { return LeaveIt::Now; }
  float Cooldown() const override { return 25; }
};
PALSABER_INTENTION(GoSit);

class BrowseScreens : public Intention {
 public:
  char const* Id() const override { return "read-screens"; }
  float Utility(Actor const& a) const override {
    if (!InMenu(a) || a.Now().busyMoving) return 0;
    auto& m = a.Feel();
    return 0.1f + 0.25f * (1 - m.boredom) + 0.1f * m.energy;
  }
  void Begin(Actor& a) override {
    timer = Rng::Range(8, 18);
    glance = 0;
    step = "reading the screens";
    a.Loop(a.Now().posture == Posture::Seated ? "Sitting_Idle_Loop" : "Idle_Loop", 0.5f);
  }
  Status Tick(Actor& a, float dt) override {
    glance -= dt;
    if (glance <= 0) {
      glance = Rng::Range(1.2f, 3.0f);
      M::V3 p = a.MenuScreens();
      a.LookAt(M::add(p, M::v3(Rng::Jitter(0.8f), Rng::Jitter(0.4f), 0)), glance + 0.2f);
    }
    return (timer -= dt) > 0 ? Status::Running : Status::Done;
  }
  float Cooldown() const override { return 30; }

 private:
  float timer = 0, glance = 0;
};
PALSABER_INTENTION(BrowseScreens);

class Yawn : public Intention {
 public:
  char const* Id() const override { return "yawn"; }
  float Utility(Actor const& a) const override {
    if (!InMenu(a) || a.Now().busyMoving) return 0;
    auto& m = a.Feel();
    constexpr float kTiredByDay = 0.5f;
    if (Night(a) < 0.15f) return m.energy < kTiredByDay ? 0.5f * (kTiredByDay - m.energy) / kTiredByDay : 0.0f;
    return 0.45f * Night(a) + 0.35f * (1 - m.energy) - 0.1f;
  }
  void Begin(Actor& a) override {
    t = 0;
    byDay = Night(a) < 0.15f;
    step = "yawning";
    a.Loop(a.Now().posture == Posture::Seated ? "Sitting_Idle_Loop" : "Idle_Loop", 0.5f);
    a.HeadTilt(-10, Rng::Jitter(8), 2.4f);
    a.Face(Expression::HalfLidded, 0.9f, 0.6f);
  }
  Status Tick(Actor& a, float dt) override {
    t += dt;
    if (t > 0.5f && !opened) {
      opened = true;
      a.Face(Expression::Yawn, 1.0f, 1.6f);
      a.CloseEyes(1.5f);
    }
    if (t > 2.2f && !closed) {
      closed = true;
      a.Face(Expression::Relaxed, 0.6f, 2);
    }
    return t < 3.0f ? Status::Running : Status::Done;
  }
  void End(Actor&) override { opened = closed = false; }
  bool Interruptible() const override { return false; }
  LeaveIt ForYou(Actor const&) const override { return LeaveIt::Now; }
  float Cooldown() const override { return byDay ? 420 : 90; }

 private:
  float t = 0;
  bool opened = false, closed = false, byDay = false;
};
PALSABER_INTENTION(Yawn);

class Rearrange : public Intention {
 public:
  char const* Id() const override { return "move-chair"; }
  float Utility(Actor const& a) const override {
    if (!InMenu(a) || !Standing(a) || !a.HasAnim("Push_Loop")) return 0;
    auto& m = a.Feel();
    return 0.02f + 0.35f * m.boredom * m.energy + 0.15f * m.mischief - 0.3f * Tiredness(m.energy);
  }
  void Begin(Actor& a) override {
    a.MoveSeat();
    step = "moving the chair";
  }
  Status Tick(Actor& a, float) override {
    if (a.Moving()) return Status::Running;
    a.Feel().On(Feel::MovedChair, CurrentPersonality().mood);
    return Status::Done;
  }
  bool Interruptible() const override { return false; }
  LeaveIt ForYou(Actor const&) const override { return LeaveIt::Now; }
  float Cooldown() const override { return 150; }
};
PALSABER_INTENTION(Rearrange);
}
}
