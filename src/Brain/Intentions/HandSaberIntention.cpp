#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>
#include <string_view>

#include "Core/PrivateLog.hpp"
#include "Brain/Intention.hpp"
#include "Brain/Tired.hpp"
#include "Brain/SongShow.hpp"
#include "Brain/ToYou.hpp"
#include "Config.hpp"
#include "Core/LevelPicker.hpp"
#include "Core/Song.hpp"
#include "Npc/Companion.hpp"
#include "Npc/FloorSit.hpp"
#include "Npc/HandHaptics.hpp"
#include "Npc/HandOver.hpp"
#include "Npc/MenuHandles.hpp"
#include "Npc/MenuLaser.hpp"
#include "Npc/NextSongHint.hpp"
#include "Npc/SaberControl.hpp"
#include "Npc/SaberPlayDriver.hpp"
#include "UnityEngine/Time.hpp"
#include "Npc/NoGesture.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
using namespace M;
namespace Drv = SaberPlayDriver;
using HandOver::Pending;

constexpr float kMinTimeLeftToJoin = 15.0f;

std::chrono::steady_clock::time_point lastRefusal{};
bool lastNoTired = false;
float SecondsSince(std::chrono::steady_clock::time_point t) {
  if (t.time_since_epoch().count() == 0) return 1e9f;
  return std::chrono::duration<float>(std::chrono::steady_clock::now() - t).count();
}

class HandSaber : public Intention {
 public:
  char const* Id() const override { return "hand-saber"; }

  float Utility(Actor const&) const override { return HandOver::HasPending() ? 4.0f : 0.0f; }

  void Begin(Actor& a) override {
    t = 0;
    handedOff = given = happy = false;
    holding = false, glance = 1, gone = 0, takeFor = 0;
    rising = false, riseFor = stillFor = 0, stopIn = kStopAfter, comes = 0;
    pauseStep = PauseStep::None, walking = false, walkT = 0;
    if (!HandOver::TakePending(p)) {
      p = Pending{};
      step = "nothing handed over";
      return;
    }
    pickAfter = p.resume ? 60 : Rng::Range(22.0f, 30.0f);
    seenHead = a.PlayerHead(), headStill = 0;
    if (p.resume) {
      join = holding = true, rolled = remembered = false;
      t = 2;
      step = "still has the saber";
      return;
    }
    why = nullptr;
    join = Decide(a);
    auto tired = join && rolled ? Tired::Ask(a, p.kind == Pending::Kind::Caught ? "caught saber" : "saber") : Tired::Answer::Fine;
    if (tired == Tired::Answer::TooTired) join = false;
    if (join && !rolled) Tired::Agreed(p.kind == Pending::Kind::Caught ? "caught saber" : "saber");
    bool shown = tired != Tired::Answer::Fine;
    if (a.HoldingHands()) ((void)0);
    if (p.never) ((void)0);
    a.LookAtPlayer(3.0f);
    bool offered = p.kind == Pending::Kind::Offered, still = a.Now().posture == Posture::Standing && !a.Moving() && !a.HoldingHands();
    if (offered) HandHaptics::Tap(p.playerHand, join);
    if (join) lastRefusal = {};
    if (join) {
      if (!shown) a.Face(Expression::Joy, 1, 3.0f), a.FaceMicro(MicroKind::BrowFlash);
      if (offered && still && a.HasAnim("Idle_Happy_Loop")) a.Loop("Idle_Happy_Loop", 0.3f), happy = true;
      a.Feel().On(Feel::GotASaber, {});
      if (p.kind == Pending::Kind::Caught) {
        if (!shown) a.Say(Rng::Chance(0.5f) ? "my turn!" : "thanks~ let's play!");
        step = "caught: playing";
      } else {
        if (!shown) a.Say(p.inPause ? "okay, hand it over!" : Rng::Chance(0.5f) ? "yay, next song!" : "okay, I'll play!");
        Drv::OfferHand(p.playerHand, p.inPause);
        if (!p.inPause && a.Now().context == GameContext::Menu) {
          if (a.Now().posture != Posture::Standing || a.Moving() || FloorSit::Active() || ToYou::Off(a)) rising = true, ((void)0);
          else if (!TakeInMenu()) takeFor = kTakeWithin;
        }
        if (p.inPause) StartPauseTake(a);
        step = "accepted: taking it";
      }
    } else {
      float pick = Rng::Range(0.0f, 1.0f), smug = 0.15f + 0.25f * a.Feel().mischief;
      if (p.never) pick = 1;
      if (!shown) a.Face(pick < smug ? Expression::Smug : pick < smug + 0.15f ? Expression::Disgusted : pick < 0.65f ? Expression::Angry : Expression::Sad,
             0.8f, 2.8f);
      char const* real = p.never ? NeverLine(p.never) : why;
      int inARow = !real && tired != Tired::Answer::TooTired && p.decision < 0 ? Tired::Refused(p.kind == Pending::Kind::Caught ? "caught saber" : "saber") : 0;
      if (!shown) {
        a.Say(real ? real : inARow >= 2 ? Tired::StillNoLine() : Rng::Chance(0.5f) ? "nope, you play!" : "mou... not now");
        a.SayNo(real || pick >= 0.65f ? NoGesture::Mood::Sorry : NoGesture::Mood::Playful);
      }
      step = p.kind == Pending::Kind::Caught ? "returning it at once" : "declined";
      if (p.kind == Pending::Kind::Offered && still && !a.FacesPlayer()) ToYou::Turn(a);
      if (p.kind == Pending::Kind::Caught) {
        Drv::GiveBack(p.saber);
        given = true;
      } else {
        if (!remembered) lastRefusal = std::chrono::steady_clock::now(), lastNoTired = tired == Tired::Answer::TooTired;
        if (Drv::PeekOffer().kind == Drv::OfferKind::Hand) Drv::TakeOffer();
      }
    }
  }

  Status Tick(Actor& a, float dt) override {
    if (p.kind == Pending::Kind::Offered) dt = std::min(UnityEngine::Time::get_unscaledDeltaTime(), 0.1f);
    if (join && p.kind != Pending::Kind::None) HandOver::NodYes(a, t, dt);
    t += dt;
    if (p.kind == Pending::Kind::None) return Status::Done;

    if (p.kind == Pending::Kind::Offered && pauseStep != PauseStep::None) return PauseTake(a, dt);
    if (rising) {
      if (a.Now().context != GameContext::Menu) return Status::Done;
      riseFor += dt;
      if (!OnHerFeet(a, dt)) {
        if (riseFor < kUpWithin) return Status::Running;
        a.Say("keep it till the song starts~");
        return Status::Done;
      }
      rising = false;
      if (!TakeInMenu()) takeFor = kTakeWithin;
    }
    if (takeFor > 0) {
      takeFor -= dt;
      if (a.Now().context != GameContext::Menu) return Status::Done;
      if (!TakeInMenu()) {
        if (takeFor > 0) return Status::Running;
        a.Say("keep it till the song starts~");
        NextSongHint::Ask(a.Now().songEndCount);
        return Status::Done;
      }
      takeFor = 0;
    }
    if (p.kind == Pending::Kind::Offered && holding) return Holding(a, dt);
    if (p.kind == Pending::Kind::Offered) return t < 2.8f ? Status::Running : Status::Done;

    if (join) {
      if (!handedOff) {
        handedOff = true;
        Drv::OfferHeld(p.saber);
        if (auto comp = Companion::Instance()) comp->ForceIntention("steal-saber");
      }
      if (handedOff && t > 3.0f) {
        join = false;
        Drv::GiveBack(p.saber);
        given = true;
        t = 1.0f;
      }
      return Status::Running;
    }
    if (given && (Drv::Thrown(p.saber) || SaberControl::State(p.saber) != SaberControl::Owner::Companion)) {
      a.Face(Expression::Relaxed, 0.5f, 1.0f);
      return Status::Done;
    }
    return t > 7.0f ? Status::Done : Status::Running;
  }

  void End(Actor& a) override {
    if (pauseStep != PauseStep::None) {
      if (MenuHandles::Hers(p.playerHand)) MenuHandles::PutBackNow();
      HandOver::SetInHerHand(-1);
      HandOver::SetPauseTake(-1);
      pauseStep = PauseStep::None;
    }
    if (p.kind == Pending::Kind::Caught && !(join && handedOff) && SaberControl::State(p.saber) == SaberControl::Owner::Companion &&
        !Drv::Thrown(p.saber))
      Drv::Release(p.saber);
    if (!join) a.Face(Expression::Neutral);
    if (happy && a.Now().posture == Posture::Standing && !a.Moving()) a.Loop("Idle_Loop", 0.4f);
    happy = false;
  }

  bool Interruptible() const override { return false; }
  float Cooldown() const override { return 0.5f; }

 private:
  static constexpr float kHoldAtMost = 150;
  static constexpr float kTakeWithin = 2.8f;
  static constexpr float kUpWithin = 15, kStillFor = 0.15f, kStopAfter = 0.9f;
  bool OnHerFeet(Actor& a, float dt) {
    stopIn -= dt;
    bool seated = a.Now().posture != Posture::Standing;
    if (seated || a.Moving() || FloorSit::Active()) {
      stillFor = 0;
      if (seated) stopIn = kStopAfter;
      if (seated && !a.Moving()) a.StandUp();
      else if (!seated && a.Moving() && stopIn <= 0 && !comes) stopIn = 1.5f, ToYou::Turn(a);
      return false;
    }
    if (holding) return true;
    if (comes < 3 && ToYou::Off(a)) {
      comes++, stillFor = 0;
      return ToYou::Come(a), false;
    }
    return (stillFor += dt) >= kStillFor;
  }
  bool TakeInMenu() {
    if (!MenuHandles::Take(p.playerHand, p.playerHand)) return false;
    holding = true;
    MenuHandles::HoldFor(p.playerHand, 2);
    HandOver::SetInHerHand(p.playerHand);
    return true;
  }

  enum class PauseStep { None, Walk, Take, Wait, Finish };
  static constexpr float kWalkAfter = 0.8f, kWalkAtMost = 12, kOnSpot = 0.35f;
  static constexpr float kFinishSpeed = 1.4f, kFinishAtMost = 2.5f;
  void StartPauseTake(Actor& a) {
    auto song = Song::Current();
    char const* no = !dynamic_cast<Drv::Walker*>(&a)            ? "no movement control"
                     : a.Now().posture != Posture::Standing       ? "not standing"
                     : a.HoldingHands()                           ? "holding hands"
                     : song.length - song.time < 18               ? "the map is nearly over"
                                                                  : nullptr;
    if (no) {
      return;
    }
    float side = p.playerHand == 0 ? -1.0f : 1.0f;
    spot = v3(side * HandOver::kPlayX, 0, HandOver::kPlayZ);
    pauseStep = PauseStep::Walk;
    tookNow = false;
    HandOver::SetPauseTake(p.playerHand);
  }
  bool GaveUpInPause(Actor& a, int hand, char const* name) {
    if (!MenuHandles::TakenBack(hand)) return false;
    HandOver::SetInHerHand(-1);
    HandOver::SetPauseTake(-1);
    if (Drv::PeekOffer().kind == Drv::OfferKind::Hand) Drv::TakeOffer();
    a.Say(Rng::Chance(0.5f) ? "oh, okay~" : "you play then!");
    pauseStep = PauseStep::None;
    return true;
  }
  Status PauseTake(Actor& a, float dt) {
    auto song = Song::Current();
    int hand = p.playerHand;
    char const* name = hand == 0 ? "left" : "right";
    float off = len(flat(sub(a.Position(), spot)));
    bool paused = a.Now().context == GameContext::Song && song.active && song.paused;
    if (!paused && pauseStep == PauseStep::Walk && walking && !tookNow && a.Now().context == GameContext::Song && song.active) {
      pauseStep = PauseStep::Finish, walkT = 0;
      float side = spot.x < 0 ? -1.0f : 1.0f;
      dynamic_cast<Drv::Walker*>(&a)->StepToSpot(spot, std::atan2(side * 0.35f - spot.x, 3 - spot.z) * RAD, 0.3f, kFinishSpeed);
      return Status::Running;
    }
    if (pauseStep == PauseStep::Finish) {
      walkT += dt;
      if (!a.Moving() && off < kOnSpot) {
        HandOver::SetInHerHand(hand);
        HandOver::SetPauseTake(-1);
        pauseStep = PauseStep::None;
        return Status::Done;
      }
      if (walkT > kFinishAtMost || (!a.Moving() && walkT > 0.3f)) {
        HandOver::SetPauseTake(-1);
        pauseStep = PauseStep::None;
        return Status::Done;
      }
      return Status::Running;
    }
    if (!paused) {
      bool in = HandOver::InHerHand() == hand;
      if (MenuHandles::Hers(hand)) MenuHandles::PutBackNow();
      HandOver::SetPauseTake(-1);
      pauseStep = PauseStep::None;
      return Status::Done;
    }
    if (tookNow) {
      if (GaveUpInPause(a, hand, name)) return Status::Done;
      if (MenuHandles::Hers(hand)) MenuHandles::HoldFor(hand, 2);
    } else if (pauseStep == PauseStep::Walk && t > 0.2f && MenuHandles::Take(hand, hand)) {
      tookNow = true;
      MenuHandles::HoldFor(hand, 2);
      HandOver::SetInHerHand(hand);
    }
    switch (pauseStep) {
      case PauseStep::Walk: {
        if (t < kWalkAfter) return Status::Running;
        if (!walking) {
          if (HandOver::PauseTake() != hand) {
            HandOver::SetPauseTake(hand);
            return Status::Running;
          }
          walking = true, walkT = 0;
          if (off < kOnSpot) {
            pauseStep = PauseStep::Take;
            return Status::Running;
          }
          float side = spot.x < 0 ? -1.0f : 1.0f;
          V3 ahead = v3(side * 0.35f, 0, 3);
          dynamic_cast<Drv::Walker*>(&a)->WalkToSpot(spot, std::atan2(ahead.x - spot.x, ahead.z - spot.z) * RAD, 0.3f);
          return Status::Running;
        }
        walkT += dt;
        if (!a.Moving() && off < kOnSpot) {
          pauseStep = PauseStep::Take;
          return Status::Running;
        }
        if (walkT > kWalkAtMost || (!a.Moving() && walkT > 0.5f)) {
          if (tookNow) {
            pauseStep = PauseStep::Wait, glance = 2;
            return Status::Running;
          }
          HandOver::SetPauseTake(-1);
          pauseStep = PauseStep::None;
          return Status::Done;
        }
        return Status::Running;
      }
      case PauseStep::Take: {
        if (tookNow) {
          a.LookAtPlayer(1.5f);
          pauseStep = PauseStep::Wait, glance = 2;
          return Status::Running;
        }
        bool took = MenuHandles::Take(hand, hand);
        if (took) MenuHandles::HoldFor(hand, 2);
        HandOver::SetInHerHand(hand);
        a.Face(Expression::Joy, 0.8f, 1.5f);
        a.LookAtPlayer(1.5f);
        pauseStep = PauseStep::Wait, glance = 2;
        return Status::Running;
      }
      case PauseStep::Wait: {
        if (GaveUpInPause(a, hand, name)) return Status::Done;
        if (MenuHandles::Hers(hand)) MenuHandles::HoldFor(hand, 2);
        if ((glance -= dt) <= 0) {
          glance = Rng::Range(2.0f, 4.5f);
          if (Rng::Chance(0.6f)) a.LookAtPlayer(Rng::Range(1.0f, 2.0f));
          else a.LookAt(v3(Rng::Range(-0.5f, 0.5f), 1.3f, 2.0f), 1.5f);
        }
        return Status::Running;
      }
      default: return Status::Done;
    }
  }
  Status Holding(Actor& a, float dt) {
    int hand = p.playerHand;
    if (a.Now().context != GameContext::Menu) {
      return Status::Done;
    }
    if (!MenuHandles::Hers(hand) && !MenuHandles::TakenBack(hand)) {
      if ((gone += std::min(dt, 0.1f)) < 1.5f) return Status::Running;
      HandOver::SetInHerHand(-1);
      return Status::Done;
    }
    if (MenuHandles::TakenBack(hand)) {
      HandOver::SetInHerHand(-1);
      if (Drv::PeekOffer().kind == Drv::OfferKind::Hand) Drv::TakeOffer();
      a.Face(Expression::Joy, 0.5f, 1.5f);
      a.Say(Rng::Chance(0.5f) ? "oh, okay~" : "you play then!");
      return Status::Done;
    }
    if (t > kHoldAtMost) {
      HandOver::SetInHerHand(-1);
      if (Drv::PeekOffer().kind == Drv::OfferKind::Hand) Drv::TakeOffer();
      MenuHandles::GiveBack(hand);
      a.Say("here, give it to me when you've picked one~");
      return Status::Done;
    }
    MenuHandles::HoldFor(hand, 2);
    if (a.Now().posture != Posture::Standing) OnHerFeet(a, dt);
    headStill += dt;
    if (len(sub(a.PlayerHead(), seenHead)) > 0.015f) seenHead = a.PlayerHead(), headStill = 0;
    if (std::min(t, MenuLaser::SincePlayerInput()) > pickAfter && headStill < 5 && !a.HoldingHands() &&
        (LevelPicker::InMainMenu() || LevelPicker::SoloSettled()) && !MenuLaser::ModalOpen()) {
      pickAfter = 1e9f;
      if (auto comp = Companion::Instance()) comp->ForceIntention("pick-song");
      return Status::Running;
    }
    if ((glance -= dt) <= 0) {
      glance = Rng::Range(2.0f, 4.5f);
      if (Rng::Chance(0.55f)) a.LookAtPlayer(Rng::Range(1.0f, 2.0f));
      else a.LookAt(v3(Rng::Range(-0.8f, 0.8f), 1.4f, 2.6f), 1.5f);
      if (Rng::Chance(0.2f)) a.Face(Expression::Joy, 0.7f, 1.5f);
    }
    return Status::Running;
  }

  bool Decide(Actor& a) {
    remembered = false, rolled = false;
    if (p.never) return remembered = true, false;
    if (p.decision >= 0) return p.decision == 1;
    if (p.kind == Pending::Kind::Offered) {
      remembered = true;
      if (Drv::PeekOffer().kind == Drv::OfferKind::Hand) return true;
      if (Tired::MustSayYes("saber", a.Feel().energy)) return remembered = false, rolled = true, true;
      if (SecondsSince(lastRefusal) < 30 && !lastNoTired) return false;
      remembered = false;
    }
    auto& m = a.Feel();
    auto& w = a.Now();
    if (p.kind == Pending::Kind::Caught) {
      auto s = Song::Current();
      if (s.length - s.time < kMinTimeLeftToJoin) return why = "it's almost over~ you finish it!", false;
      if (SongShow::asked) return true;
      if (Drv::PeekOffer().kind == Drv::OfferKind::Hand) return true;
    }
    rolled = true;
    if (Tired::MustSayYes(p.kind == Pending::Kind::Caught ? "caught saber" : "saber", m.energy)) return true;
    float chance = 0.15f + 0.4f * m.valence + 0.3f * m.affection + 0.15f * m.arousal + 0.15f * m.boredom;
    float no = Tired::MoodNo(1 - std::clamp(chance, 0.08f, 0.92f), m.energy);
    return !Rng::Chance(no);
  }

  Pending p;
  bool join = false, handedOff = false, given = false;
  bool holding = false;
  PauseStep pauseStep = PauseStep::None;
  V3 spot{0, 0, 0};
  bool walking = false, tookNow = false;
  float walkT = 0;
  float pickAfter = 1e9f, headStill = 0;
  V3 seenHead{0, 0, 0};
  float glance = 1, gone = 0, takeFor = 0;
  bool rising = false;
  float riseFor = 0, stillFor = 0, stopIn = 0;
  int comes = 0;
  bool happy = false;
  bool remembered = false;
  char const* why = nullptr;
  static char const* NeverLine(char const* never) {
    std::string_view n = never;
    if (n.find("score upload") != std::string_view::npos) return "I can't~ \"No score upload if they helped\" is off!";
    if (n.find("campaign") != std::string_view::npos) return "not in a campaign mission, sorry~";
    if (n.find("TriickSaber") != std::string_view::npos) return "your TriickSaber won't share its sabers~";
    return "sorry, I can't...";
  }
  bool rolled = false;
  float t = 0;
};
PALSABER_INTENTION(HandSaber);
}
}
