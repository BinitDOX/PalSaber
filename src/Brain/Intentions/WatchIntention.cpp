#include <algorithm>
#include <cmath>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "Brain/CloseCall.hpp"
#include "Brain/ComboHype.hpp"
#include "Brain/HardParts.hpp"
#include "Brain/Intention.hpp"
#include "Brain/OnTheBeat.hpp"
#include "Brain/Personality.hpp"
#include "Core/Song.hpp"
#include "Npc/HandOver.hpp"
#include "Npc/HighFive.hpp"
#include "Npc/Liveliness.hpp"
#include "Npc/Rivalry.hpp"
#include "Npc/SaberPlayDriver.hpp"
#include "Npc/Singing.hpp"
#include "Npc/Spectator.hpp"
#include "Npc/Voice.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
constexpr float kDense = 6.0f;
constexpr float kPassage = 8.0f;
constexpr float kPassageNotes = 4.0f;
constexpr float kWowAgain = 75.0f;

float Notes(World const& w) { return w.densityAhead * std::max(0.5f, Song::Current().songSpeed); }

class Groove : public WatchMove {
 public:
  Groove(char const* state, float calm, float dense) : state(state), calm(calm), dense(dense) {}
  char const* Id() const override { return state; }
  Size Kind() const override { return Size::Medium; }
  float Cooldown() const override { return 75; }
  float Weight(Actor const& a, float) const override {
    if (!a.HasAnim(state)) return 0;
    return calm + (dense - calm) * std::clamp((Notes(a.Now()) - 3) / (kDense - 3), 0.0f, 1.0f);
  }
  void Begin(Actor& a) override {
    left = Rng::Range(6, 11);
    beat = {};
    lastBar = Bar(a);
    a.Loop(state, 0.45f);
    if (Notes(a.Now()) > kDense) a.LookAtPlayer(3);
    else a.Face(Expression::Joy, Rng::Range(0.25f, 0.6f), left);
  }
  Status Tick(Actor& a, float dt) override {
    left -= dt;
    beat.Tick(a, dt);
    int bar = Bar(a);
    bool newBar = bar != lastBar;
    lastBar = bar;
    return left <= 0 && (newBar || left < -3) ? Status::Done : Status::Running;
  }

 private:
  static int Bar(Actor const& a) { return (int)std::floor(a.Now().beat / 4); }
  char const* state;
  float calm, dense, left = 0;
  int lastBar = 0;
  OnTheBeat beat;
};
struct Stepping : Groove { Stepping() : Groove("Groove_Step_Loop", 1.2f, 0.4f) {} };
struct Clapping : Groove { Clapping() : Groove("Groove_Clap_Loop", 1.0f, 0.5f) {} };
struct ArmUp : Groove { ArmUp() : Groove("Groove_ArmUp_Loop", 0.9f, 0.3f) {} };
struct Bouncing : Groove { Bouncing() : Groove("Groove_Bounce_Loop", 0.6f, 1.0f) {} };
struct Rooting : Groove { Rooting() : Groove("Groove_Root_Loop", 0.1f, 1.2f) {} };
struct Dancing : Groove { Dancing() : Groove("Dance_Loop", 1.2f, 0.6f) {} };
PALSABER_WATCH_MOVE(Stepping);
PALSABER_WATCH_MOVE(Clapping);
PALSABER_WATCH_MOVE(ArmUp);
PALSABER_WATCH_MOVE(Bouncing);
PALSABER_WATCH_MOVE(Rooting);
PALSABER_WATCH_MOVE(Dancing);

constexpr char const* kCheerLoops[] = {"Cheer_ClapHigh_Loop", "Cheer_Applause_Loop", "Cheer_Up_Loop", "Cheer_Alternate_Loop"};
constexpr char const* kWows[] = {"Wow_Cheeks", "Wow_Bow"};

constexpr float kSafe = 0.48f;
using CloseCall::kAlmostOut, CloseCall::kArmAgain, CloseCall::kTenseAgain;
constexpr float kTenseMost = 40;

float asked = 0;
bool askedHuge = false, watching = false, tense = false;
bool armed = true, closeCall = false;
bool lively = false;
bool warning = false;
float sinceTense = kTenseAgain, closeAge = 0;

bool ArmsTaken() { return SaberPlayDriver::ArmBusy() || HandOver::ArmBusy() || HighFive::ArmBusy(); }

class Watch : public Intention {
 public:
  char const* Id() const override { return "watch"; }
  float Utility(Actor const& a) const override {
    auto const& w = a.Now();
    if (w.context != GameContext::Song || w.busyMoving || w.posture != Posture::Standing) return 0;
    if (Spectator::CloseCall()) return 3.0f;
    if (HardParts::Part p; HardParts::Next(p) && p.start - Song::Current().time < p.lead + 5) return 1.5f;
    return 0.5f + 0.3f * std::min(1.0f, w.densityAhead / 6.0f);
  }
  void Begin(Actor& a) override {
    if (moves.empty())
      for (auto make : Liveliness::Registry()) moves.push_back(make());
    timer = Rng::Range(40, 70);
    glance = Rng::Range(2, 5);
    asked = 0;
    askedHuge = false;
    watching = true;
    current = nullptr;
    Liveliness::Breathe();
    Stand(a);
  }

  Status Tick(Actor& a, float dt) override {
    auto const& w = a.Now();
    if (w.context != GameContext::Song || w.posture != Posture::Standing) return Status::Done;
    if (dt <= 0) return Status::Running;
    lively = state == State::Moving || state == State::Cheer || state == State::Wow;
    timer -= dt;
    auto song = Song::Current();
    Rivalry::Feeling(a.Feel().mischief, a.Feel().affection);
    Liveliness::Tick(a, dt);
    bool was = watching;
    watching = !a.Moving() && !ArmsTaken();
    if (watching && !was) Liveliness::Breathe();
    if (!watching) {
      if (hyped) a.AnimSpeed(1), hyped = false, hype = 0;
      if (state != State::Standing) Stop(a);
      asked = 0;
      askedHuge = false;
      Glance(a, dt);
      return Status::Running;
    }
    if (Clutch(a, song, dt)) return Status::Running;
    if (Warn(a, song, dt)) return Status::Running;
    bool music = w.musicPlaying && w.bpm > 20;
    if ((state == State::Moving && !music) || (state != State::Standing && w.lastSongFailed)) Stop(a);
    bool impressed = CameThrough(song) && !Singing::Now() && Rng::Chance(std::min(0.95f, 0.75f * CurrentPersonality().reactToPlay));
    bool wow = askedHuge || (impressed && song.combo >= Liveliness::kBigCombo);
    if (impressed && !wow && Liveliness::AllowsCheer()) asked = std::max(asked, 0.8f);
    if ((asked > 0 || wow) && state != State::Wow && (wow || state != State::Cheer)) {
      if (wow ? !Wow(a, song, askedHuge ? "a huge combo" : "the hardest part without a miss") && Liveliness::AllowsCheer() : true)
        Cheer(a, std::max(asked, 0.8f * wow), song);
      asked = 0;
      askedHuge = false;
      return Status::Running;
    }
    asked = 0;
    askedHuge = false;
    if (state == State::Cheer || state == State::Wow) return Cheering(a, dt);

    Glance(a, dt);
    if (state == State::Moving) {
      if (current->Tick(a, dt) == Status::Done) Stop(a);
      return Status::Running;
    }
    if (timer <= 0) return Status::Done;
    if (w.calmAhead < 6) calmAsked = false;
    else if (!calmAsked && timer < 40 && !w.stayPut) {
      calmAsked = true;
      if (Rng::Chance(0.5f)) return Status::Done;
    }
    Hype(a, song, dt);
    if (music) Next(a, song);
    return Status::Running;
  }

  void End(Actor& a) override {
    watching = false;
    lively = false;
    asked = 0;
    askedHuge = false;
    if (state == State::Cheer || state == State::Wow) a.Face(Expression::Neutral);
    Stop(a);
  }
  bool Interruptible() const override { return state != State::Cheer && state != State::Wow && state != State::Warn && !Singing::Now(); }
  float Cooldown() const override { return 0; }

 private:
  enum class State { Standing, Moving, Cheer, Wow, Tense, Warn };

  void Stand(Actor& a) {
    state = State::Standing;
    step = "watching player";
    if (!a.Moving()) a.Loop(a.Now().posture == Posture::Seated ? "Sitting_Idle_Loop" : "Idle_Loop", 0.45f);
  }
  bool Clutch(Actor& a, Song::Now const& s, float dt) {
    if (state != State::Tense) {
      if (!s.active || !closeCall) return false;
      closeCall = false;
      Start(a, State::Tense, a.HasAnim("Groove_Root_Loop") ? "Groove_Root_Loop" : "Idle_Loop", kTenseMost, "tense, player health is low");
      a.AnimSpeed(0.3f);
      a.Face(Expression::Scared, 0.55f, 0);
      tense = true;
      ended = 0;
      return true;
    }
    if ((glance -= dt) <= 0) a.LookAtPlayer(glance = 2);
    if (!s.active) {
      auto result = a.Now().lastResult;
      ended += dt;
      if (result == World::Result::Failed) Mourn(a);
      else if (result == World::Result::Cleared) Celebrate(a, "player finished the map");
      else if (ended > 0.5f || result == World::Result::Quit) Stop(a);
      return true;
    }
    left -= dt;
    ended = s.energy <= 0 ? ended + dt : 0;
    if (s.energy >= kSafe) Celebrate(a, "health recovered");
    else if (left <= 0 || ended > 2) Stop(a);
    return true;
  }
  void Celebrate(Actor& a, char const* why) {
    Stop(a);
    if (Wow(a, Song::Current(), why, true)) return;
    Cheer(a, 1, Song::Current());
    Voice::Play(Voice::Sound::BigCheer);
  }
  void Mourn(Actor& a) {
    Stop(a);
    a.Face(Expression::Sad, 1, 5);
    a.LookAtPlayer(5);
    a.HeadTilt(12, 0, 2.5f);
    a.Say("aww");
  }

  bool Warn(Actor& a, Song::Now const& s, float dt) {
    if (state != State::Warn) {
      HardParts::Part p;
      if (!s.active || !HardParts::Next(p) || p.start - s.time > p.lead) return false;
      if (Singing::Now()) return HardParts::Skip("singing"), false;
      if (state == State::Tense) return HardParts::Skip("already tense"), false;
      HardParts::Taken();
      part = p;
      bool cheering = state == State::Cheer || state == State::Wow, dancing = state == State::Moving;
      Start(a, State::Warn, a.HasAnim("Groove_Root_Loop") ? "Groove_Root_Loop" : "Idle_Loop", part.end - s.time + 3,
            fmt::format("a hard part in {:.1f} s (trouble spot {:.0f}-{:.0f} s, x{:.1f}){}", part.start - s.time,
                        part.start, part.end, part.strength, cheering ? ", out of a cheer" : dancing ? ", out of a dance" : ""));
      a.AnimSpeed(0.5f);
      a.Face(Expression::Surprised, 0.35f, 0.8f);
      a.LookAtPlayer(std::min(1.2f, part.start - s.time));
      lean = Rng::Range(5, 9);
      leaned = 0;
      warnMisses = -1;
      warning = true;
      if (part.voiced) {
        a.Say(Rng::Chance(0.5f) ? "careful!" : "here it comes!");
      }
      return true;
    }
    leaned = std::min(1.0f, leaned + dt / 0.8f);
    if (s.time < part.end + 0.3f) a.Lean(lean * M::smoothstep(leaned));
    if (warnMisses < 0 && s.time >= part.start) {
      warnMisses = s.misses;
      a.LookAt(M::v3(0, 1.1f, 6.0f), part.end - part.start);
      a.Face(Expression::Scared, 0.3f, 0);
    }
    if (!s.active) return Stop(a), true;
    if (s.time < part.start - part.lead - 1) return Stop(a), false;
    if (s.time < part.end) return true;
    int missed = warnMisses < 0 ? 0 : s.misses - warnMisses;
    bool made = missed <= 1;
    Stop(a);
    if (made) {
      a.Face(Expression::Joy, Rng::Range(0.7f, 1), 2.5f);
      a.FaceMicro(MicroKind::BrowFlash);
      a.LookAtPlayer(2);
      if (Rng::Chance(0.5f)) {
        a.Say(Rng::Chance(0.5f) ? "phew!" : "you did it!");
      }
    } else {
      a.Face(Expression::Sad, 0.45f, 2);
      a.LookAtPlayer(1.5f);
      if (Rng::Chance(0.3f)) a.Say("aww, nearly");
    }
    return true;
  }

  void Stop(Actor& a) {
    if (state == State::Warn) {
      warning = false;
      a.Face(Expression::Neutral);
      Liveliness::Breathe();
    }
    if (state == State::Tense) {
      tense = false;
      sinceTense = 0;
      a.Face(Expression::Neutral);
      Liveliness::Breathe();
    }
    if (current) {
      current->End(a);
      Liveliness::Ended(*current);
      current = nullptr;
    }
    if (state == State::Cheer || state == State::Wow) Liveliness::Cheered();
    a.AnimSpeed(1);
    if (state != State::Standing) Stand(a);
  }

  void Hype(Actor& a, Song::Now const& song, float dt) {
    bool on = state == State::Standing && song.active && !Singing::Now() && !tense && !warning;
    if (on && (hypeTimer -= dt) <= 0) {
      hypeTimer = 1.5f;
      int notes = song.length > 0 ? (int)std::lround(Song::Density(0, song.length) * song.length) : 400;
      hype = ComboHype::Hype(song.combo, notes > 0 ? notes : 400);
      if (hype > 0.3f) {
        a.Face(Expression::Joy, 0.25f + 0.45f * hype, 1.8f);
        a.AnimSpeed(1 + 0.35f * hype);
        if (!hyped) ((void)0);
        hyped = true;
      } else if (hyped) {
        a.AnimSpeed(1);
        hyped = false;
      }
    }
    if (!on) {
      if (hyped && state == State::Standing) a.AnimSpeed(1);
      hype = 0, hyped = false;
    }
    else if (hype > 0.3f) a.Lean(2.5f * hype);
  }

  void Next(Actor& a, Song::Now const& song) {
    float level = Liveliness::Level(), urge = 0, sum = 0;
    weights.assign(moves.size(), 0);
    for (size_t i = 0; i < moves.size(); i++) {
      if (!Liveliness::Allows(*moves[i])) continue;
      weights[i] = std::max(0.0f, moves[i]->Weight(a, level));
      sum += weights[i];
      if (weights[i] > 0) urge = std::max(urge, moves[i]->Urge(a));
    }
    if (sum <= 0 || !Liveliness::Due(urge)) return;
    float r = Rng::Range(0, sum);
    for (size_t i = 0; i < moves.size(); i++)
      if (weights[i] > 0 && (current = moves[i].get(), (r -= weights[i]) <= 0)) break;
    state = State::Moving;
    step = current->Id();
    Liveliness::Began(*current);
    current->Begin(a);
  }

  template <size_t N>
  static char const* Pick(Actor const& a, char const* const (&states)[N], char const*& last) {
    char const* got = nullptr;
    int n = 0;
    for (auto s : states)
      if (s != last && a.HasAnim(s) && Rng::RangeInt(0, n++) == 0) got = s;
    if (!got && last && a.HasAnim(last)) got = last;
    if (got) last = got;
    return got;
  }

  void Cheer(Actor& a, float strength, Song::Now const& song) {
    float seconds = (2.5f + 3.5f * std::max(0.0f, strength - 0.5f) * 2) * Rng::Range(0.8f, 1.2f) * (a.Feel().arousal > 0.4f ? 1.0f : 0.8f);
    bool big = song.combo >= Liveliness::kBigCombo || !song.active;
    char const* first = big && Rng::Chance(0.6f) ? "Cheer_Jump" : Rng::Chance(0.35f) ? "Cheer_Fist" : nullptr;
    if (first && !a.HasAnim(first)) first = nullptr;
    char const* loop = Pick(a, kCheerLoops, lastCheer);
    if (!loop) loop = "Idle_Loop";
    Start(a, State::Cheer, loop, seconds, first ? std::string(first) + ", then " + loop : loop);
    Once(a, first);
    a.Face(Expression::Joy, std::min(1.0f, 0.7f + 0.3f * strength), seconds + 0.5f);
    a.LookAtPlayer(seconds);
  }

  bool Wow(Actor& a, Song::Now const& song, char const* why, bool always = false) {
    if (!always && song.active && song.time - lastWow < kWowAgain && song.time >= lastWow) return false;
    char const* first = Pick(a, kWows, lastWowClip);
    if (!first) return false;
    lastWow = song.active ? song.time : -kWowAgain;
    char const* loop = Pick(a, kCheerLoops, lastCheer);
    float seconds = Rng::Range(6, 9);
    Start(a, State::Wow, loop ? loop : "Idle_Loop", seconds, std::string("impressed (") + why + "): " + first);
    Once(a, first);
    encore = Rng::Chance(0.6f) && a.HasAnim("Cheer_Jump");
    Voice::Play(Voice::Sound::Impressed) || Voice::Play(Voice::Sound::BigCheer);
    a.Face(Expression::Surprised, 1, 1.6f);
    a.FaceMicro(MicroKind::BrowFlash, 1);
    a.LookAtPlayer(seconds);
    a.Feel().On(Feel::WatchWow, CurrentPersonality().mood);
    return true;
  }

  Status Cheering(Actor& a, float dt) {
    left -= dt;
    if (once) {
      if (!a.OnceDone()) return Status::Running;
      once = false;
      beat = {};
      a.Face(Expression::Joy, 1, std::max(1.0f, left));
    }
    if (left <= 0) {
      if (encore && Song::Current().combo >= Liveliness::kBigCombo) {
        encore = false;
        left = 2.4f;
        Once(a, "Cheer_Jump");
        return Status::Running;
      }
      Stop(a);
      return Status::Running;
    }
    beat.Tick(a, dt);
    return Status::Running;
  }

  void Start(Actor& a, State next, char const* loop, float seconds, std::string const& what) {
    Stop(a);
    state = next;
    left = seconds;
    beat = {};
    once = encore = false;
    a.Loop(loop, 0.35f);
    step = what;
  }
  void Once(Actor& a, char const* state) {
    if (!state) return;
    a.AnimSpeed(1);
    a.Once(state, 0.2f);
    once = true;
  }

  void Glance(Actor& a, float dt) {
    if ((glance -= dt) > 0) return;
    glance = Rng::Range(2, 6);
    if (Rng::Chance(0.35f)) a.LookAt(M::v3(Rng::Jitter(0.5f), 1.1f, 6.0f), Rng::Range(0.8f, 1.6f));
    else a.LookAtPlayer(Rng::Range(2, 4));
  }

  bool CameThrough(Song::Now const& s) {
    if (!s.active) return false;
    if (s.length != mapLength || s.time < mapTime - 1) {
      mapLength = s.length;
      lastWow = -kWowAgain;
      peak = -1;
      inPeak = false;
      float best = kPassageNotes, len = kPassage * std::max(0.5f, s.songSpeed);
      for (float t = std::max(8.0f, s.time); t + len < s.length - 5; t += 1)
        if (float d = Song::Density(t, t + len) * std::max(0.5f, s.songSpeed); d > best) best = d, peak = t;
      peakEnd = peak + len;
    }
    mapTime = s.time;
    if (peak < 0) return false;
    if (!inPeak) {
      if (s.time < peak) return false;
      if (s.time > peak + 1) return peak = -1, false;
      inPeak = true;
      misses = s.misses, cuts = s.cuts;
      return false;
    }
    if (s.time < peakEnd + 0.5f) return false;
    peak = -1, inPeak = false;
    return s.misses == misses && s.cuts - cuts >= 20 && s.time < peakEnd + 3;
  }

  State state = State::Standing;
  float hype = 0, hypeTimer = 0;
  bool hyped = false;
  std::vector<std::unique_ptr<WatchMove>> moves;
  std::vector<float> weights;
  WatchMove* current = nullptr;
  float timer = 0, left = 0, glance = 0, ended = 0, lean = 0, leaned = 0;
  int warnMisses = -1;
  HardParts::Part part;
  bool once = false, encore = false, calmAsked = false;
  OnTheBeat beat;
  char const *lastCheer = nullptr, *lastWowClip = nullptr;
  float mapLength = -1, mapTime = 0, peak = -1, peakEnd = 0, lastWow = -kWowAgain;
  int misses = 0, cuts = 0;
  bool inPeak = false;
};
PALSABER_INTENTION(Watch);
}

bool Spectator::Tense() { return tense || warning; }
bool Spectator::Warning() { return warning; }
bool Spectator::CloseCall() { return closeCall && !tense; }
bool Spectator::Update(float dt, bool dancingElsewhere) {
  if (!Song::Current().active) warning = false;
  auto s = Song::Current();
  if (!s.active) return closeCall = lively = false;
  if (s.paused) return false;
  sinceTense += dt;
  if (s.energy > kArmAgain) armed = true, closeCall = false;
  if (closeCall && (closeAge += dt) > (dancingElsewhere ? 6 : 3)) {
    closeCall = false;
  }
  using CloseCall::Roll;
  Roll roll = CloseCall::Decide(s.energy, armed, tense, sinceTense, lively || dancingElsewhere, Rng::Range(0.0f, 0.999f),
                                CurrentPersonality().reactToPlay);
  if (roll == Roll::None) return false;
  if (roll == Roll::NotYet) {
    return false;
  }
  closeAge = 0;
  closeCall = roll != Roll::Easy;
  return closeCall;
}
bool Spectator::Trick(bool big) {
  if (!watching) return false;
  asked = std::max(asked, big ? 0.8f : 0.5f);
  return true;
}
bool Spectator::Cheer(float strength, bool huge) {
  if (!watching) return false;
  if (!huge && !Liveliness::AllowsCheer()) return true;
  asked = std::max(asked, strength);
  askedHuge |= huge;
  if (huge) Voice::Play(Voice::Sound::Impressed);
  return true;
}
}
