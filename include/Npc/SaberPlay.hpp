#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "Core/Song.hpp"
#include "UnityEngine/Quaternion.hpp"
#include "UnityEngine/Vector3.hpp"

namespace PalSaber {

struct SaberPose {
  UnityEngine::Vector3 position;
  UnityEngine::Quaternion rotation;
};

struct PlayerSpace {
  UnityEngine::Vector3 origin = UnityEngine::Vector3(0, 0, 0);
  UnityEngine::Quaternion rotation = UnityEngine::Quaternion(0, 0, 0, 1);
};

struct SaberPlayConfig {
  float skill = 0.75f;
  uint32_t seed = 1;
  int hand = 0;
  float armLength = 0.60f;
  float bladeLength = 1.0f;
  float gripBack = 0.04f;
  float horizon = 2.5f;
  float swing = 1.0f;
  float relaxGap = 1.5f;
  float meetAhead = 0.5f;
  float njs = 16.0f;
  float floorClip = 0.2f;
  bool avoidOtherColour = true;
  float tipAcross = 0.12f;
  float flow = 0.0f;
};

enum class SaberNoteOutcome : uint8_t {
  Cut,
  Grouped,
  TooClose,
  Unreachable,
};

struct SaberNotePlan {
  float noteTime = 0;
  float aimTime = 0;
  float cutTime = 0;
  int cutDirection = 8;
  int lineIndex = 0, lineLayer = 0;
  SaberNoteOutcome outcome = SaberNoteOutcome::Cut;
  UnityEngine::Vector3 target = UnityEngine::Vector3(0, 0, 0);
  float reach = 0;
  UnityEngine::Vector3 shift = UnityEngine::Vector3(0, 0, 0);
};

struct SaberNoteSource {
  virtual ~SaberNoteSource() = default;
  virtual void Notes(float t0, float t1, int color, std::vector<Song::NoteInfo>& out) = 0;
  virtual UnityEngine::Vector3 CutPosition(Song::NoteInfo const& n) = 0;
  virtual void Bombs(float t0, float t1, std::vector<Song::NoteInfo>& out) { out.clear(); }
};

class SaberPlayer {
 public:
  SaberPlayer();
  ~SaberPlayer();
  SaberPlayer(SaberPlayer&&) noexcept;
  SaberPlayer& operator=(SaberPlayer&&) noexcept;

  void Begin(int color, SaberPlayConfig const& cfg, PlayerSpace player, float songTime, SaberPose current);
  void SetMeetPoint(UnityEngine::Vector3 world);
  void SetWalk(UnityEngine::Vector3 left, float speed);
  void SetBodyMiddle(UnityEngine::Vector3 betweenShoulders);
  void End();
  bool Active() const;

  void Plan(float songTime, UnityEngine::Vector3 shoulder, UnityEngine::Quaternion facing);

  void Finish(float songTime);
  bool AtRest(float t) const;

  SaberPose SaberAt(float t) const;
  UnityEngine::Vector3 HandTarget(float t) const;
  bool Busy(float t) const;
  SaberPose PoseAt(float t) const;
  float NextNoteIn(float t) const;

  UnityEngine::Vector3 SuggestedShoulderShift() const;
  std::vector<SaberNotePlan> const& Notes() const;

  void SetSkill(float skill);
  void SetSwing(float swing);
  void SetPlayerSpace(PlayerSpace player);
  void SetNoteSource(SaberNoteSource* source);

  struct Impl;

 private:
  std::unique_ptr<Impl> impl;
};

}
