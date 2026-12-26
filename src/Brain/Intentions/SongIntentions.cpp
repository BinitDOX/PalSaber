#include <algorithm>
#include <cmath>

#include "Npc/HeadPat.hpp"

#include "Brain/Intention.hpp"
#include "Brain/Personality.hpp"
#include "Config.hpp"
#include "Core/FinallyBeat.hpp"
#include "Core/SongEndMoment.hpp"
#include "Npc/HighFive.hpp"
#include "Npc/PomPoms.hpp"
#include "Npc/Spectator.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
bool InSong(Actor const& a) { return a.Now().context == GameContext::Song; }
bool Free(Actor const& a) { return !a.Now().busyMoving && a.Now().posture == Posture::Standing; }

class Reposition : public Intention {
 public:
  char const* Id() const override { return "reposition"; }
  float Utility(Actor const& a) const override {
    if (!InSong(a) || !Free(a) || a.Now().stayPut || a.Now().calmAhead < 6 || Spectator::Tense()) return 0;
    auto& m = a.Feel();
    return 0.05f + 0.35f * m.boredom + (a.Now().sinceLastMove > 60 ? 0.15f : 0);
  }
  void Begin(Actor& a) override {
    a.WalkToRandomStandSpot();
    step = "finding a better view";
  }
  Status Tick(Actor& a, float) override { return a.Moving() ? Status::Running : Status::Done; }
  void End(Actor& a) override { a.Feel().On(Feel::NewSpot, CurrentPersonality().mood); }
  bool Interruptible() const override { return false; }
  float Cooldown() const override { return 45; }
};
PALSABER_INTENTION(Reposition);

class Console : public Intention {
 public:
  char const* Id() const override { return "console"; }
  float Utility(Actor const& a) const override {
    auto& w = a.Now();
    if (w.context != GameContext::Menu || w.lastResult != World::Result::Failed || w.sinceSongEnded > 45) return 0;
    if (w.songEndCount == consoledFor) return 0;
    if (w.busyMoving) return 0;
    return 0.6f + 0.4f * a.Feel().affection;
  }
  void Begin(Actor& a) override {
    consoledFor = a.Now().songEndCount;
    phase = 0;
    t = 0;
    style = Pick(a);
    secondPat = style == Style::Pat && Rng::Chance(0.5f);
    steppedIn = false, standTries = 0, walkTries = 0;
    lingerUntil = Rng::Range(7.5f, 10.0f);
    static char const* kNames[] = {"pat", "nod", "shrug", "close", "glance", "nothing"};
    if (style == Style::Glance || style == Style::Nothing) {
      step = style == Style::Glance ? "a sympathetic look" : "no reaction";
      phase = 3;
      if (style == Style::Glance) {
        a.LookAtPlayer(2.0f);
        a.Face(Expression::Sad, 0.45f, 1.8f);
        a.HeadTilt(3, Rng::Chance(0.5f) ? 6.0f : -6.0f, 1.6f);
      }
      return;
    }
    if (a.Now().posture == Posture::Seated) a.StandUp();
    step = "coming to console player";
  }
  Status Tick(Actor& a, float dt) override {
    switch (phase) {
      case 0:
        if (a.Moving()) return Status::Running;
        if (a.Now().posture == Posture::Seated && standTries++ < 2) return a.StandUp(), Status::Running;
        a.WalkNearPlayer();
        phase = 1;
        return Status::Running;
      case 1:
        if (a.Moving()) return Status::Running;
        if (style == Style::Pat && a.Now().posture == Posture::Seated && standTries < 2) return phase = 0, Status::Running;
        if (style == Style::Pat && !steppedIn) {
          float stand = a.PrepareHeadPat();
          M::V3 to = M::flat(M::sub(a.PlayerHead(), a.Position()));
          float d = M::len(to);
          if (d > 2.5f && walkTries++ < 1) return a.WalkNearPlayer(), Status::Running;
          steppedIn = true;
          if (d > stand + 0.03f && d <= 2.5f) {
            M::V3 dir = M::norm(to);
            a.WalkStraightTo(M::add(a.Position(), M::mul(dir, d - stand)), std::atan2(dir.x, dir.z) * M::RAD, 0.45f);
            return Status::Running;
          }
        }
        a.Loop("Idle_Loop", 0.4f);
        a.LookAtPlayer(4);
        if (style == Style::Shrug) a.Face(Expression::Relaxed, 0.5f, 1.5f);
        else if (a.Feel().valence < 0.35f && Rng::Chance(0.3f)) a.Face(Expression::Cry, 0.6f, 2.8f);
        else a.Face(Expression::Sad, 0.6f, 1.5f);
        switch (style) {
          case Style::Pat:
            a.PatPlayerHead(2.6f);
            a.Say("there there");
            break;
          case Style::Nod:
            a.Once("Yes", 0.2f);
            a.Say(Rng::Chance(0.5f) ? "you'll get it!" : "almost had it!");
            break;
          case Style::Shrug:
            a.Once("Shrug", 0.25f);
            a.Say(Rng::Chance(0.5f) ? "that one's tough~" : "eh, happens");
            break;
          default:
            a.HeadTilt(4, Rng::Chance(0.5f) ? 9.0f : -9.0f, 2.5f);
            a.Say("...");
            break;
        }
        phase = 2;
        t = 0;
        return Status::Running;
      case 2: {
        t += dt;
        auto at = [&](float s) { return t >= s && t - dt < s; };
        if (at(2.8f)) a.Face(Expression::Joy, 0.6f, 2);
        if (at(4.6f)) {
          a.LookAtPlayer(3.5f);
          if (style != Style::Close) a.HeadTilt(4, Rng::Chance(0.5f) ? 9.0f : -9.0f, 2.5f);
          a.Face(Expression::Relaxed, 0.5f, 2.5f);
        }
        if (at(6.4f) && (secondPat || Rng::Chance(0.35f))) {
          if (secondPat) a.PatPlayerHead(1.8f);
          a.Say(Rng::Chance(0.5f) ? "you'll get it next time" : "one more try?");
        }
        if (at(8.0f)) a.Face(Expression::Joy, 0.5f, 2);
        return t < lingerUntil ? Status::Running : Status::Done;
      }
      default:
        t += dt;
        return t < (style == Style::Glance ? 2.0f : 0.1f) ? Status::Running : Status::Done;
    }
  }
  void End(Actor& a) override {
    if (style != Style::Nothing) a.Feel().On(Feel::Consoled, CurrentPersonality().mood);
  }
  bool Interruptible() const override { return false; }
  LeaveIt ForYou(Actor const&) const override { return phase == 2 && style == Style::Pat && t < 2.8f ? LeaveIt::Soon : LeaveIt::Now; }
  float Cooldown() const override { return 5; }

 private:
  enum class Style { Pat, Nod, Shrug, Close, Glance, Nothing };
  bool steppedIn = false;
  int standTries = 0, walkTries = 0;

  static Style Pick(Actor& a) {
    auto& m = a.Feel();
    float w[6] = {
        0.20f + 0.35f * m.affection,
        a.HasAnim("Yes") ? 0.15f + 0.25f * m.valence : 0,
        a.HasAnim("Shrug") ? 0.08f + 0.2f * m.mischief : 0,
        0.12f + 0.15f * m.affection,
        0.08f + 0.12f * (1 - m.energy),
        0.05f + 0.10f * (1 - m.affection) + 0.1f * Tiredness(m.energy),
    };
    float sum = 0;
    for (float x : w) sum += x;
    float r = Rng::Range(0.0f, sum);
    for (int i = 0; i < 6; i++) {
      if (r < w[i]) return (Style)i;
      r -= w[i];
    }
    return Style::Close;
  }

  int consoledFor = -1;
  int phase = 0;
  float t = 0, lingerUntil = 9;
  bool secondPat = false;
  Style style = Style::Pat;
};
PALSABER_INTENTION(Console);

class Celebrate : public Intention {
 public:
  char const* Id() const override { return "celebrate"; }
  float Utility(Actor const& a) const override {
    auto& w = a.Now();
    if (w.context != GameContext::Menu || w.lastResult != World::Result::Cleared || w.sinceSongEnded > 20 || !Free(a))
      return 0;
    if (w.songEndCount == celebratedFor) return 0;
    if (HighFive::TakesCelebration()) return 0;
    SongEndMoment::Want(SongEndMoment::Who::Celebrate);
    if (!SongEndMoment::Mine(SongEndMoment::Who::Celebrate)) return 0;
    if (FinallyBeat::JustCelebrated()) return 0;
    if (!a.HasAnim("Dance_Loop")) return 0;
    return 0.4f + 0.5f * a.Feel().valence;
  }
  void Begin(Actor& a) override {
    timer = Rng::Range(3, 6);
    celebratedFor = a.Now().songEndCount;
    if (a.Now().musicPlaying) {
      a.Loop("Dance_Loop", 0.3f);
      a.AnimSpeed(1.15f);
    } else if (a.HasAnim("Yes") && !a.Moving()) {
      a.Once("Yes", 0.2f);
      a.HeadTilt(-6, Rng::Jitter(8), 1.2f);
    }
    a.Face(Expression::Joy, 1, 0);
    if (Rng::Chance(0.5f)) a.FaceMicro(MicroKind::BrowFlash);
    a.Say(Rng::Chance(0.5f) ? "you did it!" : "yay!");
    step = "celebrating";
  }
  Status Tick(Actor&, float dt) override { return (timer -= dt) > 0 ? Status::Running : Status::Done; }
  void End(Actor& a) override {
    a.AnimSpeed(1);
    a.Face(Expression::Neutral);
    if (!a.Moving()) a.Loop(a.Now().posture == Posture::Seated ? "Sitting_Idle_Loop" : "Idle_Loop", 0.4f);
  }
  bool Interruptible() const override { return false; }
  LeaveIt ForYou(Actor const&) const override { return LeaveIt::Now; }
  float Cooldown() const override { return 30; }

 private:
  float timer = 0;
  int celebratedFor = -1;
};
PALSABER_INTENTION(Celebrate);
}
}
