#include <algorithm>
#include <chrono>

#include "Core/PrivateLog.hpp"
#include "Brain/Remind.hpp"
#include "Brain/Intention.hpp"
#include "Brain/Personality.hpp"
#include "Brain/Reunion.hpp"
#include "Config.hpp"
#include "Core/Journal.hpp"
#include "Core/Memory.hpp"
#include "Core/Rhythm.hpp"
#include "Npc/HandHaptics.hpp"
#include "Npc/Photos.hpp"
#include "Npc/ReunionPose.hpp"
#include "Npc/SaberPlayDriver.hpp"
#include "Npc/Voice.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
using namespace M;
using Reunion::Kind;

enum class Stage { Unplanned, Waiting, Done };
Stage stage = Stage::Unplanned;
Reunion::Plan plan;
std::chrono::steady_clock::time_point plannedAt;
float seekAfter = 7;
float Since() { return std::chrono::duration<float>(std::chrono::steady_clock::now() - plannedAt).count(); }
bool morning = false;
float Since0() {
  static auto first = std::chrono::steady_clock::now();
  return std::chrono::duration<float>(std::chrono::steady_clock::now() - first).count();
}
void MorningPlan(bool m) {
  morning = m;
  if (!m) return;
  if (plan.kind == Kind::None) plan.kind = Kind::Nod, plan.notice = Rng::Range(0.8f, 2.0f);
  if (!plan.pout && plan.kind != Kind::FirstHello) plan.line = 4;
}

template <size_t N>
char const* Pick(char const* const (&lines)[N]) {
  return lines[Rng::RangeInt(0, (int)N - 1)];
}
constexpr char const* kWelcome[] = {"welcome back!", "oh! welcome back~", "hey, welcome back!", "welcome back, hehe"};
constexpr char const* kMissed[] = {"I missed you!", "missed you~!", "there you are! I missed you!"};
constexpr char const* kWhere[] = {"where were you?!", "hey! where were you?!", "where were you all this time?!"};
constexpr char const* kRelief[] = {"I missed you...", "...don't go so long again, okay?", "hehe... you're back", "I missed you so much..."};
constexpr char const* kHello[] = {"h-hi...", "hi!", "h-hello..."};
constexpr char const* kMorning[] = {"mm... good morning~", "good morning~", "g'morning... hehe", "good morning! *yawn*"};

float YawTo(V3 from, V3 to) { return std::atan2(to.x - from.x, to.z - from.z) * RAD; }

class Greet : public Intention {
 public:
  char const* Id() const override { return "greet"; }
  float Utility(Actor const& a) const override {
    if (stage == Stage::Done || a.Now().context != GameContext::Menu) return 0;
    if (stage == Stage::Unplanned) {
      int64_t away = Memory::AwaySeconds();
      if (away == -2) return 0;
      if (!Memory::Met(getPluginConfig().Character.GetValue())) {
        stage = Stage::Done;
        return 0;
      }
      if (away == -3) away = 6 * 3600;
      if (!Rhythm::Ready() && Since0() < 6) return 0;
      auto const& persona = CurrentPersonality();
      auto& m = a.Feel();
      Reunion::Who w;
      w.affection = m.affection, w.sociability = persona.mood.sociability, w.shyness = persona.shyness, w.valence = m.valence, w.energy = m.energy,
      w.night = a.Now().nightFactor, w.huggedLast = Memory::HuggedLastTime();
      plan = Reunion::Make((double)away, w);
      if (plan.kind == Kind::FirstHello) plan.kind = Kind::Wave;
      if (plan.kind != Kind::None) Memory::GreetingHug(false);
      MorningPlan(Rhythm::MorningNow());
      stage = plan.kind == Kind::None ? Stage::Done : Stage::Waiting;
      plannedAt = std::chrono::steady_clock::now();
      seekAfter = Rng::Range(5, 9);
      Journal::Event("greeting_planned", {Journal::F("kind", Reunion::Name(plan.kind)), Journal::F("away_h", plan.hours),
                                          Journal::F("affection", m.affection), Journal::F("morning", morning)});
      Journal::Note("greeting", Reunion::Name(plan.kind));
      if (stage == Stage::Done) return 0;
    }
    float t = Since();
    if (t > 150) {
      stage = Stage::Done;
      Journal::Event("greeting", {Journal::F("kind", Reunion::Name(plan.kind)), Journal::F("done", "dropped")});
      return 0;
    }
    if (a.Now().busyMoving) return 0;
    bool big = plan.kind >= Kind::ComeOver && plan.kind != Kind::FirstHello;
    bool noticed = a.Now().sinceLookedAt < 1.5f || (big && t > seekAfter);
    if (!noticed || t < 1.5f) return 0;
    return 6;
  }

  void Begin(Actor& a) override {
    stage = Stage::Done;
    phase = Phase::Notice, t = 0, total = 0, said = false, stretched = false;
    walker = dynamic_cast<SaberPlayDriver::Walker*>(&a);
    a.LookAtPlayer(plan.notice + 1);
    step = "noticed player";
    Journal::Event("greeting", {Journal::F("kind", Reunion::Name(plan.kind)), Journal::F("away_h", plan.hours), Journal::F("hug", plan.hug),
                                Journal::F("pout", plan.pout), Journal::F("run", plan.run), Journal::F("tears", plan.tears), Journal::F("morning", morning)});
    if (plan.kind >= Kind::RunOver && plan.kind != Kind::FirstHello) a.Face(Expression::Surprised, 0.8f, plan.notice + 0.3f);
  }

  Status Tick(Actor& a, float dt) override {
    t += dt, total += dt;
    if (a.Now().context != GameContext::Menu || total > 40) return Status::Done;
    V3 head = a.PlayerHead();
    switch (phase) {
      case Phase::Notice:
        a.LookAtPlayer(0.5f);
        if (t < plan.notice) return Status::Running;
        if (morning && !stretched) return Stretch(a);
        return GreetNow(a, head);
      case Phase::Stretch: {
        float k = std::min({1.0f, t / 0.5f, std::max(0.0f, (2.3f - t) / 0.5f)});
        ReunionPose::Stretch(k);
        if (t > 1.8f && t - dt <= 1.8f) a.LookAtPlayer(1.5f), a.Face(Expression::HalfLidded, 0.5f, 4);
        if (t < 2.4f) return Status::Running;
        a.Face(Expression::Joy, 0.5f, 3);
        return GreetNow(a, head);
      }
      case Phase::Rise:
        a.LookAtPlayer(0.5f);
        if (a.Moving() && t < 6) return Status::Running;
        return Approach(a, head);
      case Phase::Walk: {
        a.LookAtPlayer(0.4f);
        if (a.Moving() && t < 12) return Status::Running;
        if (plan.pout) return Pout(a);
        return Close(a, head);
      }
      case Phase::Pout:
        ReunionPose::HandsOnHips(1);
        a.LookAtPlayer(0.4f);
        if (t < plan.poutSeconds) return Status::Running;
        a.Face(plan.tears ? Expression::Cry : Expression::Sad, 0.6f, 1.5f);
        return Close(a, head);
      case Phase::Close:
        a.LookAtPlayer(0.4f);
        if (a.Moving() && t < 3) return Status::Running;
        if (!plan.hug) return Hello(a);
      {
        a.Face(plan.tears ? Expression::Cry : Expression::Joy, plan.tears ? 0.7f : 0.9f, plan.hugSeconds + 1);
        a.CloseEyes(plan.hugSeconds * 0.9f);
        V3 seen, fwd;
        Photos::YourHead(seen, fwd);
        bool backRight = ReunionPose::BackArmRight(head, fwd, a.Position());
        a.HeadTilt(8, (backRight ? -1.0f : 1.0f) * Rng::Range(9, 14), plan.hugSeconds);
        buzz = 0;
        Memory::GreetingHug(true);
        return Go(Phase::Hug, "hugging player");
      }
      case Phase::Hug:
        ReunionPose::Hug(1);
        if ((buzz -= dt) <= 0 && t > 0.25f && t < plan.hugSeconds - 0.2f) {
          buzz = Rng::Range(0.32f, 0.45f);
          HandHaptics::Tap(0, false), HandHaptics::Tap(1, false);
        }
        a.LookAt(add(head, v3(0, -0.25f, 0)), 0.3f);
        if (t < plan.hugSeconds && len(flat(sub(head, a.Position()))) < 0.62f) return Status::Running;
        a.Face(Expression::Joy, 0.8f, 3);
        if (Rng::Chance(plan.kind == Kind::Emotional ? 0.9f : 0.6f)) a.Say(Pick(kRelief));
        a.WalkStraightTo(ReunionPose::HugSpot(head, Forward(), a.Position(), 0.7f, 75), YawTo(a.Position(), head), 0.45f);
        return Go(Phase::After, "after the hug");
      case Phase::Hello:
      case Phase::After:
        a.LookAtPlayer(0.4f);
        return t < 2.2f ? Status::Running : Status::Done;
    }
    return Status::Done;
  }

  void End(Actor& a) override {
    Journal::Event("greeting_done", {Journal::F("kind", Reunion::Name(plan.kind)), Journal::F("reached", PhaseName()), Journal::F("s", total)});
    Journal::MoodNow("greeting", a.Feel());
    if (plan.kind != Kind::None && phase != Phase::Notice) Remind::Greeted();
    if (phase == Phase::Walk || phase == Phase::Close) a.WalkTo(a.Position(), YawTo(a.Position(), a.PlayerHead()));
  }
  bool Interruptible() const override { return phase == Phase::Notice; }
  LeaveIt ForYou(Actor const&) const override {
    return phase == Phase::Stretch || phase == Phase::Hug ? LeaveIt::Soon : LeaveIt::Now;
  }
  float Cooldown() const override { return 1e6f; }

 private:
  enum class Phase { Notice, Rise, Walk, Pout, Close, Hug, Hello, After, Stretch };
  Status Go(Phase p, char const* what) {
    phase = p, t = 0, step = what;
    return Status::Running;
  }
  char const* PhaseName() const {
    static constexpr char const* kNames[] = {"notice", "rise", "walk", "pout", "close", "hug", "hello", "after", "stretch"};
    return kNames[(int)phase];
  }
  void Line(Actor& a) {
    if (said) return;
    said = true;
    switch (plan.line) {
      case 1: a.Say(Pick(kWelcome)); break;
      case 2: a.Say(Pick(kMissed)); break;
      case 3: a.Say(Pick(kWhere)); break;
      case 4: a.Say(Pick(kMorning)); break;
      default: break;
    }
  }
  Status GreetNow(Actor& a, V3 head) {
    if (plan.kind == Kind::Nod) return Nod(a);
    if (plan.kind == Kind::Wave || plan.kind == Kind::FirstHello) return WaveHere(a);
    if (a.Now().posture == Posture::Seated) {
      a.StandUp();
      return Go(Phase::Rise, "getting up");
    }
    return Approach(a, head);
  }
  Status Stretch(Actor& a) {
    stretched = true;
    a.Face(Expression::Yawn, 0.9f, 1.9f);
    a.CloseEyes(1.6f);
    a.HeadTilt(-12, Rng::Jitter(5), 2.0f);
    Voice::Play(Voice::Sound::Yawn);
    return Go(Phase::Stretch, "morning stretch");
  }
  Status Nod(Actor& a) {
    a.Face(Expression::Joy, 0.55f, 2);
    a.HeadTilt(13, 0, 0.35f);
    if (plan.line) Line(a);
    return Go(Phase::After, "a nod");
  }
  Status WaveHere(Actor& a) {
    bool shy = plan.kind == Kind::FirstHello || Rng::Chance(CurrentPersonality().shyness);
    float len = Rng::Range(1.3f, 2.2f) * (shy ? 0.7f : 1.0f);
    ReunionPose::Wave(len);
    a.Face(shy ? Expression::Shy : Expression::Joy, shy ? 0.6f : 0.85f, len + 0.5f);
    if (plan.kind == Kind::FirstHello) a.Say(Pick(kHello));
    else Line(a);
    return Go(Phase::After, "a wave");
  }
  Status Approach(Actor& a, V3 head) {
    V3 her = a.Position();
    V3 spot = ReunionPose::HugSpot(head, Forward(), her, plan.hug ? 0.75f : 0.85f, 70);
    float yaw = YawTo(spot, head);
    a.Face(plan.pout ? Expression::Angry : Expression::Joy, plan.pout ? 0.5f : 0.8f, 6);
    if (walker && plan.run) walker->StepToSpot(spot, yaw, 0.5f, 2.1f);
    else if (walker) walker->WalkToSpot(spot, yaw, 0.5f);
    else a.WalkTo(spot, yaw);
    if (plan.kind == Kind::ComeOver && !plan.pout && Rng::Chance(0.5f)) ReunionPose::Wave(Rng::Range(1.0f, 1.6f));
    return Go(Phase::Walk, plan.run ? "running over" : "coming over");
  }
  Status Pout(Actor& a) {
    a.Face(Expression::Angry, 0.6f, plan.poutSeconds + 0.4f);
    a.HeadTilt(-4, Rng::Chance(0.5f) ? 8 : -8, plan.poutSeconds);
    Line(a);
    return Go(Phase::Pout, "pouting");
  }
  Status Close(Actor& a, V3 head) {
    if (!plan.pout) Line(a);
    if (plan.hug) a.WalkStraightTo(ReunionPose::HugSpot(head, Forward(), a.Position(), 0.34f, 80), YawTo(a.Position(), head), 0.55f);
    else if (plan.kind == Kind::ComeOver) ReunionPose::Wave(Rng::Range(1.2f, 2.0f)), a.Face(Expression::Joy, 0.9f, 3);
    return Go(Phase::Close, plan.hug ? "starting the hug" : "greeting");
  }
  Status Hello(Actor& a) { return Go(Phase::Hello, "saying hello"); }
  static V3 Forward() {
    V3 seen, fwd;
    Photos::YourHead(seen, fwd);
    return fwd;
  }

  Phase phase = Phase::Notice;
  float t = 0, total = 0, buzz = 0;
  bool said = false, stretched = false;
  SaberPlayDriver::Walker* walker = nullptr;
};
PALSABER_INTENTION(Greet);
}
}
