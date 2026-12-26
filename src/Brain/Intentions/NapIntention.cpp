#include <algorithm>
#include <cmath>

#include "Core/PrivateLog.hpp"
#include "Brain/Intention.hpp"
#include "Brain/NapWish.hpp"
#include "Brain/Personality.hpp"
#include "Brain/Tired.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
using namespace M;
float FromYou(Actor const& a) { return len(flat(sub(a.PlayerHead(), a.Position()))); }

class NapOnSofa : public Intention {
 public:
  char const* Id() const override { return "nap"; }
  float Utility(Actor const& a) const override {
    auto& w = a.Now();
    if (w.context != GameContext::Menu || w.busyMoving || !a.HasSofa() || !a.HasAnim("Nap_Loop")) return 0;
    if (w.musicPlaying || FromYou(a) < 1.6f) return 0;
    return NapWish::Of(a.Feel().energy, w.sinceNudge, w.sinceLookedAt, w.sinceSongEnded);
  }
  float Cooldown() const override { return 600; }
  bool Interruptible() const override { return false; }
  LeaveIt ForYou(Actor const& a) const override { return a.Lying() ? LeaveIt::Own : LeaveIt::Now; }

  void Begin(Actor& a) override {
    energyBefore = a.Feel().energy;
    nudges = a.Now().nudges;
    tries = 0;
    music = 0;
    GoToSofa(a);
  }

  Status Tick(Actor& a, float dt) override {
    if (a.Now().context != GameContext::Menu) return Status::Done;
    t += dt;
    switch (phase) {
      case Phase::ToSofa:
        if (a.Moving()) break;
        if (a.OnSofa()) StartDozing(a);
        else if (tries++ > 3) return Status::Done;
        else GoToSofa(a);
        break;

      case Phase::Dozing: {
        if (auto why = Disturbed(a, dt)) {
          a.CloseEyes(0);
          a.Face(Expression::Surprised, 0.35f, 1.0f);
          a.LookAtPlayer(2);
          return Status::Done;
        }
        Doze(a, dt);
        break;
      }

      case Phase::LyingDown:
      case Phase::Asleep: {
        a.CloseEyes(0.5f);
        if (phase == Phase::LyingDown && !a.Moving()) {
          Enter(Phase::Asleep, "asleep");
          a.Say("zzz...");
          sleep = debug ? 90 : Rng::Range(90, 240) * (1 + a.Now().nightFactor);
        }
        auto why = Disturbed(a, dt);
        if (!why && phase == Phase::Asleep && t > sleep) why = "slept enough";
        if (!why) break;
        byYou = t <= sleep || phase == Phase::LyingDown;
        Enter(Phase::Stirring, "waking up");
        a.Face(Expression::Sleepy, 0.8f, 0);
        a.Say(byYou ? "mm...?" : "nnh...");
        break;
      }

      case Phase::Stirring:
        if (t < 0.5f || (t > 0.8f && t < 1.1f)) a.CloseEyes(0.1f);
        if (t < (byYou ? 1.2f : 2.2f)) break;
        a.SitUp();
        Enter(Phase::SittingUp, "sitting up");
        break;

      case Phase::SittingUp:
        if (a.Moving()) break;
        stretches = Rng::Chance(byYou ? 0.35f : 0.75f);
        a.Once(stretches ? "Nap_Stretch" : "Nap_RubEyes", 0.3f);
        if (stretches) {
          a.Face(Expression::Yawn, 0.9f, 2.0f);
          a.CloseEyes(1.9f);
        } else {
          a.CloseEyes(2.2f);
        }
        Enter(Phase::RubbingEyes, stretches ? "stretching" : "rubbing eyes");
        break;

      case Phase::RubbingEyes:
        if (!a.OnceDone() && t < 5) break;
        a.Face(byYou ? Expression::Joy : Expression::Relaxed, 0.45f, 3);
        a.FacePart(FaceChannel::Eyes, Expression::HalfLidded, 0.5f, 3);
        a.LookAtPlayer(3);
        a.Say(byYou ? (Rng::Chance(0.5f) ? "mm... hi" : "I wasn't sleeping~") : "good nap...");
        Enter(Phase::Awake, "still sleepy");
        break;

      case Phase::Awake:
        if (t > 3) return Status::Done;
        break;
    }
    return Status::Running;
  }

  void End(Actor& a) override {
    a.CloseEyes(0);
    if (phase != Phase::Awake && phase != Phase::ToSofa) a.Face(Expression::Relaxed, 0.4f, 1.5f);
    if (a.Lying()) a.SitUp();
    a.Feel().On(Feel::WokeUp, CurrentPersonality().mood);
    Tired::NapEnded(a, energyBefore);
  }

 private:
  enum class Phase { ToSofa, Dozing, LyingDown, Asleep, Stirring, SittingUp, RubbingEyes, Awake };
  void Enter(Phase p, char const* what) {
    phase = p;
    step = what;
    t = 0;
  }

  void GoToSofa(Actor& a) {
    Enter(Phase::ToSofa, "going to the sofa");
    if (a.OnSofa()) return;
    if (a.Now().posture == Posture::Seated) a.StandUp();
    else a.WalkToSofaAndSit();
  }

  void StartDozing(Actor& a) {
    Enter(Phase::Dozing, "dozing off");
    a.Loop("Sitting_Idle_Loop", 0.5f);
    a.Face(Expression::Sleepy, 0.35f, 0);
    nodsLeft = debug ? 2 : a.Now().nightFactor > 0.3f ? Rng::RangeInt(3, 5) : Rng::RangeInt(1, 2);
    fromYou = FromYou(a);
    NextNod();
  }
  void NextNod() {
    nod = 0;
    sink = Rng::Range(3.0f, 5.5f);
    hold = Rng::Range(0.3f, 1.2f);
    rest = Rng::Range(1.2f, 3.0f);
    roll = Rng::Jitter(7);
  }
  void Doze(Actor& a, float dt) {
    nod += dt;
    V3 ahead = lerp(a.Position(), a.PlayerHead(), 0.45f);
    ahead.y = 0.8f;
    a.LookAt(ahead, 0.5f);
    if (nod < sink + hold) {
      float k = smoothstep(nod / sink);
      a.HeadTilt(20 * k, roll * k, 0.2f);
      if (k > 0.45f) a.CloseEyes(0.1f);
      return;
    }
    if (nodsLeft > 1) {
      if (nod - dt < sink + hold) {
        a.Face(Expression::Sleepy, std::min(0.75f, 0.35f + 0.1f * ++nodded), 0);
        a.FaceMicro(MicroKind::BrowFlash, 0.5f);
      }
      if (nod < sink + hold + rest) return;
      nodsLeft--;
      return NextNod();
    }
    nodded = 0;
    a.LieDown();
    if (!a.Lying()) return;
    a.Face(Expression::Sleepy, 0.6f, 0);
    Enter(Phase::LyingDown, "lying down");
  }

  char const* Disturbed(Actor& a, float dt) {
    auto& w = a.Now();
    if (w.nudges != nudges) {
      nudges = w.nudges;
      return w.nudge;
    }
    music = w.musicPlaying ? music + dt : 0;
    if (music > 3) return "music";
    float d = FromYou(a);
    if (d < std::min(1.6f, fromYou - 0.3f) || d < fromYou - 0.9f) return "player came close";
    fromYou = std::max(fromYou, d);
    return nullptr;
  }

  Phase phase = Phase::ToSofa;
  float t = 0, sleep = 0, music = 0, fromYou = 0, energyBefore = 0;
  float nod = 0, sink = 4, hold = 1, rest = 2, roll = 0;
  int nodsLeft = 0, nodded = 0, nudges = 0, tries = 0;
  static constexpr bool debug = false;
  bool byYou = false, stretches = false;
};
PALSABER_INTENTION(NapOnSofa);
}

namespace Nap {
}
}
