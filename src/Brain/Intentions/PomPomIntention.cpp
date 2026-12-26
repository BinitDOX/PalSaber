#include <algorithm>
#include <cmath>

#include "Brain/HardParts.hpp"
#include "Brain/Intention.hpp"
#include "Brain/Personality.hpp"
#include "Core/SongEndMoment.hpp"
#include "Brain/SongShow.hpp"
#include "Core/Song.hpp"
#include "Core/Tempo.hpp"
#include "Npc/HandProps.hpp"
#include "Npc/HighFive.hpp"
#include "Npc/PomPoms.hpp"
#include "Npc/SaberPlayDriver.hpp"
#include "Npc/Spectator.hpp"
#include "Npc/Voice.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
using HandProps::Kind;
constexpr float kBehindOut = 0.60f, kBehindIn = 0.75f;
constexpr char const* kRoutines[] = {"Cheer_Up_Loop", "Cheer_Alternate_Loop", "Cheer_Side_Loop", "Cheer_Shake_Loop"};
constexpr int kRoutineCount = 4;
constexpr int kMaxPerMap = 2;

float boost = 0;
bool worthIt = false;
int celebrateFor = -1;

bool HardAhead(float within) {
  HardParts::Part p;
  return HardParts::Next(p) && p.start - Song::Current().time < within;
}

class PomPom : public Intention {
 public:
  char const* Id() const override { return "pom-poms"; }

  float Utility(Actor const& a) const override {
    auto const& w = a.Now();
    if (!Ready(a) || w.busyMoving || HandProps::HandsBusy()) return 0;
    if (w.context == GameContext::Menu) return WantsToCelebrate(a) ? 3.0f : 0.0f;
    if (w.context != GameContext::Song || w.posture != Posture::Standing || Spectator::Tense() || Spectator::CloseCall() || HardAhead(15)) return 0;
    auto s = Song::Current();
    if (!s.active || s.paused) return 0;
    if (w.songEndCount != mapCount || s.time < mapTime - 1) {
      mapCount = w.songEndCount;
      rounds = 0;
      worthIt = false;
    }
    mapTime = s.time;
    if (rounds >= kMaxPerMap || (rounds == 0 && SongShow::Planned(a) != SongShow::Show::PomPoms)) return 0;
    if (rounds == 0) nextAt = SongShow::StartAfter();
    if (s.time < 8 || s.length - s.time < 15) return 0;
    if (s.time < nextAt && !(worthIt && s.time > nextAt * 0.4f)) return 0;
    if (SaberPlayDriver::ArmBusy() || SaberPlayDriver::PeekOffer().kind != SaberPlayDriver::OfferKind::None) return 0;
    return SongShow::Now(SongShow::Show::PomPoms);
  }

  void Begin(Actor& a) override {
    phase = Phase::Done;
    auto const& w = a.Now();
    if (!Ready(a) || a.Moving() || SaberPlayDriver::ArmBusy() || (w.context != GameContext::Song && w.context != GameContext::Menu)) return;
    inMenu = w.context == GameContext::Menu;
    endCount = w.songEndCount;
    nudges = w.nudges;
    if (inMenu) celebrateFor = endCount;
    HandProps::Reserve(Kind::PomPoms);
    left = inMenu ? Rng::Range(5, 8) : Rng::Range(14, 26);
    boost = 0;
    worthIt = false;
    routine = -1;
    if (w.posture == Posture::Seated) {
      a.StandUp();
      phase = Phase::GettingUp;
      step = "getting up to cheer";
    } else {
      TakeOut(a);
    }
  }

  Status Tick(Actor& a, float dt) override {
    float was = t;
    t += dt;
    if (phase != Phase::In && HandProps::Active() != Kind::PomPoms) return Status::Done;
    switch (phase) {
      case Phase::GettingUp:
        if (a.Moving()) return Status::Running;
        if (a.Now().posture != Posture::Standing) return Status::Done;
        TakeOut(a);
        return Status::Running;

      case Phase::Out:
        if (was < kBehindOut && t >= kBehindOut) HandProps::Show(Kind::PomPoms);
        if (!a.OnceDone()) return Status::Running;
        phase = Phase::Cheering;
        pos = 0;
        if (inMenu) boost = 1;
        step = "cheering";
        return Status::Running;

      case Phase::Cheering: {
        left -= dt;
        if (left <= 0 || Enough(a) || Spectator::CloseCall() || HardAhead(4.5f)) {
          a.AnimSpeed(1);
          a.Loop("Idle_Loop", 0.25f);
          a.Once("Cheer_In", 0.3f);
          phase = Phase::In;
          t = 0;
          step = "putting the pom poms away";
          return Status::Running;
        }
        if (jumping) {
          if (!a.OnceDone()) return Status::Running;
          jumping = false;
          pos = 0;
        }
        if (boost > 0) {
          boost = 0;
          jumping = true;
          left = std::max(left, 5.0f);
          a.AnimSpeed(1);
          a.Once("Cheer_Jump", 0.15f);
          a.Face(Expression::Joy, 1, 2.5f);
          return Status::Running;
        }
        if ((routineLeft -= dt) <= 0) NextRoutine(a);
        KeepTheBeat(a, dt);
        if ((look -= dt) <= 0) {
          look = Rng::Range(3, 6);
          a.LookAtPlayer(look);
          a.Face(Expression::Joy, Rng::Range(0.6f, 1.0f), look);
          if (!inMenu && Song::Current().active) Voice::Cheer(Voice::Moment::Some);
        }
        return Status::Running;
      }

      case Phase::In:
        if (was < kBehindIn && t >= kBehindIn) HandProps::PutAway();
        if (!a.OnceDone()) return Status::Running;
        phase = Phase::Done;
        return Status::Done;

      case Phase::Done:
        break;
    }
    return Status::Done;
  }

  void End(Actor& a) override {
    if (HandProps::Active() == Kind::PomPoms) HandProps::Drop();
    a.AnimSpeed(1);
    if (phase != Phase::Done && !a.Moving() && a.Now().posture == Posture::Standing) a.Loop("Idle_Loop", 0.3f);
    if (phase != Phase::Done || t > 0) a.Feel().On(Feel::PomPomsDone, CurrentPersonality().mood);
    phase = Phase::Done;
    jumping = false;
    boost = 0;
  }
  bool Interruptible() const override { return phase == Phase::Done; }
  LeaveIt ForYou(Actor const&) const override { return phase == Phase::Done || phase == Phase::GettingUp ? LeaveIt::Now : LeaveIt::Soon; }
  void WrapUp(Actor&) override { left = boost = 0, jumping = false; }
  float Cooldown() const override { return 3; }

 private:
  enum class Phase { GettingUp, Out, Cheering, In, Done };

  static bool Ready(Actor const& a) {
    if (!HandProps::Available(Kind::PomPoms) || !a.HasAnim("Cheer_Out") || !a.HasAnim("Cheer_In") || !a.HasAnim("Cheer_Jump")) return false;
    return std::all_of(std::begin(kRoutines), std::end(kRoutines), [&](char const* r) { return a.HasAnim(r); });
  }
  static float Fancy(Actor const& a) {
    auto const& m = a.Feel();
    auto const& p = CurrentPersonality();
    return std::clamp((0.12f + 0.5f * m.valence * m.arousal) * p.Weight("pom-poms") * (1 - 0.5f * Tiredness(m.energy)), 0.03f, 0.75f);
  }
  bool WantsToCelebrate(Actor const& a) const {
    auto const& w = a.Now();
    if (w.lastResult != World::Result::Cleared || w.sinceSongEnded > 15 || HighFive::TakesCelebration()) return false;
    if (w.songEndCount != menuRolledFor) {
      menuRolledFor = w.songEndCount;
      celebrateFor = Rng::Chance(rounds > 0 ? 0.6f : 0.6f * Fancy(a)) ? w.songEndCount : -1;
      menuDone = false;
      if (celebrateFor == w.songEndCount) SongEndMoment::Want(SongEndMoment::Who::PomPoms);
    }
    return celebrateFor == w.songEndCount && !menuDone && SongEndMoment::Mine(SongEndMoment::Who::PomPoms);
  }

  void TakeOut(Actor& a) {
    if (inMenu) menuDone = true;
    else if (SongShow::Happened(a, SongShow::Show::PomPoms, "pom poms"); true) rounds++, nextAt = Song::Current().time + Rng::Range(45, 90);
    NextRoutine(a);
    a.Once("Cheer_Out", 0.25f);
    a.AnimSpeed(1);
    a.LookAtPlayer(3);
    a.Face(Expression::Joy, 0.9f, 3);
    if (!inMenu) Voice::Cheer(Voice::Moment::Some);
    a.Say(inMenu ? "you did it!" : Rng::Chance(0.5f) ? "go go!" : "let's go!");
    look = 2;
    jumping = false;
    phase = Phase::Out;
    t = 0;
    step = "taking out pom poms";
  }

  void NextRoutine(Actor& a) {
    int next = Rng::RangeInt(0, routine < 0 ? kRoutineCount - 1 : kRoutineCount - 2);
    if (routine >= 0 && next >= routine) next++;
    routine = next;
    routineLeft = Rng::Range(3.5f, 7.5f);
    pos = 0;
    a.Loop(kRoutines[routine], 0.25f);
  }

  void KeepTheBeat(Actor& a, float dt) {
    auto const& w = a.Now();
    float speed = 1.05f;
    if (w.musicPlaying && w.bpm > 20) {
      float bpm = w.bpm * (w.context == GameContext::Song ? Song::Current().songSpeed : 1);
      float f = Tempo::Octave(bpm, 80, 160);
      float off = w.beat * f - pos / 0.5f;
      off -= std::round(off);
      speed = bpm * f / 120 * (1 + std::clamp(off * 0.8f, -0.25f, 0.25f));
    }
    a.AnimSpeed(speed);
    pos += dt * speed;
  }

  bool Enough(Actor& a) const {
    auto const& w = a.Now();
    if (inMenu) return w.context != GameContext::Menu || w.nudges != nudges;
    if (w.songEndCount != endCount) return w.lastResult != World::Result::Cleared;
    return SaberPlayDriver::PeekOffer().kind != SaberPlayDriver::OfferKind::None || HighFive::WantedInMap(a);
  }

  Phase phase = Phase::Done;
  float t = 0, left = 0, look = 0, routineLeft = 0;
  float pos = 0;
  int routine = -1, endCount = 0, nudges = 0;
  bool inMenu = false, jumping = false;
  mutable bool menuDone = false;
  mutable int mapCount = -1, rounds = 0, menuRolledFor = -1;
  mutable float mapTime = 0, nextAt = 0;
};
PALSABER_INTENTION(PomPom);
}

void PomPoms::Boost(float strength) {
  worthIt = true;
  if (HandProps::Showing(Kind::PomPoms)) boost = std::max(boost, strength);
}
bool PomPoms::Celebrating(int songEndCount) { return celebrateFor == songEndCount; }
}
