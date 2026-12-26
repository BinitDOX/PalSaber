#include "Brain/Mood.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace PalSaber {
namespace {
FeelHook hook = nullptr;
float Clamp01(float v) { return std::clamp(v, 0.0f, 1.0f); }
void Drift(float& v, float target, float seconds, float dt) { v += (target - v) * -std::expm1(-dt / seconds); }

constexpr FeelInfo kFeelings[] = {
    {"Patted", {0.15f, 0.05f, 0, -0.2f, 0.04f, 0}},
    {"HeadRubBliss", {0.225f, 0.075f, 0, -0.3f, 0.06f, 0}},
    {"LedByHand", {0.075f, 0.025f, 0, -0.1f, 0.02f, 0}},
    {"PulledFree", {-0.12f, 0, 0, 0, -0.02f, 0.05f}},
    {"WalkedTogether", {0, 0, 0, -0.35f, 0, 0}},
    {"WavedAt", {0, 0.06f, 0, -0.1f, 0, 0}},
    {"EyeContact", {0, 0.03f, 0, -0.05f, 0, 0}},
    {"StaredAt", {0, 0.03f, 0, -0.05f, 0, 0}},
    {"StareGame", {0, 0, 0, -0.175f, 0, 0}},
    {"TiltGiggle", {0, 0.09f, 0, -0.5f, 0, 0}},
    {"CameWhenCalled", {0, 0.03f, 0, -0.05f, 0, 0}},
    {"BeckonedWhileGrumpy", {-0.024f, 0, 0, 0, -0.004f, 0.01f}},
    {"Clapped", {0, 0.05f, 0, 0, 0, 0}},
    {"Offended", {-0.048f, 0, 0, 0, -0.008f, 0.02f}},
    {"IgnoredAMinute", {-0.05f, 0, 0, 0, 0, 0.08f}},
    {"BehindYouTooOften", {-0.0144f, 0, 0, 0, -0.0024f, 0.006f}},
    {"SongPickFight", {-0.036f, 0, 0, 0, -0.006f, 0.015f}},
    {"QuickFive", {0.105f, 0.035f, 0, -0.14f, 0.028f, 0}},
    {"QuickFiveHard", {0.075f, 0.025f, 0, -0.1f, 0.02f, 0}},
    {"HighFive", {0.15f, 0.10f, 0, -0.2f, 0.04f, 0}},
    {"HighFiveHard", {0.15f, 0.15f, 0, -0.2f, 0.04f, 0}},
    {"HighTen", {0.30f, 0.23f, 0, -0.4f, 0.08f, 0}},
    {"HighTenHard", {0.15f, 0.15f, 0, -0.2f, 0.04f, 0}},
    {"HighFiveOffered", {0, 0.1f, 0, 0, 0, 0}},
    {"SongFailed", {-0.186f, 0, 0, 0, -0.006f, 0.015f}},
    {"SongCleared", {0.1f, 0.2f, 0, 0, 0, 0}},
    {"FullCombo", {0.25f, 0.2f, 0, 0, 0, 0}},
    {"Cheered", {0, 0.1f, 0, 0, 0, 0}},
    {"WatchWow", {0, 0.08f, 0, 0, 0, 0}},
    {"Groove", {0, 0.025f, 0, 0, 0, 0}},
    {"Sang", {0, 0.06f, 0, 0, 0, 0}},
    {"SongEffort", {0, 0, -1, 0, 0, 0}},
    {"Danced", {0, 0, 0, -0.245f, 0, 0}},
    {"ExploredFresh", {0, 0, 0, -0.35f, 0, 0}},
    {"Explored", {0, 0, 0, -0.21f, 0, 0}},
    {"GotASaber", {0, 0, 0, -0.28f, 0, 0}},
    {"StoleSaber", {0, 0, 0, -0.28f, 0, 0}},
    {"StoodUp", {0, 0, 0, -0.175f, 0, 0}},
    {"Wandered", {0, 0, 0, -0.35f, 0, 0}},
    {"WentToSit", {0, 0, 0, -0.175f, 0, 0}},
    {"MovedChair", {0, 0, 0, -0.35f, 0, 0}},
    {"WokeUp", {0, 0, 0, -0.35f, 0, 0}},
    {"PickedASong", {0, 0, 0, -0.35f, 0, 0}},
    {"CatchGame", {0, 0, 0, -0.35f, 0, 0}},
    {"Caught", {0, 0, 0, -0.028f, 0, 0}},
    {"Rally25", {0, 0.08f, 0, 0, 0, 0}},
    {"Rally50", {0, 0.12f, 0, 0, 0, 0}},
    {"Rally100", {0, 0.2f, 0, 0, 0, 0}},
    {"PomPomsDone", {0, 0, 0, -0.175f, 0, 0}},
    {"SoloShowTaken", {0, 0, 0, -0.35f, 0, 0}},
    {"SoloShowWon", {0, 0, 0, -0.35f, 0, 0}},
    {"NewSpot", {0, 0, 0, -0.21f, 0, 0}},
    {"Consoled", {0, 0, 0, -0.175f, 0, 0}},
    {"WalkedPast", {0, 0, 0, -0.175f, 0, 0}},
    {"TooTiredToPlay", {0, 0, 0, 0, 0, 0}},
    {"GaveInTired", {0, 0, 0, 0, 0, 0}},
    {"PlayerTired", {-0.03f, -0.02f, 0, 0, 0.01f, 0}},
    {"Evening", {0.02f, 0.05f, 0.015f, 0, 0, 0}},
    {"NosePinched", {0.02f, 0.05f, 0, -0.15f, 0.008f, 0.03f}},
    {"NoseEnough", {-0.04f, 0.03f, 0, 0, -0.003f, 0.04f}},
};
static_assert(sizeof kFeelings / sizeof kFeelings[0] == kFeels, "one row per Feel, in its order");

void Add(float& v, float by, float& moved) {
  float was = v;
  v = Clamp01(v + by);
  moved = v - was;
}
}

void SetFeelHook(FeelHook h) { hook = h; }

FeelInfo const& Info(Feel f) { return kFeelings[std::clamp((int)f, 0, kFeels - 1)]; }

float Personality::FeelScale(Feel f) const {
  for (auto& [e, s] : feelings)
    if (e == f) return s;
  return 1;
}
float Personality::EnergyCeiling(float nightFactor) const {
  return std::clamp(energy, 0.3f, 1.0f) * (1.0f - 0.15f * nightFactor);
}

float TiredRefusal(float e) {
  float t = std::clamp(e / 0.45f, 0.0f, 1.0f);
  return 0.95f * (1 - t * t * (3 - 2 * t));
}

void Mood::Tick(float dt, Personality const& p, float nightFactor) {
  Drift(valence, p.valence, 90, dt);
  Drift(arousal, p.arousal * (1.0f - 0.4f * nightFactor), 45, dt);
  float ceiling = p.EnergyCeiling(nightFactor);
  if (energy > ceiling) Drift(energy, ceiling, 240, dt);
  if (food > 0) {
    float bit = std::min(food, kSnack / kSnackSeconds * dt);
    food -= bit;
    energy = std::max(energy, std::min(ceiling, energy + bit));
  }
  Drift(mischief, p.mischief, 120, dt);
  boredom = Clamp01(boredom + dt / 150.0f);
  if ((affectionClock += dt) >= 10) {
    Drift(affection, p.affectionHome, 86400, affectionClock);
    affectionClock = 0;
  }
}

void Mood::On(Feel f, Personality const& p, float scale) {
  auto const& d = Info(f).d;
  float s = scale * p.reactivity * p.FeelScale(f);
  float tired = scale * p.FeelScale(f);
  Change c{f, {}};
  Add(valence, d.valence * s, c.d.valence);
  Add(arousal, d.arousal * s, c.d.arousal);
  Add(energy, d.energy * tired, c.d.energy);
  Add(boredom, d.boredom * s, c.d.boredom);
  Add(affection, d.affection * s, c.d.affection);
  Add(mischief, d.mischief * s, c.d.mischief);
  if (hook) hook(f, scale, c.d, *this);
  if (f == Feel::EyeContact) return;
  recent[recentNext] = c;
  recentNext = (recentNext + 1) % kRecent;
}

void Mood::Spend(Activity const& a, float dt, float ceiling) {
  if (a.energy > 0) energy = std::max(energy, std::min(ceiling, energy + (a.energy + LowRestExtra(energy)) * dt));
  else if (energy > kEnergyFloor) energy = std::max(kEnergyFloor, energy + a.energy * dt);
  boredom = Clamp01(boredom + a.boredom * dt);
  arousal = Clamp01(arousal + a.arousal * dt);
  affection = Clamp01(affection + a.affection * dt);
}

void Mood::Eat(float share) { food = std::min(kSnack, food + kSnack * std::clamp(share, 0.0f, 1.0f)); }

float Mood::SongCost(float watched, float notes, float metres, Personality const& p) {
  float scale = std::max(0.01f, p.FeelScale(Feel::SongEffort));
  float cost = scale * (kPerMinuteWatched * std::max(0.0f, watched) / 60 + kPerNote * std::max(0.0f, notes) + kPerMetre * std::max(0.0f, metres));
  cost = kSongMost * std::tanh(cost / kSongMost);
  cost = std::min(cost, std::max(0.0f, energy - kEnergyFloor));
  if (cost > 0.001f) On(Feel::SongEffort, p, cost / scale);
  return cost;
}

std::string Mood::Summary() const {
  char buf[160];
  snprintf(buf, sizeof buf, "val %.2f  aro %.2f  nrg %.2f  bore %.2f  aff %.2f  mis %.2f  play %.2f", valence, arousal, energy,
           boredom, affection, mischief, play);
  return buf;
}

std::string Mood::Recent() const {
  std::string out;
  char buf[96];
  for (int k = 1; k <= kRecent; k++) {
    auto const& c = recent[(recentNext - k + kRecent) % kRecent];
    if (c.what == Feel::Count) break;
    int n = snprintf(buf, sizeof buf, "%s%s", out.empty() ? "" : "  ", Info(c.what).name);
    auto part = [&](char const* tag, float v) {
      if (std::abs(v) >= 0.005f && n < (int)sizeof buf - 16) n += snprintf(buf + n, sizeof buf - n, " %s%+.2f", tag, v);
    };
    part("val", c.d.valence), part("aro", c.d.arousal), part("nrg", c.d.energy), part("bore", c.d.boredom),
        part("aff", c.d.affection), part("mis", c.d.mischief);
    out += buf;
  }
  return out;
}
}
