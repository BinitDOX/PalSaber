#include <algorithm>
#include <cmath>
#include <string>

#include "Brain/HumShare.hpp"
#include "Brain/Intention.hpp"
#include "Npc/BodyMoments.hpp"
#include "Npc/Confetti.hpp"
#include "Npc/MenuLaser.hpp"
#include "Npc/Voice.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
using BodyMoments::Kind;

bool Calm(Actor const& a) {
  auto const& w = a.Now();
  return w.context == GameContext::Menu && !w.busyMoving && !a.Lying() && !a.HoldingHands() && !MenuLaser::ModalOpen() && w.sinceSongEnded > 20 &&
         Confetti::Waiting(15) == Confetti::Moment::None;
}

class Sneeze : public Intention {
 public:
  char const* Id() const override { return "sneeze"; }
  float Utility(Actor const& a) const override { return Calm(a) && BodyMoments::Due(Kind::Sneeze, HumShare::Clock()) ? 1.8f : 0; }
  void Begin(Actor& a) override {
    t = 0, jolted = 0;
    BodyMoments::Started(Kind::Sneeze, HumShare::Clock());
    twice = Rng::Chance(0.35f);
    inhale = Rng::Range(0.55f, 0.85f);
    second = inhale + Rng::Range(0.9f, 1.3f);
    end = (twice ? second : inhale) + 0.6f;
    Voice::Play(Voice::Sound::Sneeze);
    step = twice ? "sneezing (twice)" : "sneezing";
  }
  Status Tick(Actor& a, float dt) override {
    if (a.Now().context != GameContext::Menu) return Status::Done;
    t += dt;
    auto breathIn = [&](float from, float to) {
      if (t < from || t >= to) return;
      float k = (t - from) / (to - from);
      a.HeadTilt(-9 * k, 0, 0.15f);
      a.Face(Expression::Surprised, 0.25f + 0.35f * k, 0.2f);
      a.Lips(0.25f + 0.35f * k, 0);
    };
    breathIn(0, inhale);
    if (twice) breathIn(inhale + 0.45f, second);
    auto sneeze = [&](float at, int n) {
      if (t < at || jolted >= n) return;
      jolted = n;
      a.CloseEyes(0.35f);
      a.Face(Expression::Disgusted, 0.55f, 0.45f);
      a.Jolt(20, 9);
      a.HeadTilt(0, 0, 0);
      if (n == 2) Voice::Play(Voice::Sound::Sneeze);
    };
    sneeze(inhale, 1);
    if (twice) sneeze(second, 2);
    if (t >= end && !said) {
      said = true;
      bool looking = a.Now().sinceLookedAt < 2;
      static char const* const kLines[] = {"excuse me~", "ah... excuse me~", "ehehe... excuse me~"};
      std::string line = kLines[Rng::RangeInt(0, 2)];
      a.SayVoiced(line, line);
      a.LookAtPlayer(looking ? 2.5f : 0.8f);
      a.Face(Expression::Shy, looking ? 0.7f : 0.45f, 2.2f);
      if (looking) a.FacePart(FaceChannel::Mouth, Expression::Joy, 0.6f, 2), a.HeadTilt(6, Rng::Jitter(6), 1.4f);
    }
    return t < end + 2.2f ? Status::Running : Status::Done;
  }
  void End(Actor& a) override { said = false, a.HeadTilt(0, 0, 0); }
  bool Interruptible() const override { return false; }
  LeaveIt ForYou(Actor const&) const override { return LeaveIt::Soon; }
  float Cooldown() const override { return 60; }

 private:
  float t = 0, inhale = 0.7f, second = 1.8f, end = 2.4f;
  int jolted = 0;
  bool twice = false, said = false;
};
PALSABER_INTENTION(Sneeze);

class Hiccups : public Intention {
 public:
  char const* Id() const override { return "hiccups"; }
  float Utility(Actor const& a) const override {
    if (!Calm(a)) return 0;
    if (running) return 1.8f;
    return BodyMoments::Due(Kind::Hiccups, HumShare::Clock()) ? 1.8f : 0;
  }
  void Begin(Actor& a) override {
    t = 0, n = 0, running = true, held = false, sneaked = false;
    BodyMoments::Started(Kind::Hiccups, HumShare::Clock());
    spell = Rng::Range(45, 75);
    holdAt = spell * Rng::Range(0.6f, 0.75f);
    next = Rng::Range(0.3f, 1.0f);
    step = "hiccups";
  }
  Status Tick(Actor& a, float dt) override {
    if (a.Now().context != GameContext::Menu) return Status::Done;
    t += dt;
    if (t < holdAt) {
      if (t >= next) Hic(a), next = t + Rng::Range(3.5f, 8.0f);
      return Status::Running;
    }
    float holdFor = 7;
    if (!held) {
      held = true;
      a.Say("hold my breath...");
      a.CloseEyes(holdFor);
      a.Face(Expression::Pout, 0.45f, holdFor);
      sneakAt = Rng::Chance(0.35f) ? holdAt + Rng::Range(2.5f, 4.5f) : -1;
    }
    if (t < holdAt + holdFor) {
      a.HeadTilt(-7, 0, 0.2f);
      a.Lips(0, 0);
      if (sneakAt > 0 && t >= sneakAt && !sneaked) sneaked = true, Hic(a), a.Say("hic! ...aww");
      return Status::Running;
    }
    if (!done) {
      done = true;
      a.HeadTilt(0, 0, 0);
      a.SayVoiced("...they stopped! hehe~", "...they stopped! hehe~");
      a.Face(Expression::Joy, 0.75f, 2.2f);
    }
    return t < holdAt + holdFor + 2.2f ? Status::Running : Status::Done;
  }
  void End(Actor& a) override {
    running = false, done = false;
    a.HeadTilt(0, 0, 0);
  }
  float Cooldown() const override { return 60; }

 private:
  void Hic(Actor& a) {
    n++;
    a.Jolt(7, 3.5f);
    Voice::Play(Voice::Sound::Hiccup);
    a.Say(n == 2 ? "hic! ...ehehe" : "hic!");
    a.FaceMicro(MicroKind::BrowFlash, 0.8f);
    a.Face(Expression::Shy, 0.4f, 1.8f);
  }
  mutable bool running = false;
  float t = 0, spell = 60, holdAt = 40, next = 1, sneakAt = -1;
  int n = 0;
  bool held = false, sneaked = false, done = false;
};
PALSABER_INTENTION(Hiccups);
}
}
