#include <algorithm>
#include <cmath>
#include <string>

#include "Brain/Intention.hpp"
#include "Brain/Personality.hpp"
#include "Core/Song.hpp"
#include "Npc/GestureAnswers.hpp"
#include "Npc/SaberPlayDriver.hpp"
#include "Npc/Voice.hpp"
#include "UnityEngine/Time.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
using namespace M;

constexpr float kBack = 1.6f;
constexpr float kPeekBack = 0.95f;
constexpr float kPeekCalm = 3.5f;
constexpr float kForget = 900;

float FaceTowards(V3 from, V3 to) { return std::atan2(to.x - from.x, to.z - from.z) * RAD; }

class BehindYou : public Intention {
 public:
  char const* Id() const override { return "behind-you"; }
  float Utility(Actor const&) const override { return 0; }
  bool Interruptible() const override { return false; }
  float Cooldown() const override { return 0; }

  void Begin(Actor& a) override {
    walker = dynamic_cast<SaberPlayDriver::Walker*>(&a);
    if (SaberPlayDriver::PeekOffer().kind == SaberPlayDriver::OfferKind::Hand) {
      SaberPlayDriver::TakeOffer();
    }
    auto& m = a.Feel();
    float now = UnityEngine::Time::get_realtimeSinceStartup();
    if (now - lastAt > kForget) often = 0;
    lastAt = now;
    often = std::min(often + 1, 4);
    if (often > 1) m.On(Feel::BehindYouTooOften, CurrentPersonality().mood, often - 1);

    float w[kLooks] = {0.5f + 0.8f * (1 - m.valence) + 0.2f * CurrentPersonality().shyness, 0.5f + 0.5f * m.mischief, 0.25f + 0.7f * m.affection * m.valence};
    if (often > 2) w[Fine] = 0;
    look = Roll(w, look);
    sulks = Rng::Chance(std::clamp((look == Fine ? 0.05f : 0.3f) + 0.5f * (0.6f - m.valence) + 0.12f * (often - 1), 0.03f, 0.9f));
    sulkFor = sulks ? Rng::Range(14, 28) + 6 * (often - 1) : 0;
    GestureAnswers::sulking = true;
    a.LookAtPlayer(1.6f);
    static char const* const kLines[kLooks][3] = {{"aww... okay", "...am I in the way?", "oh... sorry"}, {"mou! fine", "hmph. behind you, then", "hey~! ...fine"}, {"okay okay~", "hehe, got it!", "I've got your back~"}};
    int& l = lines[look];
    l = l < 0 ? Rng::RangeInt(0, 2) : (l + Rng::RangeInt(1, 2)) % 3;
    switch (look) {
      case Hurt:
        a.Face(Expression::Sad, 0.8f, 4);
        a.HeadTilt(12, 0, 1.6f);
        break;
      case Pouts:
        a.Face(Expression::Angry, 0.55f, 4);
        a.HeadTilt(2, a.Position().x < 0 ? -9.0f : 9.0f, 1.4f);
        break;
      default:
        a.Face(Expression::Joy, 0.7f, 3);
        a.FaceMicro(MicroKind::BrowFlash);
        break;
    }
    a.Say(kLines[look][l]);
    phase = Phase::React;
    t = 0;
    wait = Rng::Range(0.7f, 1.2f);
    side = a.Position().x < 0 ? -1.0f : 1.0f;
    step = "sent behind player";
  }

  Status Tick(Actor& a, float dt) override {
    auto const& w = a.Now();
    auto song = Song::Current();
    if (w.context != GameContext::Song || !song.active) return Status::Done;
    if (song.paused || dt <= 0) return Status::Running;
    t += dt;
    switch (phase) {
      case Phase::React:
        if (t < wait) return Status::Running;
        if (w.stayPut || !walker || w.posture != Posture::Standing) {
          return Status::Done;
        }
        Go(a, kBack, Rng::Range(0.35f, 0.7f));
        phase = Phase::Walk;
        step = "going behind player";
        return Status::Running;
      case Phase::Walk:
        if (a.Moving() && t < 14) return Status::Running;
        if (len(flat(sub(a.Position(), spot))) > 0.6f && tries++ < 2) return Go(a, kBack, std::abs(spot.x)), Status::Running;
        if (sulkFor > 0) Sulk(a);
        else CheerUp(a);
        return Status::Running;
      case Phase::Sulk:
        if (t < sulkFor) {
          if ((glance -= dt) <= 0) {
            glance = Rng::Range(4, 8);
            if (Rng::Chance(0.35f)) a.LookAtPlayer(1.0f);
            else a.LookAt(add(a.Position(), v3(side * 1.2f, 0.7f, 0.8f)), glance);
          }
          return Status::Running;
        }
        a.Say(Rng::Chance(0.5f) ? "...okay, go go!" : "hm. you're good though");
        CheerUp(a);
        return Status::Running;
      case Phase::There:
        if ((glance -= dt) <= 0) {
          glance = Rng::Range(3, 6);
          if (Rng::Chance(0.5f)) a.LookAtPlayer(glance);
          else a.LookAt(v3(Rng::Jitter(0.6f), 1.2f, 6), glance);
        }
        if (w.musicPlaying && w.bpm > 20) a.AnimSpeed(std::clamp(w.bpm * song.songSpeed / 120, 0.7f, 1.4f));
        if (t > nextLoop) Groove(a);
        if (t > nextPeek && w.densityAhead * song.songSpeed < kPeekCalm && song.length - song.time > 15) {
          a.AnimSpeed(1);
          peekSide = Rng::Chance(0.7f) ? -peekSide : peekSide;
          Go(a, kPeekBack, 0.42f, peekSide);
          phase = Phase::PeekWalk;
          step = "coming to look over player's shoulder";
        }
        return Status::Running;
      case Phase::PeekWalk:
        if (a.Moving() && t < 5) return Status::Running;
        phase = Phase::Peek;
        t = 0;
        wait = Rng::Range(2.0f, 3.5f);
        a.LookAt(v3(0, 1.2f, 6), wait);
        a.HeadTilt(-3, peekSide * -11, wait);
        a.Face(Rng::Chance(0.5f) ? Expression::Joy : Expression::Surprised, 0.5f, wait);
        if (!Voice::Play(Rng::Chance(0.5f) ? Voice::Sound::Hm : Voice::Sound::Giggle)) a.Say("hm~?");
        step = "looking over player's shoulder";
        return Status::Running;
      case Phase::Peek:
        if (t < wait && w.densityAhead * song.songSpeed < 1.6f * kPeekCalm) return Status::Running;
        Go(a, kBack, Rng::Range(0.35f, 0.7f), peekSide);
        phase = Phase::Walk;
        step = "stepping back";
        return Status::Running;
    }
    return Status::Done;
  }

  void End(Actor& a) override {
    GestureAnswers::sulking = false;
    if (phase == Phase::Sulk) a.LookAtPlayer(0.8f);
    a.AnimSpeed(1);
    a.Face(Expression::Neutral);
    if (walker && a.Now().context == GameContext::Song) walker->KeepOutRadius(2.0f);
    if (!a.Moving() && a.Now().posture == Posture::Standing) a.Loop("Idle_Loop", 0.35f);
  }

 private:
  enum class Phase { React, Walk, Sulk, There, PeekWalk, Peek };
  enum { Hurt, Pouts, Fine, kLooks };

  static int Roll(float (&w)[kLooks], int last) {
    if (last >= 0) w[last] *= 0.25f;
    float sum = 0;
    for (float x : w) sum += x;
    float r = Rng::Range(0.0f, sum);
    for (int i = 0; i < kLooks; i++)
      if ((r -= w[i]) <= 0) return i;
    return Pouts;
  }
  void Go(Actor& a, float back, float out, float to = 0) {
    float s = to != 0 ? to : side;
    V3 you = flat(a.PlayerHead());
    you = v3(std::clamp(you.x, -0.5f, 0.5f), 0, std::clamp(you.z, -0.5f, 0.5f));
    spot = add(you, v3(s * out, 0, -back));
    if (phase != Phase::Walk) tries = 0;
    t = 0;
    walker->WalkToSpot(spot, FaceTowards(spot, v3(0, 0, 4)), std::max(0.7f, len(spot) - 0.05f));
    a.SetWalkSpeed(back == kPeekBack ? 0.8f : 1.15f);
  }
  void Sulk(Actor& a) {
    phase = Phase::Sulk;
    t = 0, glance = 0;
    a.Loop(a.HasAnim("Idle_FoldArms_Loop") ? "Idle_FoldArms_Loop" : "Idle_Loop", 0.4f);
    a.Face(Expression::Angry, 0.35f, sulkFor);
    Voice::Play(Voice::Sound::Pout);
    step = "sulking behind player";
  }
  void CheerUp(Actor& a) {
    if (GestureAnswers::sulking) ((void)0);
    GestureAnswers::sulking = false;
    sulkFor = 0;
    phase = Phase::There;
    t = 0, glance = 1;
    nextPeek = Rng::Range(18, 45) * (1.3f - 0.6f * a.Feel().mischief);
    a.Face(Expression::Joy, 0.45f, 6);
    Groove(a);
    step = "cheering behind player";
  }
  void Groove(Actor& a) {
    static char const* const kLoops[] = {"Idle_Loop", "Groove_Clap_Loop", "Groove_Bounce_Loop", "Groove_Step_Loop"};
    int next = -1, n = 0;
    for (int i = 0; i < 4; i++)
      if (i != loop && a.HasAnim(kLoops[i]) && Rng::RangeInt(0, n++) == 0) next = i;
    if (next >= 0) loop = next;
    nextLoop = t + Rng::Range(8, 16);
    a.Loop(kLoops[loop], 0.4f);
  }

  SaberPlayDriver::Walker* walker = nullptr;
  Phase phase = Phase::React;
  V3 spot{0, 0, -1.6f};
  float t = 0, wait = 1, side = 1, glance = 0, sulkFor = 0, nextPeek = 30, nextLoop = 0, peekSide = 1, lastAt = -1e9f;
  int often = 0, look = -1, tries = 0, loop = 0;
  int lines[kLooks] = {-1, -1, -1};
  bool sulks = false;
};
PALSABER_INTENTION(BehindYou);
}
}
