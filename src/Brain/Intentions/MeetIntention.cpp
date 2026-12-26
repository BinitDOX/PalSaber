#include <algorithm>
#include <cmath>

#include "Brain/FirstMeeting.hpp"
#include "Brain/HumShare.hpp"
#include "Brain/Intention.hpp"
#include "Brain/Personality.hpp"
#include "Brain/Remind.hpp"
#include "Config.hpp"
#include "Core/Journal.hpp"
#include "Core/Memory.hpp"
#include "Npc/HandOver.hpp"
#include "Npc/HighFive.hpp"
#include "Npc/ReunionPose.hpp"
#include "Npc/SaberPlayDriver.hpp"
#include "Npc/Voice.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
using namespace M;
using FirstMeeting::Kind;
using FirstMeeting::Say;
using FirstMeeting::Tone;
using Drv = SaberPlayDriver::Walker;

constexpr float kFriendly = 1.25f, kNear = 0.85f, kAngle = 62;
constexpr float kCalm = 6, kSeek = 14;
constexpr float kPalm = 5;

double menuSince = -1;
std::string cutFor;
int cuts = 0;

std::string Model() { return getPluginConfig().Character.GetValue(); }
float YawTo(V3 from, V3 to) { return std::atan2(to.x - from.x, to.z - from.z) * RAD; }

Kind Due(Actor const& a) {
  if (Memory::AwaySeconds() == -2) return Kind::None;
  std::string m = Model();
  return FirstMeeting::Which(FirstMeeting::Now().newPlayer, Memory::Met(m), Memory::MetAnybody(), cutFor == m, a.Now().songEndCount > 0);
}

class Meet : public Intention {
 public:
  char const* Id() const override { return "meet"; }
  float Utility(Actor const& a) const override {
    auto const& w = a.Now();
    if (w.context != GameContext::Menu) return menuSince = -1, 0.0f;
    double now = HumShare::Clock();
    if (menuSince < 0) menuSince = now;
    if (w.busyMoving || a.Lying()) return 0;
    Kind k = Due(a);
    if (k == Kind::None) return 0;
    if (now - menuSince < kCalm || w.sinceSongEnded < kCalm) return 0;
    if (w.sinceLookedAt > 1.5f && !(k == Kind::Full && now - menuSince > kSeek)) return 0;
    return 5.5f;
  }

  void Begin(Actor& a) override {
    kind = Due(a);
    model = Model(), who = FirstMeeting::Of(model);
    walker = dynamic_cast<Drv*>(&a);
    t = 0, total = 0, named = false, slapped = false, palm = false;
    phase = Phase::Notice;
    step = "noticed player";
    a.LookAtPlayer(3);
    if (kind == Kind::Full) {
      a.HeadTilt(0, Rng::Chance(0.5f) ? 10.0f : -10.0f, 1.4f);
      a.Face(Expression::Surprised, 0.25f, 1.2f);
      a.FaceMicro(MicroKind::BrowFlash, 0.8f);
      a.SayWithSound("hm?", (int)Voice::Sound::Hm);
    }
    Journal::Event("meeting", {Journal::F("kind", FirstMeeting::NameOf(kind))});
  }

  Status Tick(Actor& a, float dt) override {
    t += dt, total += dt;
    if (a.Now().context != GameContext::Menu || total > 45 || kind == Kind::None) return Status::Done;
    a.LookAtPlayer(0.5f);
    V3 head = a.PlayerHead();
    switch (phase) {
      case Phase::Notice:
        if (t < (kind == Kind::Full ? 1.7f : 0.8f)) return Status::Running;
        if (kind != Kind::Full) return Hello(a);
        if (a.Now().posture == Posture::Seated) {
          a.StandUp();
          return Go(Phase::Rise, "getting up");
        }
        return Walk(a, head);
      case Phase::Rise:
        if (a.Moving() && t < 6) return Status::Running;
        return Walk(a, head);
      case Phase::Walk:
        if (a.Moving() && t < 12) return Status::Running;
        return Hello(a);
      case Phase::Hello:
        if (t < (kind == Kind::Full ? 2.4f : 3.4f)) return Status::Running;
        if (kind != Kind::Full) return Status::Done;
        SayName(a);
        a.HeadTilt(who.tone == Tone::Dry ? 7 : 11, 0, 0.8f);
        return Go(Phase::Name, "saying the name");
      case Phase::Name:
        if (t < 2.7f) return Status::Running;
        return Closer(a, head);
      case Phase::Closer:
        if (a.Moving() && t < 3) return Status::Running;
        return Palm(a, head);
      case Phase::Palm: {
        float strength;
        bool ten = false;
        if (HighFive::TakeHit(strength, &ten)) return Slapped(a, strength);
        if (!HighFive::Up()) return palm = false, Go(Phase::After, "after the meeting");
        if (t < kPalm || HighFive::Deciding()) return Status::Running;
        HighFive::Lower(1.2f), palm = false;
        a.Face(Expression::Relaxed, 0.7f, 2.5f);
        if (who.tone == Tone::Dry) a.HeadTilt(8, 0, 0.6f);
        return Go(Phase::After, "after the meeting");
      }
      case Phase::After: return t < 2.0f ? Status::Running : Status::Done;
    }
    return Status::Done;
  }

  void End(Actor& a) override {
    if (palm) HighFive::Cancel(), palm = false;
    if (phase == Phase::Walk || phase == Phase::Closer) a.StopHere();
    if (named) Remind::Greeted();
    Journal::Event("meeting_done", {Journal::F("kind", FirstMeeting::NameOf(kind)), Journal::F("name", named), Journal::F("five", slapped), Journal::F("s", total)});
    if (debug || kind == Kind::None) return;
    if (named) {
      cutFor.clear();
    } else if (++cuts > 3) {
      Memory::SetMet(model);
    } else {
      cutFor = model;
    }
  }
  bool Interruptible() const override { return false; }
  LeaveIt ForYou(Actor const&) const override { return LeaveIt::Now; }
  float Cooldown() const override { return 8; }

 private:
  enum class Phase { Notice, Rise, Walk, Hello, Name, Closer, Palm, After };
  Status Go(Phase p, char const* what) {
    phase = p, t = 0, step = what;
    return Status::Running;
  }
  static float Away(Actor& a, V3 head) { return len(flat(sub(a.Position(), head))); }

  Status Walk(Actor& a, V3 head) {
    V3 her = a.Position(), spot = ReunionPose::HugSpot(head, v3(0, 0, 1), her, kFriendly, kAngle);
    a.Face(Expression::Joy, 0.45f, 8);
    if (walker) walker->WalkToSpot(spot, YawTo(spot, head), 0.5f);
    else a.WalkTo(spot, YawTo(spot, head));
    return Go(Phase::Walk, "coming over");
  }
  Status Hello(Actor& a) {
    bool dry = who.tone == Tone::Dry;
    ReunionPose::Wave(dry ? 1.2f : 1.8f, dry ? 0.65f : 1.0f);
    a.Face(Expression::Joy, dry ? 0.45f : 0.85f, 3);
    if (kind == Kind::Full) SayIt(a, Say::Hello);
    else SayName(a);
    return Go(Phase::Hello, "a wave");
  }
  void SayIt(Actor& a, Say what) {
    int clip = 0;
    std::string line = FirstMeeting::Line(who, what, &clip);
    a.SayWithSound(line, clip ? (int)Voice::Sound::Hello1 + clip - 1 : (int)Voice::Sound::Giggle);
  }
  void SayName(Actor& a) {
    named = true;
    a.Face(Expression::Joy, who.tone == Tone::Dry ? 0.4f : 0.8f, 3);
    SayIt(a, kind == Kind::Full ? Say::Name : kind == Kind::After ? Say::AfterSong : Say::Short);
    Memory::SetMet(model);
  }
  Status Closer(Actor& a, V3 head) {
    float d = Away(a, head);
    bool busy = SaberPlayDriver::ArmBusy() || HandOver::ArmBusy() || HandOver::HasPending();
    if (busy || d > 2.0f || a.Now().posture != Posture::Standing) return Go(Phase::After, "after the meeting");
    if (d > kNear + 0.05f) {
      V3 to = norm(flat(sub(head, a.Position())));
      a.WalkStraightTo(add(flat(a.Position()), mul(to, d - kNear)), std::atan2(to.x, to.z) * RAD, 0.5f);
    }
    return Go(Phase::Closer, "half a step closer");
  }
  Status Palm(Actor& a, V3 head) {
    float d = Away(a, head);
    if (d > 1.2f || d < 0.4f) return Go(Phase::After, "after the meeting");
    HighFive::Raise(true), palm = true;
    a.Face(Expression::Joy, who.tone == Tone::Dry ? 0.45f : 0.8f, kPalm + 1);
    a.Say(FirstMeeting::Line(who, Say::Five));
    return Go(Phase::Palm, "palm up");
  }
  Status Slapped(Actor& a, float strength) {
    slapped = true, palm = false;
    auto const& persona = CurrentPersonality().mood;
    a.Feel().On(Feel::HighFive, persona);
    a.Feel().On(Feel::HighFiveHard, persona, strength);
    a.Face(Expression::Joy, who.tone == Tone::Dry ? 0.7f : 1.0f, 2.5f);
    a.FaceMicro(MicroKind::BrowFlash, 1.0f);
    a.SayWithSound(FirstMeeting::Line(who, Say::Slapped), (int)Voice::Sound::Five);
    return Go(Phase::After, "high five");
  }

  Kind kind = Kind::None;
  FirstMeeting::Who who;
  std::string model;
  Phase phase = Phase::Notice;
  float t = 0, total = 0;
  static constexpr bool debug = false;
  bool named = false, slapped = false, palm = false;
  Drv* walker = nullptr;
};
PALSABER_INTENTION(Meet);
}

}
