#include "Npc/Liveliness.hpp"

#include <algorithm>
#include <string>

#include "Brain/Personality.hpp"
#include "Core/Song.hpp"
#include "Utils/Rng.hpp"

namespace PalSaber::Liveliness {
namespace {
constexpr float kQuietGap = 45, kLivelyGap = 11;
constexpr float kFullCombo = 200;
constexpr float kApart = 6;
constexpr float kCheerAgain = 20;

float clock_ = 0, wait = 0, gap = 0, quiet = 0, level = 0, lastCheer = -1e9f, lastMove = -1e9f, mapLength = -1, mapTime = 0;
bool moving = false;
float tiredNow = 0;
std::string last;
std::string forced;
float forcedUntil = -1;
int mapSerial = 0;

float NextGap() { return (kQuietGap + (kLivelyGap - kQuietGap) * level) * Rng::Range(0.65f, 1.35f); }
}

std::vector<MoveFactory>& Registry() {
  static std::vector<MoveFactory> all;
  return all;
}
float Level() { return level; }

void Tick(Actor const& a, float dt) {
  if (dt <= 0) return;
  clock_ += dt;
  auto const& w = a.Now();
  auto song = Song::Current();
  if (song.active && (song.length != mapLength || song.time < mapTime - 1)) {
    mapLength = song.length;
    mapSerial++;
    level = 0;
    gap = wait = Rng::Range(8, 20);
  }
  if (song.active) mapTime = song.time;
  float speed = std::max(0.5f, song.songSpeed), notes = w.densityAhead * speed;
  float usual = song.length > 0 ? std::max(1.0f, Song::Density(0, song.length) * speed) : 4;
  float intense = 0.5f * std::clamp(notes / 8, 0.0f, 1.0f) + 0.5f * std::clamp((notes / usual - 0.5f) / 1.0f, 0.0f, 1.0f);
  float combo = std::min(1.0f, song.combo / kFullCombo);
  float want = 0.45f * intense + 0.55f * combo;
  float e = a.Feel().energy, tired = 1 - std::clamp((e - 0.1f) / 0.5f, 0.0f, 1.0f);
  want *= (0.75f + 0.5f * a.Feel().arousal) * (1 - 0.45f * tired) * CurrentPersonality().Weight("lively");
  tiredNow = tired;
  want = std::clamp(want, 0.0f, 1.0f);
  level += (want - level) * std::min(1.0f, dt / 2);
  quiet -= dt;
  if (!moving) wait -= dt * (0.7f + 0.6f * level);
}

void Force(char const* id) { forced = id ? id : "", forcedUntil = clock_ + 30; }
int MapSerial() { return mapSerial; }
bool Forced(char const* id) { return !forced.empty() && clock_ < forcedUntil && id && forced == id; }

bool Due(float urge) {
  if (!forced.empty() && clock_ < forcedUntil) return !moving;
  return !moving && quiet <= 0 && wait <= 0.6f * std::clamp(urge, 0.0f, 1.0f) * gap;
}

bool Allows(WatchMove const& m) {
  if (!forced.empty() && clock_ < forcedUntil) return forced == m.Id();
  if (last == m.Id() || clock_ < m.lastEnded + m.Cooldown()) return false;
  return m.Kind() != WatchMove::Size::Big || (Song::Current().combo >= kBigCombo && tiredNow < 0.7f);
}
void Began(WatchMove const& m) {
  if (forced == m.Id()) forced.clear();
  last = m.Id();
  moving = true;
}
void Ended(WatchMove& m) {
  m.lastEnded = lastMove = clock_;
  moving = false;
  gap = wait = NextGap();
}

bool AllowsCheer() {
  auto song = Song::Current();
  if (!song.active || song.length - song.time < 5) return true;
  if (moving || clock_ < lastMove + kApart || clock_ < lastCheer + kCheerAgain) return false;
  return Rng::Chance(0.6f * level + (song.combo >= kBigCombo ? 0.3f : 0.0f));
}
void Cheered() {
  lastCheer = clock_;
  moving = false;
  gap = wait = NextGap();
}
void Breathe() {
  moving = false;
  quiet = Rng::Range(5, 12);
}
}
