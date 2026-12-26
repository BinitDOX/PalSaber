#include <algorithm>
#include <cmath>

#include "Brain/BreakWish.hpp"
#include "Brain/Intention.hpp"
#include "Core/Exertion.hpp"
#include "Npc/WaterBottle.hpp"
#include "Npc/Voice.hpp"
#include "UnityEngine/Time.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
using namespace M;
float Now() { return UnityEngine::Time::get_realtimeSinceStartup(); }
float FromYou(Actor const& a) { return len(flat(sub(a.PlayerHead(), a.Position()))); }

struct Wishes {
  BreakWish::State state;
  int seenSong = 0;
  bool wish = false, intense = false;
  float wishAt = -1e9f, intensity = 0, lastIdleRoll = -1e9f;
  bool pending = false;
  float restedAt = 0;
  int pendingSong = 0;
} w;

void Refresh(Actor const& a) {
  float now = Now();
  auto const& e = Exertion::LastSong();
  if (e.id != w.seenSong) {
    w.seenSong = e.id;
    if (w.pending && e.id != w.pendingSong) {
      w.pending = false;
      bool rested = Exertion::RestedTotal() - w.restedAt > 30;
      w.state.ignoredInRow = rested ? 0 : w.state.ignoredInRow + 1;
    }
    float in = BreakWish::SongIntensity(e.r.seconds, e.r.intensity);
    float p = BreakWish::AfterSong(e.r.intense, in, e.levelAfter, a.Feel().affection);
    bool may = w.state.MayAsk(now);
    bool roll = may && p > 0 && Rng::Chance(p);
    if (p > 0)
      ((void)0);
    bool bySong = BreakWish::FromSong(in) >= BreakWish::FromSession(e.levelAfter);
    if (roll) w.wish = true, w.wishAt = now, w.intense = e.r.intense, w.intensity = bySong ? in : 0;
  }
  if (!w.wish && a.Now().context == GameContext::Menu && Exertion::SinceSongEnd() > 120 && !Exertion::Resting() && now - w.lastIdleRoll >= 60) {
    w.lastIdleRoll = now;
    float p = BreakWish::PerMinuteIdle(Exertion::Level());
    if (p > 0 && w.state.MayAsk(now) && Rng::Chance(p)) {
      w.wish = true, w.wishAt = now, w.intense = false, w.intensity = 0;
    }
  }
  if (w.wish && now - w.wishAt > BreakWish::kWishLasts) {
    w.wish = false;
  }
}

class BreakTime : public Intention {
 public:
  char const* Id() const override { return "break-time"; }
  float Utility(Actor const& a) const override {
    Refresh(a);
    auto& n = a.Now();
    if (!w.wish || n.context != GameContext::Menu || n.busyMoving || n.sinceSongEnded < 2.5f) return 0;
    if (Exertion::Resting()) return 0;
    return 0.85f + 0.15f * a.Feel().affection;
  }
  float Cooldown() const override { return 60; }

  void Begin(Actor& a) override {
    w.wish = false;
    w.state.lastSuggested = Now();
    w.pending = true, w.restedAt = Exertion::RestedTotal(), w.pendingSong = Exertion::LastSong().id;
    how = BreakWish::Pick(Rng::Range(0, 1), BreakWish::Fast(w.intensity), a.Feel().affection, a.HasSofa(), WaterBottle::Holder() < 0);
    took = drank = toldCap = toldPour = false;
    tries = 0, retry = 0;
    side = Rng::Chance(0.5f) ? 1.0f : -1.0f;
    if (how == BreakWish::How::Sofa) {
      Enter(Phase::ToSofa, "going to the sofa");
      if (!a.OnSofa()) {
        if (a.Now().posture == Posture::Seated) a.StandUp();
        else a.WalkToSofaAndSit();
      }
      return;
    }
    Enter(Phase::Approach, how == BreakWish::How::Water ? "bringing water" : "coming over");
    if (a.Now().posture == Posture::Seated) a.StandUp();
    else if (FromYou(a) > 1.3f) a.WalkNearPlayer();
  }

  Status Tick(Actor& a, float dt) override {
    if (a.Now().context != GameContext::Menu) return Status::Done;
    t += dt;
    retry -= dt;
    if (how == BreakWish::How::Water && !took) WaterBottle::Hold();
    switch (phase) {
      case Phase::Approach:
        if (a.Moving()) {
          if (t > 15) return Status::Done;
          break;
        }
        if (a.Now().posture == Posture::Seated || FromYou(a) > 1.3f) {
          if (t > 15) return Status::Done;
          if (retry <= 0) retry = 1, a.WalkNearPlayer();
          break;
        }
        a.LookAtPlayer(3);
        a.Face(Expression::Sad, 0.3f, 4);
        a.FacePart(FaceChannel::Mouth, Expression::Joy, 0.35f, 4);
        if (how == BreakWish::How::Water) {
          a.Say(Rng::Chance(0.5f) ? "here, drink some water!" : "water break~ drink some water!");
          Enter(Phase::Offering, "holding out the water");
        } else {
          a.HeadTilt(6, side * 9, 2.5f);
          a.Say(Rng::Chance(0.5f) ? "let's take a break~" : "take a break, okay?");
          Enter(Phase::Told, "suggesting a break");
        }
        break;

      case Phase::Told:
        a.LookAtPlayer(0.5f);
        if (t > 3.5f) return Status::Done;
        break;

      case Phase::Offering: {
        float reach = smoothstep(std::min(1.0f, t / 0.8f));
        a.MoveHand(true, v3(0.12f, -0.18f, 0.22f + 0.2f * reach), 1, 1);
        a.LookAtPlayer(0.5f);
        WaterBottle::Offer();
        if (WaterBottle::Holder() >= 0) {
          took = true;
          a.Face(Expression::Joy, 0.6f, 2.5f);
          a.Say(Rng::Chance(0.5f) ? "hehe~" : "drink up~");
          Enter(Phase::Watching, "watching player drink");
        } else if (t > 12) {
          a.Face(Expression::Sad, 0.25f, 2);
          a.Say("okay... later then");
          Enter(Phase::PutAway, "putting it away");
        }
        break;
      }

      case Phase::Watching:
        a.LookAtPlayer(0.5f);
        if (WaterBottle::SipWithCapOn() && !toldCap) {
          toldCap = true;
          a.Face(Expression::Joy, 0.5f, 2);
          a.Say(Rng::Chance(0.5f) ? "open it first, silly~" : "the cap~ hehe");
        }
        if (WaterBottle::Poured() && !toldPour) {
          toldPour = true;
          a.Face(Expression::Surprised, 0.6f, 1.5f);
          a.Say(Rng::Chance(0.5f) ? "hey! drink it, don't water the floor~" : "ehh?! that's for you!");
          Voice::Play(Voice::Sound::Hm);
        }
        if (WaterBottle::Drank() && !drank) {
          drank = true;
          a.Face(Expression::Joy, 0.8f, 3);
          a.HeadTilt(12, 0, 0.7f);
          static char const* const kWelcome[] = {"you're welcome~", "you're welcome! feel better?", "anytime~ hehe",
                                                 "you're welcome~ stay hydrated!"};
          a.Say(kWelcome[(int)Rng::Range(0.0f, 3.99f)]);
          Enter(Phase::Pleased, "pleased");
        } else if (t > 20 || WaterBottle::Dropped()) {
          return Status::Done;
        }
        break;

      case Phase::Pleased:
        a.LookAtPlayer(0.5f);
        if (t > 3) return Status::Done;
        break;

      case Phase::PutAway:
        if (t > 1.2f) return Status::Done;
        break;

      case Phase::ToSofa:
        if (a.Moving()) {
          if (t > 20) return Status::Done;
          break;
        }
        if (!a.OnSofa()) {
          if (t > 20 || tries > 3) return Status::Done;
          if (retry <= 0) retry = 1, tries++, a.WalkToSofaAndSit();
          break;
        }
        a.Loop("Sitting_Idle_Loop", 0.5f);
        a.LookAtPlayer(3);
        a.Face(Expression::Joy, 0.4f, 6);
        a.Say(Rng::Chance(0.5f) ? "come rest with me~" : "sit with me for a bit?");
        pats = Rng::Chance(0.6f);
        Enter(Phase::Inviting, pats ? "patting the next seat" : "showing the next seat");
        break;

      case Phase::Inviting: {
        float w8 = smoothstep(std::min(1.0f, t / 0.5f)) * (1 - smoothstep(std::clamp((t - 3.2f) / 0.6f, 0.0f, 1.0f)));
        float pat = pats ? 0.035f * std::max(0.0f, std::sin(t * 2 * PI * 2.2f)) : 0;
        if (w8 > 0.01f) a.MoveHand(false, pats ? v3(-0.42f, -0.42f + pat, 0.08f) : v3(-0.5f, -0.3f, 0.2f), w8, pats ? 0.1f : 0);
        if (t > 0.8f && t < 1.0f) a.LookAt(add(a.Position(), v3(0, 0.45f, 0)), 0.8f);
        else a.LookAtPlayer(0.5f);
        if (t > 4) Enter(Phase::Waiting, "waiting on the sofa");
        break;
      }

      case Phase::Waiting:
        a.LookAtPlayer(0.5f);
        if (Exertion::Seated() || t > 25) return Status::Done;
        break;
    }
    return Status::Running;
  }

  void End(Actor& a) override {
    if (how == BreakWish::How::Water && !took) ((void)0);
  }

 private:
  enum class Phase { Approach, Told, Offering, Watching, Pleased, PutAway, ToSofa, Inviting, Waiting };
  void Enter(Phase p, char const* what) {
    phase = p;
    step = what;
    t = 0;
  }
  Phase phase = Phase::Approach;
  BreakWish::How how = BreakWish::How::Tell;
  float t = 0, side = 1, retry = 0;
  int tries = 0;
  bool took = false, drank = false, pats = false, toldCap = false, toldPour = false;
};
PALSABER_INTENTION(BreakTime);
}
}
