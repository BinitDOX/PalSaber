#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace PalSaber {
enum class Feel : uint8_t {
  Patted, HeadRubBliss, LedByHand, PulledFree, WalkedTogether, WavedAt, EyeContact, StaredAt, StareGame, TiltGiggle,
  CameWhenCalled, BeckonedWhileGrumpy, Clapped, Offended, IgnoredAMinute, BehindYouTooOften, SongPickFight,
  QuickFive, QuickFiveHard, HighFive, HighFiveHard, HighTen, HighTenHard, HighFiveOffered,
  SongFailed, SongCleared, FullCombo, Cheered, WatchWow, Groove, Sang, SongEffort,
  Danced, ExploredFresh, Explored, GotASaber, StoleSaber, StoodUp, Wandered, WentToSit, MovedChair, WokeUp, PickedASong,
  CatchGame, Caught, Rally25, Rally50, Rally100, PomPomsDone, SoloShowTaken, SoloShowWon, NewSpot, Consoled, WalkedPast,
  TooTiredToPlay, GaveInTired, PlayerTired,
  Evening,
  NosePinched, NoseEnough,
  Count
};
constexpr int kFeels = (int)Feel::Count;

struct MoodDelta {
  float valence = 0, arousal = 0, energy = 0, boredom = 0, affection = 0, mischief = 0;
};
struct FeelInfo {
  char const* name;
  MoodDelta d;
};
FeelInfo const& Info(Feel f);

struct Activity {
  float energy = 0, boredom = 0, arousal = 0, affection = 0;
};

struct Personality {
  float valence = 0.6f, arousal = 0.45f, energy = 0.7f, mischief = 0.35f, sociability = 0.6f;
  float reactivity = 1.0f;
  float affectionHome = 0.5f;
  std::vector<std::pair<Feel, float>> feelings;
  float FeelScale(Feel f) const;
  float EnergyCeiling(float nightFactor) const;
};

struct Mood {
  float valence = 0.6f;
  float arousal = 0.45f;
  float energy = 0.7f;
  float boredom = 0.2f;
  float affection = 0.5f;
  float mischief = 0.35f;
  float food = 0;
  float play = 0.4f;
  float affectionClock = 0;

  void Tick(float dt, Personality const& p, float nightFactor);
  void On(Feel f, Personality const& p, float scale = 1);
  void Spend(Activity const& a, float dt, float ceiling);
  float SongCost(float watchedSeconds, float notesCut, float handMetres, Personality const& p);
  void Eat(float share);

  std::string Summary() const;
  std::string Recent() const;

  struct Change {
    Feel what = Feel::Count;
    MoodDelta d;
  };
  static constexpr int kRecent = 8;
  Change recent[kRecent];
  int recentNext = 0;
};

using FeelHook = void (*)(Feel f, float scale, MoodDelta const& moved, Mood const& after);
void SetFeelHook(FeelHook h);
#define PALSABER_FEEL_HOOK 1

constexpr float kEnergyFloor = 0.15f, kSongMost = 0.2f;
constexpr float kPerNote = 0.000085f, kPerMetre = 0.00012f, kPerMinuteWatched = 0.008f;
constexpr float kSnack = 0.3f, kSnackSeconds = 75;
inline float LowRestExtra(float energy) {
  float t = (0.45f - energy) / (0.45f - kEnergyFloor);
  return 0.0007f * (t < 0 ? 0.0f : t > 1 ? 1.0f : t);
}
float TiredRefusal(float energy);
inline float Tiredness(float energy) {
  float t = (0.5f - energy) / 0.35f;
  return t < 0 ? 0.0f : t > 1 ? 1.0f : t;
}
}
