#include "Brain/DanceClips.hpp"
#include "Brain/HumShare.hpp"
#include "Brain/Intention.hpp"
#include "Brain/Personality.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <string>

#include "UnityEngine/Time.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
bool InMenu(Actor const& a) { return a.Now().context == GameContext::Menu; }
bool Standing(Actor const& a) { return a.Now().posture == Posture::Standing && !a.Now().busyMoving; }

float SongLike(float bpm) {
  if (bpm <= 0) return 0.5f;
  uint32_t h = (uint32_t)(bpm * 10 + 0.5f) * 2654435761u;
  return (float)((h >> 16) & 0xffff) / 65535.0f;
}

float Clock() { return UnityEngine::Time::get_realtimeSinceStartup(); }

bool HasAnyDance(Actor const& a) {
  for (auto& c : kClips)
    if (a.HasAnim(c.state)) return true;
  return false;
}

class Dance : public Intention {
 public:
  char const* Id() const override { return "dance"; }

  float Utility(Actor const& a) const override {
    auto const& w = a.Now();
    float listen = ListenSeconds(w);
    if (!InMenu(a) || !Standing(a) || !w.musicPlaying || !HasAnyDance(a)) return 0;
    auto const& m = a.Feel();
    float hype = std::max(0.0f, m.arousal * m.valence - 0.25f);
    float u = -0.08f + 0.7f * hype + 0.22f * std::min(1.0f, listen / 45.0f) + 0.18f * SongLike(w.bpm) +
              0.05f * m.energy - 0.3f * Tiredness(m.energy);
    return std::max(0.0f, u);
  }

  void Begin(Actor& a) override {
    auto const& m = a.Feel();
    timer = Rng::Range(12, 28) * (0.7f + 0.6f * m.energy);
    cooldown = Rng::Range(90, 200);
    elapsed = 0;
    quiet = -1;
    synthBeat = 0;
    lastBar = lastBeat = -1;
    lastReal = false;
    move = Move::None;
    clip = nullptr;
    if (!InMenu(a) || !Standing(a) || !HasAnyDance(a)) return;
    NextMove(a, true);
  }

  Status Tick(Actor& a, float dt) override {
    auto const& w = a.Now();
    if (move == Move::None || !InMenu(a) || !Standing(a)) return Status::Done;
    if (!w.musicPlaying) {
      if (quiet < 0) quiet = 0.8f;
      if ((quiet -= dt) <= 0) return Status::Done;
    } else {
      quiet = -1;
    }
    timer -= dt;
    elapsed += dt;

    bool real = w.bpm > 0;
    if (real != lastReal || (real && lastBeat >= 0 && std::abs(w.beat - lastBeatF) > 2)) lastBar = lastBeat = -1;
    lastBeatF = real ? w.beat : 0;
    lastReal = real;
    float beat = real ? w.beat : (synthBeat += dt * 2);
    int beatNo = (int)std::floor(beat), bar = (int)std::floor(beat / 4);
    bool newBar = bar != lastBar && lastBar >= 0;
    lastBeat = beatNo;
    lastBar = bar;

    if (newBar) {
      if (--barsLeft <= 0) {
        if (timer <= 0) return Status::Done;
        NextMove(a, false);
      } else if (move == Move::Clip && Rng::Chance(0.15f)) {
        a.LookAtPlayer(1.5f);
      }
    } else if (timer < -6) {
      return Status::Done;
    }

    SyncTempo(a);
    return Status::Running;
  }

  void End(Actor& a) override {
    if (move == Move::None) return;
    a.AnimSpeed(1);
    a.Face(Expression::Neutral);
    a.HeadTilt(0, 0, 0);
    if (!a.Moving()) a.Loop(a.Now().posture == Posture::Seated ? "Sitting_Idle_Loop" : "Idle_Loop", 0.4f);
    a.Feel().On(Feel::Danced, CurrentPersonality().mood);
    move = Move::None;
  }

  bool Interruptible() const override { return elapsed > 8; }
  LeaveIt ForYou(Actor const&) const override { return LeaveIt::Now; }
  float Cooldown() const override { return cooldown; }

 private:
  enum class Move { None, Clip, HalfTime, Hyped };

  float ListenSeconds(World const& w) const {
    float now = Clock();
    bool fresh = !w.musicPlaying || w.bpm != listenBpm || w.beat < listenBeat - 1;
    if (fresh) listenStart = now;
    listenBpm = w.musicPlaying ? w.bpm : -1;
    listenBeat = w.beat;
    return now - listenStart;
  }
  mutable float listenStart = 0, listenBpm = -1, listenBeat = 0;
  float cooldown = 90;

  void NextMove(Actor& a, bool first) {
    auto const& m = a.Feel();
    Move prev = move;
    Move pick = Move::Clip;
    if (!first) {
      float r = Rng::Range(0, 1);
      pick = r < 0.6f ? Move::Clip : r < 0.8f ? Move::HalfTime : Move::Hyped;
      if (pick == prev && pick != Move::Clip) pick = Move::Clip;
    }
    move = pick;
    switch (move) {
      case Move::Clip: {
        DanceClip const* next = PickClip(a, m.arousal);
        if (next && next != clip) a.Loop(next->state, first ? 0.4f : 0.5f);
        if (next) clip = next;
        barsLeft = Rng::RangeInt(2, 4);
        a.Face(Expression::Joy, Rng::Range(0.6f, 0.9f), 0);
        step = std::string("dancing (") + (clip ? clip->state : "?") + ")";
        break;
      }
      case Move::HalfTime:
        barsLeft = Rng::RangeInt(1, 2);
        a.Face(Expression::Relaxed, 0.6f, 0);
        if (Rng::Chance(0.5f)) a.CloseEyes(1.5f);
        step = "dancing (half time)";
        break;
      case Move::Hyped:
        barsLeft = Rng::RangeInt(1, 2);
        a.Face(Expression::Joy, 1, 0);
        a.LookAtPlayer(2.5f);
        step = "dancing (hyped)";
        break;
      case Move::None:
        break;
    }
  }

  DanceClip const* PickClip(Actor const& a, float arousal) const {
    float bpm = a.Now().bpm;
    bool anyFits = false;
    for (auto& c : kClips)
      if (&c != clip && a.HasAnim(c.state) && Fits(bpm, c.bpm)) anyFits = true;
    float weights[std::size(kClips)] = {}, sum = 0;
    for (size_t i = 0; i < std::size(kClips); i++) {
      if (&kClips[i] == clip || !a.HasAnim(kClips[i].state)) continue;
      if (anyFits && !Fits(bpm, kClips[i].bpm)) continue;
      weights[i] = 1.2f - std::abs(kClips[i].energy - arousal);
      sum += weights[i];
    }
    if (sum <= 0) return clip;
    float r = Rng::Range(0, sum);
    DanceClip const* last = clip;
    for (size_t i = 0; i < std::size(kClips); i++) {
      if (weights[i] <= 0) continue;
      last = &kClips[i];
      if ((r -= weights[i]) <= 0) break;
    }
    return last;
  }

  void SyncTempo(Actor& a) {
    float s = clip ? SpeedFor(a.Now().bpm, clip->bpm) : 1;
    a.AnimSpeed(move == Move::HalfTime ? s * 0.5f : s);
  }

  Move move = Move::None;
  DanceClip const* clip = nullptr;
  float timer = 0, elapsed = 0, quiet = -1, synthBeat = 0;
  int lastBar = -1, lastBeat = -1, barsLeft = 0;
  float lastBeatF = 0;
  bool lastReal = false;
};
PALSABER_INTENTION(Dance);

class HumSway : public Intention {
 public:
  char const* Id() const override { return "hum-sway"; }
  float Utility(Actor const& a) const override {
    auto const& w = a.Now();
    if (!InMenu(a) || w.busyMoving || w.musicPlaying || HumShare::Recent("hum-sway")) return 0;
    auto const& m = a.Feel();
    return std::max(0.0f, 0.01f + 0.1f * m.valence * (1 - m.arousal) - 0.05f * Tiredness(m.energy));
  }
  void Begin(Actor& a) override {
    t = 0;
    HumShare::Hummed("hum-sway");
    length = Rng::Range(4, 7);
    rate = Rng::Range(0.35f, 0.5f);
    a.Face(Expression::Relaxed, 0.5f, length);
    if (Rng::Chance(0.4f)) a.CloseEyes(1.2f);
    if (Rng::Chance(0.5f)) a.Line("dance.hum");
    step = "humming";
  }
  Status Tick(Actor& a, float dt) override {
    t += dt;
    if (a.Now().musicPlaying) length = std::min(length, t + 0.8f);
    float ease = std::min({1.0f, t / 0.8f, (length - t) / 0.8f});
    a.HeadTilt(0, 7 * ease * std::sin(t * rate * 2 * (float)M::PI), 0.2f);
    return t < length ? Status::Running : Status::Done;
  }
  void End(Actor& a) override { a.HeadTilt(0, 0, 0); }
  float Cooldown() const override { return 240; }

 private:
  float t = 0, length = 5, rate = 0.4f;
};
PALSABER_INTENTION(HumSway);
}
}
