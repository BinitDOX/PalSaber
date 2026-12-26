#include "Core/PrivateLog.hpp"
#include "Npc/Singing.hpp"
#include "Core/Characters.hpp"

#include <algorithm>
#include <cmath>

#include "Brain/OnTheBeat.hpp"
#include "Brain/Personality.hpp"
#include "Config.hpp"
#include "Core/Music.hpp"
#include "Core/Song.hpp"
#include "Core/SongTags.hpp"
#include "Core/SongVoice.hpp"
#include "Npc/HandProps.hpp"
#include "Npc/Liveliness.hpp"
#include "Npc/MusicNotes.hpp"
#include "Npc/SaberPlayDriver.hpp"
#include "Npc/Spectator.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
using HandProps::Kind;
constexpr float kBehindOut = 0.60f, kBehindIn = 0.75f;
constexpr float kFitsHigh[] = {0.52f, 0.62f}, kFitsLow[] = {0.58f, 0.68f};
constexpr float kShortest = 50, kLongest = 85, kQuietEnds = 9;

struct Plan {
  int song = 0;
  bool own = false, wants = false, hums = false, forced = false, gaveUp = false;
  int times = 0, most = 1;
  float greet = -1;
  std::string tag;
};
Plan plan;
SongTags::Character const* her = nullptr;
bool singing = false;
int songsSince = 2;
float menuAgain = 0;

int Fits(SongVoice::Now const& v) {
  if (plan.forced || !her || her->voice == 0) return 1;
  if (v.score < SongVoice::kSure) return 0;
  float side = her->voice > 0 ? v.high : 1 - v.high;
  return side >= (her->voice > 0 ? kFitsHigh : kFitsLow)[plan.own ? 0 : 1] ? 1 : -1;
}
bool Ready(Actor const& a) {
  if (!plan.wants || plan.hums || plan.gaveUp || plan.times >= plan.most) return false;
  if (!HandProps::Available(Kind::Mic) || HandProps::HandsBusy() || HandProps::Active() != Kind::None || !a.HasAnim("Sing_Loop")) return false;
  auto v = SongVoice::Current();
  return v.on && v.score >= SongVoice::kSure && v.voice > 0.5f && Fits(v) == 1;
}

class Performance {
 public:
  void Begin(Actor& a) {
    phase = Phase::Out, stop = false;
    t = quiet = held = sung = 0;
    longNotes = 0;
    open = was = 0;
    note = 0;
    left = Rng::Range(kShortest, kLongest);
    long_ = 0;
    singing = true;
    plan.times++;
    beat = {};
    HandProps::Reserve(Kind::Mic);
    a.AnimSpeed(1);
    a.Loop("Sing_Loop", 0.3f);
    a.Once("Sing_Out", 0.25f);
    stage = a.UpperBody("Singing_Upper");
    a.Face(Expression::Joy, 0.6f, 1.5f);
    a.LookAtPlayer(3);
    look = 3;
    routine = Rng::Range(5, 9);
    reaching = false;
    auto v = SongVoice::Current();
  }
  Status Tick(Actor& a, float dt) {
    float before = t;
    t += dt;
    if (phase != Phase::In && HandProps::Active() != Kind::Mic) {
      return Status::Done;
    }
    switch (phase) {
      case Phase::Out:
        if (before < kBehindOut && t >= kBehindOut) HandProps::Show(Kind::Mic);
        if (t > 0.95f) HandProps::HoldMic();
        if (!a.OnceDone()) return Status::Running;
        phase = Phase::Singing;
        beat = {};
        return Status::Running;
      case Phase::Singing: {
        HandProps::HoldMic();
        beat.Tick(a, dt);
        auto v = SongVoice::Current();
        Lips(a, v, dt);
        left -= dt;
        sung += dt;
        quiet = v.voice > 0 ? 0 : quiet + dt;
        Drama(a, v, dt);
        if ((routine -= dt) <= 0) {
          reaching = !reaching;
          routine = reaching ? Rng::Range(3, 5) : Rng::Range(4, 8);
          beat = {};
          a.Loop(reaching && a.HasAnim("Sing_Reach_Loop") ? "Sing_Reach_Loop" : "Sing_Loop", 0.5f);
          if (reaching) a.LookAtPlayer(4), look = 4;
        }
        if ((look -= dt) <= 0) {
          look = Rng::Range(3, 6);
          if (Rng::Chance(0.65f)) a.LookAtPlayer(look);
          a.Face(Rng::Chance(0.6f) ? Expression::Joy : Expression::Relaxed, Rng::Range(0.3f, 0.6f), look);
        }
        if (!stop && ((left > 0 && quiet < kQuietEnds) || (left > -10 && quiet < 0.8f))) return Status::Running;
        phase = Phase::In;
        t = 0;
        if (stage) a.UpperBody(nullptr);
        a.Lips(0, 0);
        a.AnimSpeed(1);
        a.Loop("Idle_Loop", 0.3f);
        a.Once("Sing_In", 0.3f);
        a.Face(Expression::Joy, 0.7f, 2);
        a.LookAtPlayer(2);
        return Status::Running;
      }
      case Phase::In:
        if (t < 0.35f) HandProps::HoldMic();
        if (before < kBehindIn && t >= kBehindIn) HandProps::PutAway();
        return a.OnceDone() ? Status::Done : Status::Running;
    }
    return Status::Done;
  }
  void Stop() { stop = true; }
  void End(Actor& a) {
    if (stage) a.UpperBody(nullptr), stage = false;
    if (HandProps::Active() == Kind::Mic) HandProps::PutAway();
    a.Lips(0, 0);
    a.AnimSpeed(1);
    if (singing) a.Face(Expression::Neutral);
    singing = false;
    songsSince = 0;
    a.Feel().On(Feel::Sang, CurrentPersonality().mood);
  }

 private:
  enum class Phase { Out, Singing, In };

  void Lips(Actor& a, SongVoice::Now const& v, float dt) {
    float want = v.voice > -1 ? v.mouth : 0;
    open += (want - open) * M::damp(want > open ? 50 : 35, dt);
    note -= dt;
    sinceVowel += dt;
    bool syllable = want > 0.22f && want > was + 0.10f && sinceVowel > 0.12f;
    was = want > was ? want : was + (want - was) * M::damp(10, dt);
    if (syllable) {
      sinceVowel = 0;
      float r = Rng::Range(0, 1);
      vowel = v.bright > 0.7f ? (r < 0.5f ? 1 : r < 0.85f ? 3 : 0) : v.bright < -0.7f ? (r < 0.5f ? 4 : r < 0.8f ? 2 : 0) : (r < 0.5f ? 0 : r < 0.75f ? 3 : 4);
      if (note <= 0 && Rng::Chance(0.85f)) {
        MusicNotes::Emit(Rng::Chance(0.3f));
        note = Rng::Range(0.3f, 0.55f);
      }
    }
    held = open > 0.3f && sinceVowel > 0.25f ? held + dt : 0;
    a.Lips(open, vowel);
  }
  void Drama(Actor& a, SongVoice::Now const& v, float dt) {
    if (held > 0.6f) {
      if (long_ <= 0) {
        longNotes++;
        lean = Rng::Range(5, 10) * (0.7f + 0.6f * a.Feel().arousal);
        a.Face(Expression::Joy, Rng::Range(0.7f, 1), 2);
        MusicNotes::Emit(false);
        if (Rng::Chance(0.7f)) MusicNotes::Emit(true);
        if (!reaching && Rng::Chance(0.5f) && a.HasAnim("Sing_Reach_Loop")) routine = 0;
      }
      long_ += dt;
      a.CloseEyes(0.4f);
      a.Lean(-lean * std::min(1.0f, long_ / 0.6f));
    } else {
      long_ = 0;
    }
    if (v.mouth > 0.6f && note <= 0 && Rng::Chance(0.5f * dt * 4)) MusicNotes::Emit(Rng::Chance(0.5f)), note = 0.35f;
  }

  Phase phase = Phase::Out;
  float t = 0, left = 0, quiet = 0, look = 0, routine = 0, open = 0, was = 0, note = 0, held = 0, sinceVowel = 1;
  float sung = 0, long_ = 0, lean = 0;
  int vowel = 0, longNotes = 0;
  bool reaching = false, stage = false, stop = false;
  OnTheBeat beat;
};

class SingWatching : public WatchMove {
 public:
  char const* Id() const override { return "sing"; }
  Size Kind() const override { return Size::Medium; }
  float Cooldown() const override { return 45; }
  float Weight(Actor const& a, float) const override {
    auto s = Song::Current();
    return s.time > 8 && s.length - s.time > 20 && Ready(a) ? 40.0f : 0.0f;
  }
  float Urge(Actor const&) const override { return 1; }
  void Begin(Actor& a) override { show.Begin(a); }
  Status Tick(Actor& a, float dt) override { return show.Tick(a, dt); }
  void End(Actor& a) override { show.End(a); }

 private:
  Performance show;
};
PALSABER_WATCH_MOVE(SingWatching);

class Hum : public WatchMove {
 public:
  char const* Id() const override { return "hum"; }
  Size Kind() const override { return Size::Small; }
  float Cooldown() const override { return 40; }
  float Weight(Actor const& a, float) const override { return plan.hums && a.HasAnim("Dance_Loop") ? 1.6f : 0.0f; }
  void Begin(Actor& a) override {
    left = Rng::Range(7, 13);
    note = 0.5f;
    beat = {};
    a.Loop("Dance_Loop", 0.6f);
    a.Face(Expression::Relaxed, 1, left);
  }
  Status Tick(Actor& a, float dt) override {
    beat.Tick(a, dt);
    if ((note -= dt) <= 0) {
      MusicNotes::Emit(true);
      note = Rng::Range(1.8f, 3.2f);
    }
    return (left -= dt) > 0 ? Status::Running : Status::Done;
  }
  void End(Actor& a) override { a.Face(Expression::Neutral); }

 private:
  float left = 0, note = 0;
  OnTheBeat beat;
};
PALSABER_WATCH_MOVE(Hum);

class SingInMenu : public Intention {
 public:
  char const* Id() const override { return "sing"; }
  float Utility(Actor const& a) const override {
    auto const& w = a.Now();
    if (w.context != GameContext::Menu || w.busyMoving || w.posture != Posture::Standing || !w.musicPlaying || !Ready(a)) return 0;
    return 1.2f;
  }
  void Begin(Actor& a) override {
    step = "singing along";
    nudges = a.Now().nudges;
    song = plan.song;
    show.Begin(a);
  }
  Status Tick(Actor& a, float dt) override {
    auto const& w = a.Now();
    if (w.context != GameContext::Menu || !w.musicPlaying || w.nudges != nudges || plan.song != song) return Status::Done;
    return show.Tick(a, dt);
  }
  void End(Actor& a) override {
    show.End(a);
    menuAgain = Rng::Range(120, 300);
    if (!a.Moving()) a.Loop("Idle_Loop", 0.35f);
  }
  bool Interruptible() const override { return false; }
  LeaveIt ForYou(Actor const&) const override { return LeaveIt::Soon; }
  void WrapUp(Actor& a) override { show.Stop(), nudges = a.Now().nudges; }
  float Cooldown() const override { return 60; }

 private:
  Performance show;
  int nudges = 0, song = 0;
};
PALSABER_INTENTION(SingInMenu);

void NewSong(Actor const& a, int id, bool inMap) {
  plan = {};
  plan.song = id;
  if (id == 0) return;
  std::string const& who = getPluginConfig().Character.GetValue();
  her = &SongTags::Of(who.empty() ? Characters::kDefault : who);
  MusicNotes::Colour(her->colour);
  auto const& title = inMap ? Song::Name() : Music::Name();
  auto tag = SongTags::Find(*her, title.name, title.sub, title.artist);
  auto const& m = a.Feel();
  auto const& p = CurrentPersonality();
  float chance = tag ? tag->sing : 0.18f + 0.30f * m.valence * (0.5f + m.arousal);
  chance *= std::clamp(p.Weight("sing") * (1 - 0.35f * p.shyness) * (1 - 0.4f * Tiredness(a.Feel().energy)), 0.0f, 1.3f);
  if (inMap) {
    songsSince++;
    chance *= songsSince <= 1 ? (tag ? 0.8f : 0.3f) : 1.0f;
  } else {
    chance *= menuAgain > 0 ? 0.0f : 0.6f;
  }
  plan.own = tag != nullptr;
  plan.tag = tag ? tag->name : "";
  plan.wants = Rng::Chance(std::min(0.9f, chance));
  plan.most = tag && inMap ? 2 : 1;
  plan.hums = tag && inMap && !plan.wants;
  if (tag && inMap && Rng::Chance(0.6f)) plan.greet = Rng::Range(1.5f, 4);
  if (inMap || tag)
    ((void)0);
}
}

void Singing::Update(Actor& a, float dt) {
  auto const& w = a.Now();
  menuAgain -= dt;
  bool inMap = w.context == GameContext::Song;
  auto song = Song::Current();
  int id = inMap ? (song.active ? Song::Which() : plan.song > 0 ? plan.song : 0) : w.context == GameContext::Menu && w.musicPlaying ? -Music::Which() : 0;
  if (id != plan.song) NewSong(a, id, inMap);
  if (plan.song == 0 || (inMap && (!song.active || song.paused))) return;

  if (plan.greet >= 0 && inMap && song.time >= plan.greet) {
    plan.greet = -1;
    if (song.time < 15 && !w.busyMoving && !Spectator::Tense()) {
      a.Face(Expression::Joy, 0.9f, 2.5f);
      a.FaceMicro(MicroKind::BrowFlash, 1);
      a.LookAtPlayer(2.5f);
      a.Say("I know this one!");
    }
  }
  if (!plan.wants || plan.hums || plan.gaveUp) return;
  if (!singing && plan.times >= plan.most) return;
  if (!singing && inMap && SaberPlayDriver::ArmBusy()) return;
  SongVoice::Listen(inMap ? Song::Source() : Music::Source(), plan.song);
  auto v = SongVoice::Current();
  if (!singing) {
    bool late = inMap ? song.time > 0.8f * song.length : v.heard > 40;
    if (int fits = Fits(v); (fits < 0 && v.heard > 20) || late) {
      plan.gaveUp = true;
      plan.hums = plan.own && inMap;
      return;
    }
  }
}

bool Singing::Now() { return singing; }
void Singing::Stop() {
  if (!singing) return;
  singing = false;
  if (HandProps::Active() == Kind::Mic) HandProps::PutAway();
}

}
