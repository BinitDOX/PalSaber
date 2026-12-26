#include <algorithm>
#include <cmath>
#include <string>

#include "Core/PrivateLog.hpp"
#include "Brain/Hunger.hpp"
#include "Brain/Intention.hpp"
#include "Brain/Personality.hpp"
#include "Brain/Tired.hpp"
#include "Core/Journal.hpp"
#include "Npc/Snack.hpp"
#include "Npc/SnackBite.hpp"
#include "Npc/Voice.hpp"
#include "UnityEngine/Time.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
using namespace M;
using Snack::Kind;
using S = Voice::Sound;
float Now() { return UnityEngine::Time::get_realtimeSinceStartup(); }

Hunger::State hunger{Rng::Range(0.2f, 0.5f)};
int wish = 0;
int wishKind = -1;
Kind lastKind = Kind::Count;
constexpr float kLow = 0.38f;
float LowWish(float energy) {
  if (energy >= kLow) return 0;
  return Tired::RestWish() > 0 ? 1.0f : std::clamp((kLow - energy) / 0.15f, 0.0f, 1.0f);
}

Kind PickKind(Mood const& m) {
  std::string id = CurrentPersonality().id;
  float w[4] = {
      0.6f + 0.8f * m.valence + 0.4f * m.arousal,
      0.4f + 0.9f * m.mischief + 0.6f * m.boredom,
      0.5f + 0.9f * m.affection,
      0.5f + 0.9f * (1 - m.energy) + (hunger.level > 0.8f ? 0.6f : 0),
  };
  if (id == "cheerful") w[0] *= 1.4f;
  if (id == "gremlin") w[1] *= 1.6f;
  if (id == "shy") w[2] *= 1.4f;
  if (id == "sleepy") w[3] *= 1.5f;
  if (lastKind != Kind::Count) w[(int)lastKind] = 0;
  float sum = w[0] + w[1] + w[2] + w[3], r = Rng::Range(0.0f, sum);
  for (int i = 0; i < 4; i++)
    if ((r -= w[i]) <= 0) return (Kind)i;
  return Kind::Cookie;
}

class SnackTime : public Intention {
 public:
  char const* Id() const override { return "snack"; }
  float Utility(Actor const& a) const override {
    hunger.Tick(Now(), a.Feel().energy);
    auto const& w = a.Now();
    if (w.context != GameContext::Menu || w.busyMoving || a.Lying() || a.HoldingHands() || w.sinceSongEnded < 12) return 0;
    if (wish) return 5;
    if (Snack::Holder() >= 0) return 0;
    float low = LowWish(a.Feel().energy), want = std::max(hunger.Wish(), low);
    if (want <= 0) return 0;
    return 0.12f + 0.35f * want + 0.05f * a.Feel().boredom + 0.45f * low;
  }
  float Cooldown() const override { return 480; }
  bool Interruptible() const override { return false; }
  LeaveIt ForYou(Actor const&) const override {
    if (Snack::Holder() >= 0 || Snack::ReachingFor(0) || Snack::ReachingFor(1)) return LeaveIt::Busy;
    return kind != Kind::Chips && (phase == Phase::After || phase == Phase::Pout) ? LeaveIt::Now : LeaveIt::Soon;
  }
  void WrapUp(Actor& a) override {
    if (phase == Phase::After || phase == Phase::Pout) handAt = Side();
    from = handAt;
    if (a.Moving()) a.StopHere();
    Enter(Phase::Down);
    outcome = "you called her";
  }

  void Begin(Actor& a) override {
    done = false;
    auto const& m = a.Feel();
    kind = wish && wishKind >= 0 ? (Kind)wishKind : PickKind(m), lastKind = kind, wishKind = -1;
    offered = false, outcome = "alone", t = 0, bitesTaken = fedBites = 0, sawYou = 0, hadBite = false;
    offerAt = wish == 2 ? 1 : wish == 1 ? -1 : (Rng::Chance(0.25f + 0.45f * m.affection) ? Rng::RangeInt(1, 2) : -1);
    wish = 0;
    Snack::Start(kind), Snack::Hold(kind), bitesInAll = std::max(1, Snack::BitesLeft());
    if (a.Now().posture == Posture::Standing && !a.Moving()) a.LookAt(Ahead(a, 0.9f, 0.4f), 0.8f);
    a.Face(Expression::Joy, 0.6f, 2);
    if (!Voice::Play(S::Snack)) Voice::Play(S::Hum);
    static char const* const kOut[] = {"snack time~", "hehe, snack time!", "i'm a little hungry~", "mm, a little snack~"};
    a.Say(kOut[Rng::RangeInt(0, 3)]);
    Enter(Phase::Out);
  }

  Status Tick(Actor& a, float dt) override {
    if (a.Now().context != GameContext::Menu || a.HoldingHands()) return Status::Done;
    t += dt;
    bool chips = kind == Kind::Chips;
    bool gone = !chips && (phase == Phase::After || phase == Phase::Pout || (phase == Phase::Taken && Snack::Holder() < 0));
    if (phase == Phase::Down) return PutDown(a, chips);
    if (chips || (Snack::Holder() < 0 && !gone)) Snack::Hold(kind);
    if (chips) a.MoveHand(false, Bag(), 1, 1);
    switch (phase) {
      case Phase::Out: {
        float u = smoothstep(std::min(1.0f, t / 0.7f));
        Hand(a, lerp(Side(), Chest(), u), 1, 0.7f);
        if (t > 0.35f) LookAtSnack(a);
        if (t > 0.75f) StartEating();
        break;
      }
      case Phase::Eat: Eat(a, chips); if (t > bite.Length()) return NextBite(a); break;
      case Phase::Come:
        Hand(a, Chest(), 1, 0.7f);
        if (a.Moving() && t < 8) break;
        if (!InReach(a)) {
          offerAt = -1;
          return NextBite(a);
        }
        HoldOut(a);
        break;
      case Phase::Offer: {
        float u = smoothstep(std::min(1.0f, t / 0.7f));
        Hand(a, lerp(Chest(), v3(0.13f, -0.08f, 0.44f), u), 1, 0.7f);
        a.LookAtPlayer(0.5f);
        Snack::Offer();
        sawYou = a.Now().beingWatched ? sawYou + dt : 0;
        if (!asked && (sawYou > 0.35f || t > 4)) {
          asked = true, t = 0;
          if (!Voice::Play(S::OfferBite)) Voice::Play(S::Giggle);
          a.Face(Expression::Joy, 0.8f, 3);
          a.HeadTilt(4, 10, 2);
          a.Say(chips ? (Rng::Chance(0.5f) ? "want one?" : "here, have a chip~") : (Rng::Chance(0.5f) ? "want a bite?" : "here, try some~"));
        }
        if (Snack::Holder() >= 0) {
          offered = true;
          a.Face(Expression::Joy, 0.7f, 2);
          Enter(Phase::Taken);
        } else if (asked && t > 10) {
          offered = true, outcome = "she ate it";
          if (a.HasAnim("Shrug")) a.Once("Shrug", 0.3f);
          a.Face(Expression::Relaxed, 0.6f, 2);
          a.Say(Rng::Chance(0.5f) ? "more for me then~" : "okay~ hehe");
          StartEating();
        }
        break;
      }
      case Phase::Taken: {
        a.LookAtPlayer(0.5f);
        Hand(a, Chest(), 1 - smoothstep(std::min(1.0f, t / 0.6f)), 0.5f);
        Snack::MayFeed();
        if (Snack::Fed()) {
          FedABite(a);
          if (Snack::Holder() < 0) Enter(Phase::After);
        } else if (Snack::Eaten()) {
          outcome = fedBites ? "you fed her, then ate it" : "you ate it";
          if (!Voice::Play(S::Yum)) Voice::Play(S::Giggle);
          a.Face(Expression::Joy, 1, 3);
          a.HeadTilt(10, 0, 0.6f);
          static char const* const kGood[] = {"good, right~?", "hehe, good right?", "yummy, right~?", "see? so good~"};
          a.Say(kGood[Rng::RangeInt(0, 3)]);
          a.Feel().valence = std::min(1.0f, a.Feel().valence + 0.04f), a.Feel().affection = std::min(1.0f, a.Feel().affection + 0.01f);
          Enter(Phase::After);
        } else if (Snack::Thrown()) {
          outcome = Snack::ThrownFast() ? "you threw it" : "you dropped it";
          if (!Voice::Play(S::HeyMine)) Voice::Play(S::Pout);
          a.Face(Expression::Surprised, 0.9f, 0.9f);
          a.Say(Rng::Chance(0.5f) ? "hey! that was mine!" : "ehh?! my snack!");
          a.Feel().valence = std::max(0.0f, a.Feel().valence - 0.05f);
          Enter(Phase::Pout);
        } else if (V3 at; t > (Snack::Position(at) && len(flat(sub(at, a.Position()))) < 0.8f ? 90.0f : 25.0f)) {
          outcome = "you kept it";
          return Finish(a, "snack kept"), Status::Done;
        }
        break;
      }
      case Phase::After:
        a.LookAtPlayer(0.5f);
        if (t > 2.5f) {
          if (chips && Snack::BitesLeft() > 0) return StartEating(), Status::Running;
          return Finish(a, "shared"), Status::Done;
        }
        break;
      case Phase::Down: break;
      case Phase::Pout:
        a.LookAtPlayer(0.5f);
        if (t > 0.9f && t < 1.0f) a.Face(Expression::Pout, 0.8f, 2.2f), a.Say(Rng::Chance(0.5f) ? "hmph!" : "mou~");
        if (t > 3) return Finish(a, "snack thrown"), Status::Done;
        break;
    }
    return Status::Running;
  }

  void End(Actor& a) override {
    if (!done) Finish(a, "stopped");
  }

 private:
  enum class Phase { Out, Eat, Come, Offer, Taken, After, Pout, Down };
  void Hand(Actor& a, V3 to, float weight, float fist) { handAt = to, a.MoveHand(true, to, weight, fist); }
  Status PutDown(Actor& a, bool chips) {
    constexpr float kDown = 0.65f;
    float u = smoothstep(std::min(1.0f, t / kDown));
    if (t < kDown) Snack::Hold(kind);
    Hand(a, lerp(from, Side(), u), 1, 0.7f);
    if (chips) a.MoveHand(false, lerp(Bag(), v3(-0.22f, -0.45f, 0.05f), u), 1, 1);
    a.LookAtPlayer(0.5f);
    return t > kDown + 0.25f ? Status::Done : Status::Running;
  }
  void Enter(Phase p) { phase = p, t = 0; }
  static V3 Side() { return v3(0.22f, -0.45f, 0.05f); }
  static V3 Bag() { return v3(-0.1f, -0.17f, 0.22f); }
  static V3 Chest() { return v3(0.08f, -0.17f, 0.25f); }
  void FedABite(Actor& a) {
    fedBites++, bitesTaken++, t = 0.6f;
    outcome = "you fed her";
    a.Feel().Eat(1.0f / bitesInAll);
    a.Feel().valence = std::min(1.0f, a.Feel().valence + 0.03f), a.Feel().affection = std::min(1.0f, a.Feel().affection + 0.005f);
    a.CloseEyes(0.5f);
    a.HeadTilt(6, 0, 0.5f);
    a.Face(Expression::Joy, 1, 2);
    if (fedBites > 1 && !Rng::Chance(0.4f)) return;
    if (!Voice::Play(S::Yum)) Voice::Play(S::Hum);
    static char const* const kFed[] = {"aah~ mm!", "mm~ thank you!", "hehe, so good~", "mmm~ more?"};
    static int last = -1;
    int k = Rng::RangeInt(0, 3);
    a.Say(kFed[last = k == last ? (k + 1) % 4 : k]);
  }
  static V3 Ready() { return v3(0.09f, -0.09f, 0.20f); }
  static V3 Ahead(Actor const& a, float up, float ahead) {
    float y = a.Yaw() * PI / 180;
    return add(a.Position(), v3(std::sin(y) * ahead, up, std::cos(y) * ahead));
  }
  void LookAtSnack(Actor& a) {
    V3 at;
    if (!Snack::Position(at)) return;
    float y = a.Yaw() * PI / 180;
    a.LookAt(add(at, v3(std::sin(y) * 0.25f, -0.02f, std::cos(y) * 0.25f)), 0.2f);
  }
  void StartEating() {
    bite = SnackBite::Next(hadBite ? &bite : nullptr, Rng::Range), hadBite = true, bitten = hummed = false;
    Enter(Phase::Eat);
  }
  Status NextBite(Actor& a) {
    if (Snack::BitesLeft() <= 0) return Finish(a, "finished"), Status::Done;
    if (offerAt > 0 && bitesTaken >= offerAt && !offered) return StartOffer(a), Status::Running;
    return StartEating(), Status::Running;
  }
  void Eat(Actor& a, bool chips) {
    auto p = SnackBite::At(bite, t);
    Hand(a, add(chips ? v3(-0.02f, -0.12f, 0.24f) : Ready(), p.off), 1, 0.7f);
    Actor::UpperMove u;
    u.pitch = p.pitch, u.roll = p.roll, u.bow = p.bow, u.side = p.side, u.twist = p.twist;
    u.lift[0] = p.lift[0], u.lift[1] = p.lift[1];
    u.toMouth = p.mouthward, u.atMouth = p.off;
    a.Upper(u);
    if (p.lips >= 0) a.Lips(p.lips, p.vowel);
    if (p.eyes == SnackBite::Eyes::Snack) LookAtSnack(a);
    else if (p.eyes == SnackBite::Eyes::You) a.LookAtPlayer(0.3f);
    if (p.shut) a.CloseEyes(0.1f);
    if (!bitten && t >= bite.Nip()) {
      Snack::Bite(), bitesTaken++, bitten = true;
      a.Feel().Eat(1.0f / bitesInAll);
      a.Face(Expression::Joy, 0.8f, bite.Length() - t + 0.2f);
    }
    if (!hummed && bite.react != SnackBite::React::None && t >= bite.ReactAt()) {
      hummed = true;
      a.Face(Expression::Joy, 0.9f, 1.3f);
      if (Rng::Chance(0.6f)) {
        if (!Voice::Play(S::Yum)) Voice::Play(S::Hum);
        static char const* const kYum[] = {"mm~ yummy", "mmm~", "so good~", "hehe, yum"};
        a.Say(kYum[Rng::RangeInt(0, 3)]);
      }
    }
  }
  static float Apart(Actor const& a) { return len(flat(sub(a.PlayerHead(), a.Position()))); }
  static void ComeToReach(Actor& a) {
    V3 you = a.PlayerHead(), from = flat(sub(a.Position(), you));
    float deg = std::atan2(from.x, from.z) * 180 / PI;
    if (std::abs(deg) < 60) deg = deg < 0 ? -60.0f : 60.0f;
    V3 out = v3(std::sin(deg * PI / 180), 0, std::cos(deg * PI / 180));
    a.WalkTo(v3(you.x + out.x * 0.9f, a.Position().y, you.z + out.z * 0.9f), deg + 180);
  }
  static bool InReach(Actor const& a) { return Apart(a) < 1.15f && a.FacesPlayer(); }
  void StartOffer(Actor& a) {
    if (!InReach(a) && a.Now().posture == Posture::Standing) {
      ComeToReach(a);
      return Enter(Phase::Come);
    }
    if (!InReach(a)) {
      offerAt = -1;
      return StartEating();
    }
    HoldOut(a);
  }
  void HoldOut(Actor& a) {
    asked = false, sawYou = 0;
    a.LookAtPlayer(3);
    Enter(Phase::Offer);
  }
  void Finish(Actor& a, char const* why) {
    if (done) return;
    done = true;
    float ate = (float)bitesTaken / std::max(1, bitesTaken + Snack::BitesLeft());
    hunger.Ate(0.7f * ate);
    if (bitesTaken == 0 && !offered) return;
    Journal::Event("snack", {Journal::F("what", Snack::Name(kind)), Journal::F("offered", offered), Journal::F("outcome", outcome)});
  }
  Phase phase = Phase::Out;
  Kind kind = Kind::Cookie;
  float t = 0, sawYou = 0;
  V3 handAt = Side(), from = Side();
  int bitesTaken = 0, bitesInAll = 1, fedBites = 0, offerAt = -1;
  SnackBite::Bite bite;
  bool hadBite = false, bitten = false, hummed = false;
  bool offered = false, asked = false, done = false;
  char const* outcome = "alone";
};
PALSABER_INTENTION(SnackTime);
}

namespace Hunger {
float Level() { return hunger.level; }
}
}
