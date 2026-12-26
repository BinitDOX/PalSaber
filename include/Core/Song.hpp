#pragma once
#include <functional>
#include <string>
#include <vector>

namespace UnityEngine {
class AudioSource;
}
#include "UnityEngine/Vector3.hpp"

namespace PalSaber::Song {
struct Now {
  bool active = false;
  bool paused = false;
  float time = 0;
  float length = 0;
  float bpm = 0;
  float beat = 0;
  float energy = 0.5f;
  float njs = 0;
  float songSpeed = 1;
  int combo = 0, maxCombo = 0;
  int cuts = 0, misses = 0;
  bool multiplayer = false;
  bool campaign = false;
  bool replay = false;
  bool rotating = false;
  bool customGeometry = false;
  int difficulty = 0;
  bool kindPending = false;
};
Now Current();
struct Title {
  std::string name, sub, artist;
};
Title const& Name();
int Which();
UnityEngine::AudioSource* Source();

float Density(float t0, float t1);
float TimeToNextNote(float t);
float TimeToNextObject(float t);
float NoteLeadTime();

struct NoteInfo {
  float time = 0;
  int color = 0;
  int lineIndex = 0;
  int lineLayer = 0;
  int cutDirection = 8;
  bool chainHead = false;
};
void NotesBetween(float t0, float t1, int color, std::vector<NoteInfo>& out);
void BombsBetween(float t0, float t1, std::vector<NoteInfo>& out);
struct WallInfo {
  float time = 0, duration = 0;
  int lineIndex = 0, width = 1, lineLayer = 0, height = 1;
};
struct SliderInfo {
  bool chain = false;
  int color = 0;
  float time = 0, tailTime = 0;
  int headLine = 0, headLayer = 0, headDirection = 8, tailLine = 0, tailLayer = 0, tailDirection = 8;
  int slices = 0;
  float squish = 1, headLength = 1, tailLength = 1;
};
void WallsBetween(float t0, float t1, std::vector<WallInfo>& out);
void SlidersBetween(float t0, float t1, std::vector<SliderInfo>& out);
struct CompanionPlay {
  int good = 0, bad = 0, missed = 0;
  int earlyGood = 0, earlyLost = 0;
};
CompanionPlay CompanionStats(int color);
struct CompanionNote {
  NoteInfo note;
  int result = 0;
  float at = 0;
  UnityEngine::Vector3 position = UnityEngine::Vector3(0, 0, 0);
  float saberSpeed = 0;
  bool speedOk = true, directionOk = true;
};
void TakeCompanionNotes(std::vector<CompanionNote>& out);
UnityEngine::Vector3 NoteCutPosition(NoteInfo const& n);

enum class Event { Started, Cut, Miss, BombHit, ComboBreak, Failed, Finished, Paused, Resumed, Quit };
void Subscribe(std::function<void(Event, int value)> listener);

void InstallHooks();
}
