#include <algorithm>
#include <cmath>
#include <string>

#include "Brain/Intention.hpp"
#include "Brain/Personality.hpp"
#include "Brain/PlayUrge.hpp"
#include "Brain/SongShow.hpp"
#include "Core/Song.hpp"
#include "Npc/Companion.hpp"
#include "Npc/HandHaptics.hpp"
#include "Npc/HandOver.hpp"
#include "Npc/PlayerHands.hpp"
#include "Npc/SaberControl.hpp"
#include "Npc/SaberPlayDriver.hpp"
#include "Npc/SpectatorSpot.hpp"
#include "Npc/Voice.hpp"
#include "Npc/Spectator.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
using namespace M;
namespace Drv = SaberPlayDriver;

constexpr float kSpotX = 1.45f, kSpotZ = 0.75f;
constexpr float kReach = 0.24f;
constexpr float kStill = 1.2f, kFor = 0.3f;
constexpr float kBusy = 5.0f;
constexpr float kLastAsk = 40;

float FaceTowards(V3 from, V3 to) { return std::atan2(to.x - from.x, to.z - from.z) * RAD; }
bool Ours(Song::Now const& s) { return s.active && !s.multiplayer && !s.replay && !s.rotating && !s.customGeometry && !s.campaign; }

class AskSaber : public Intention {
 public:
  char const* Id() const override { return "ask-saber"; }

  float Utility(Actor const& a) const override {
    auto const& w = a.Now();
    if (w.context != GameContext::Song || w.busyMoving || w.posture != Posture::Standing) return 0;
    if (Drv::Active() || Drv::OfferPending() || HandOver::HasPending()) return 0;
    if (SongShow::Planned(a) != SongShow::Show::Ask) return 0;
    auto song = Song::Current();
    if (!Ours(song) || song.paused) return 0;
    if (song.length - song.time < kLastAsk * std::max(0.5f, song.songSpeed)) return SongShow::GiveUp(SongShow::Show::Ask, "no calm moment to ask"), 0;
    if (song.time < SongShow::StartAfter()) return SongShow::Waiting(SongShow::Show::Ask, "too early"), 0;
    if (Spectator::Tense()) return SongShow::Waiting(SongShow::Show::Ask, "player health is low"), 0;
    if (w.densityAhead * song.songSpeed > kBusy) return SongShow::Waiting(SongShow::Show::Ask, "too many notes"), 0;
    return SongShow::Now(SongShow::Show::Ask);
  }

  void Begin(Actor& a) override {
    walker = dynamic_cast<Drv::Walker*>(&a);
    phase = Phase::Walk;
    t = 0, hand = 0, asks = 0, near[0] = near[1] = 0;
    seen[0] = seen[1] = false;
    yes = false;
    if (!walker || a.Now().context != GameContext::Song || !Ours(Song::Current())) {
      phase = Phase::Over;
      return;
    }
    side = a.Position().x < 0 ? -1.0f : 1.0f;
    V3 spot = v3(side * kSpotX, 0, kSpotZ);
    walker->WalkToSpot(spot, FaceTowards(spot, flat(a.PlayerHead())), 1.4f);
    a.Face(Expression::Shy, 0.4f, 3);
    step = "coming to ask for a saber";
  }

  Status Tick(Actor& a, float dt) override {
    auto song = Song::Current();
    if (a.Now().context != GameContext::Song || !song.active) return Status::Done;
    if (song.paused || dt <= 0) return Status::Running;
    if (HandOver::HasPending() || HandOver::Catching() || Drv::Active()) {
      yes = yes || phase != Phase::Over;
      hand = std::max(0.0f, hand - dt / 0.25f);
      return HandOver::Catching() ? Status::Running : Status::Done;
    }
    t += dt;
    switch (phase) {
      case Phase::Walk:
        if (a.Moving()) return t < 12 ? Status::Running : Status::Done;
        SongShow::Happened(a, SongShow::Show::Ask, "asked for a saber");
        SongShow::asked = true;
        a.Loop("Idle_Loop", 0.3f);
        Ask(a);
        return Status::Running;
      case Phase::Asking: {
        hand = std::min(1.0f, hand + dt / 0.5f);
        a.HoldOutHand(right, a.PlayerHead(), smoothstep(hand));
        if ((look -= dt) <= 0) {
          look = Rng::Range(0.9f, 1.8f);
          V3 saber;
          if ((atSaber = !atSaber) && SaberControl::PlayerHandPose(SongShow::SaberOnHerSide(a), &saber, nullptr)) a.LookAt(saber, look + 0.3f);
          else a.LookAtPlayer(look + 0.3f);
        }
        if (int h = Given(dt); h >= 0) {
          yes = true;
          HandHaptics::Tap(h, true);
          Drv::OfferHand(h, true);
          a.Face(Expression::Joy, 1, 2.5f);
          a.FaceMicro(MicroKind::BrowFlash, 1);
          a.Say(Rng::Chance(0.5f) ? "really? yay!" : "thank you!");
          if (auto c = Companion::Instance()) c->ForceIntention("steal-saber");
          return Status::Done;
        }
        if (t < wait) return Status::Running;
        if (asks == 1 && !Rng::Chance(0.3f * a.Feel().mischief)) return Ask(a), Status::Running;
        return No(a);
      }
      case Phase::Letdown:
        hand = std::max(0.0f, hand - dt / 0.7f);
        if (hand > 0) a.HoldOutHand(right, a.PlayerHead(), smoothstep(hand));
        if (t < wait) return Status::Running;
        {
          Spot p = SpectatorSpot::Pick(side);
          walker->WalkToSpot(p.pos, p.yaw, 1.4f);
        }
        phase = Phase::Over;
        t = 0;
        step = "back to watching";
        return Status::Running;
      case Phase::Over:
        return a.Moving() && t < 12 ? Status::Running : Status::Done;
    }
    return Status::Done;
  }

  void End(Actor& a) override {
    if (walker && a.Now().context == GameContext::Song) walker->KeepOutRadius(2.0f);
    if (!yes) a.Face(Expression::Neutral);
  }
  bool Interruptible() const override { return false; }
  float Cooldown() const override { return 20; }

 private:
  enum class Phase { Walk, Asking, Letdown, Over };

  void Ask(Actor& a) {
    right = side > 0;
    asks++;
    t = 0;
    wait = Rng::Range(5, 8);
    look = 1.2f, atSaber = false;
    a.LookAtPlayer(1.6f);
    a.Face(asks == 1 ? Expression::Shy : Expression::Sad, asks == 1 ? 0.5f : 0.35f, wait);
    a.HeadTilt(3, side * (asks == 1 ? 9.0f : -10.0f), 2.5f);
    static char const* const kFirst[] = {"can I play too~?", "hm? can I?", "may I...?", "one saber for me?"};
    static char const* const kAgain[] = {"pleaaase?", "just a little?", "hm~? please?"};
    static int last = -1, lastAgain = -1;
    int& l = asks == 1 ? last : lastAgain;
    int n = asks == 1 ? 4 : 3;
    l = l < 0 ? Rng::RangeInt(0, n - 1) : (l + Rng::RangeInt(1, n - 1)) % n;
    Voice::Play(Voice::Sound::Hm);
    a.Say(asks == 1 ? kFirst[l] : kAgain[l]);
    phase = Phase::Asking;
    step = asks == 1 ? "asks for a saber" : "asks again";
  }

  int Given(float dt) {
    auto c = Companion::Instance();
    V3 palm;
    if (!c || hand < 0.7f || !c->Palm(right, palm)) return -1;
    PlayerHands::Update();
    for (int h : {0, 1}) {
      auto k = PlayerHands::Get(h);
      V3 at, way;
      if (!k) {
        near[h] = 0, seen[h] = false;
        continue;
      }
      at = k->get_position(), way = k->get_forward();
      if (auto view = k->__cordl_internal_get__viewAnchorTransform()) at = view->get_position(), way = view->get_forward();
      float along = std::clamp(dot(sub(palm, at), norm(way)), 0.0f, 1.0f);
      V3 on = add(at, mul(norm(way), along));
      float speed = seen[h] ? len(sub(on, was[h])) / dt : 9.0f;
      was[h] = on, seen[h] = true;
      near[h] = len(sub(on, palm)) < kReach && speed < kStill ? near[h] + dt : 0;
      if (near[h] < kFor) continue;
      for (int s : {0, 1})
        if (SaberControl::HeldInHand(s) == h && SaberControl::CanTake(s)) return h;
    }
    return -1;
  }

  Status No(Actor& a) {
    auto& m = a.Feel();
    m.play = std::max(0.0f, m.play - PlayUrge::kNotNow);
    bool pouts = Rng::Chance(std::clamp(0.75f - 0.6f * m.valence, 0.15f, 0.8f));
    a.LookAtPlayer(1.2f);
    a.Face(pouts ? Expression::Angry : Expression::Relaxed, pouts ? 0.4f : 0.6f, 3);
    a.HeadTilt(pouts ? 10 : 5, 0, 1.4f);
    a.Say(pouts ? (Rng::Chance(0.5f) ? "mou... okay" : "hmph. later then") : Rng::Chance(0.5f) ? "...next time!" : "okay, you play~");
    phase = Phase::Letdown;
    t = 0;
    wait = 1.3f;
    step = "declined";
    return Status::Running;
  }

  Drv::Walker* walker = nullptr;
  Phase phase = Phase::Over;
  float t = 0, wait = 6, hand = 0, look = 0, side = 1;
  float near[2] = {0, 0};
  V3 was[2];
  bool seen[2] = {false, false};
  int asks = 0;
  bool right = true, atSaber = false, yes = false;
};
PALSABER_INTENTION(AskSaber);
}
}
