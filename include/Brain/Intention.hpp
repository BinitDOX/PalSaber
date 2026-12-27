#pragma once
#define PALSABER_ACTOR_POINTING 1
#include <memory>
#include <string>
#include <vector>

#include "Brain/Mood.hpp"
#include "Brain/YourCall.hpp"
#include "Core/Context.hpp"
#include "Core/Lines.hpp"
#include "Npc/Face.hpp"
#include "Utils/Math.hpp"

namespace PalSaber {
namespace NoGesture {
enum class Mood;
}
enum class Posture { Standing, Seated };

struct World {
  GameContext context = GameContext::Unknown;
  Posture posture = Posture::Standing;
  bool busyMoving = false;
  float hour = 12;
  float nightFactor = 0;
  float sinceLookedAt = 999;
  bool beingWatched = false;
  float watchedFor = 0;
  float sinceLastMove = 0;
  bool musicPlaying = false;
  float bpm = 0;
  float beat = 0;
  float calmAhead = 999;
  float densityAhead = 0;
  bool stayPut = false;
  bool lastSongFailed = false;
  enum class Result { None, Cleared, Failed, Quit } lastResult = Result::None;
  int songEndCount = 0;
  float sinceSongEnded = 1e9f;
  int nudges = 0;
  char const* nudge = "";
  float sinceNudge = 1e9f;
};

class Actor {
 public:
  virtual ~Actor() = default;
  virtual World const& Now() const = 0;
  virtual Mood& Feel() = 0;
  virtual Mood const& Feel() const = 0;
  virtual bool HasAnim(char const* state) const = 0;
  virtual void Loop(char const* state, float fade = 0.4f) = 0;
  virtual void LoopOwnerGone() {}
  virtual void Once(char const* state, float fade = 0.25f) = 0;
  virtual bool OnceDone() const = 0;
  virtual void StopOnce(char const* state) {}
  virtual void WalkToRandomStandSpot() = 0;
  virtual void WalkToSeatAndSit() = 0;
  virtual void StandUp() = 0;
  virtual void MoveSeat() = 0;
  virtual bool MoveSeatTo(M::V3 pos, float yawDeg) { return false; }
  virtual bool ChairSpot(M::V3& pos, float& yawDeg) const { return false; }
  virtual bool SeatNear(M::V3 p, float m) const { return false; }
  virtual bool ChairIntoSong(M::V3 from, float yawDeg) { return false; }
  virtual void ChairOutOfSong() {}
  virtual bool ChairInSong() const { return false; }
  virtual bool DragSeatTo(M::V3 pos, float yawDeg) { return false; }
  virtual void StopHere() {}
  virtual void NoSitAfterDrag() {}
  virtual bool HasSofa() const { return false; }
  virtual bool OnSofa() const { return false; }
  virtual void WalkToSofaAndSit() {}
  virtual void LieDown() {}
  virtual void SitUp() {}
  virtual void Nudge(char const* what) {}
  virtual bool Lying() const { return false; }
  virtual void WalkNearPlayer() = 0;
  virtual void PatPlayerHead(float seconds) = 0;
  virtual float PrepareHeadPat() { return 0.38f; }
  virtual bool Moving() const = 0;
  virtual M::V3 Position() const = 0;
  virtual float Yaw() const { return 0; }
  virtual void WalkStraightTo(M::V3 pos, float yaw, float speed) = 0;
  virtual void SetWalkSpeed(float speed) = 0;
  virtual void Face(Expression e, float weight = 1.0f, float seconds = 0) = 0;
  virtual void LookAt(M::V3 world, float seconds) = 0;
  virtual void LookAtPlayer(float seconds) = 0;
  virtual M::V3 MenuScreens() const = 0;
  virtual void Say(std::string const& what) = 0;
  void Line(std::string_view key, Lines::Vars const& vars = {}, bool clipBefore = true) {
    Lines::Said s;
    if (!Lines::Next(key, s, vars)) return;
    if (!clipBefore) s.first.clear();
    SayLine(s);
  }
  virtual void SayLine(Lines::Said const& line) { Say(line.text); }
  virtual void AnimSpeed(float speed) = 0;
  virtual void HeadTilt(float pitchDeg, float rollDeg, float seconds) = 0;
  virtual void CloseEyes(float seconds) = 0;
  virtual void WalkTo(M::V3 pos, float yawDeg) = 0;
  virtual void PointAt(bool right, M::V3 target, float weight) = 0;
  virtual void MoveHand(bool right, M::V3 to, float weight, float fist) {}
  virtual void TouchWith(bool right, M::V3 world, float weight) {}
  virtual bool OwnChin(M::V3& out, M::Q& face) const { return false; }
  virtual void HandAt(bool right, M::V3 wrist, float weight, float fist) {}
  virtual void HoldOutHand(bool right, M::V3 towards, float weight) {}
  virtual void GameHands(bool fistRight, float lift, float show, int shape, float weight) {}
  virtual void GameCount(int fingers, float bob, float weight) {}
  virtual void GamePump(float dip, float twist) {}
  virtual M::V3 PlayerHead() const = 0;
  virtual bool FacesPlayer() const { return true; }
  virtual void ShakeHead(float seconds) {}
  virtual void SayNo(NoGesture::Mood mood = {}) { ShakeHead(1.2f); }
  virtual float SinceNo() const { return 1e9f; }
  virtual void ResetLook(char const* why) {}
  virtual void FacePart(FaceChannel c, Expression e, float weight, float seconds) {}
  virtual void FaceMicro(MicroKind m, float strength = 1.0f) {}
  virtual void Lips(float open, int vowel) {}
  virtual void Lean(float degrees) {}
  struct UpperMove {
    float pitch = 0, roll = 0;
    float bow = 0;
    float side = 0, twist = 0;
    float lift[2] = {0, 0};
    float hips = 0;
    float toMouth = 0;
    M::V3 atMouth{0, 0, 0};
  };
  virtual void Upper(UpperMove const& m) {}
  virtual void Jolt(float headDeg, float bowDeg) {}
  virtual bool HoldingHands() const { return false; }
  virtual void RestHead(float pitchDeg) {}
  virtual bool UpperBody(char const* state) { return false; }
};

enum class Status { Running, Done };

class Intention {
 public:
  virtual ~Intention() = default;
  virtual char const* Id() const = 0;
  virtual float Utility(Actor const& a) const = 0;
  virtual void Begin(Actor& a) = 0;
  virtual Status Tick(Actor& a, float dt) = 0;
  virtual void End(Actor& a) {}
  virtual bool Interruptible() const { return true; }
  virtual LeaveIt ForYou(Actor const& a) const { return Interruptible() ? LeaveIt::Now : LeaveIt::Busy; }
  virtual void WrapUp(Actor& a) {}
  virtual float Cooldown() const { return 8.0f; }

  float lastEnded = -1e9f;
  std::string step;
};

using IntentionFactory = std::unique_ptr<Intention> (*)();
std::vector<IntentionFactory>& IntentionRegistry();

#define PALSABER_INTENTION(Type)                                                                                   \
  static bool palsaber_registered_##Type = (::PalSaber::IntentionRegistry().push_back(                            \
                                                []() -> std::unique_ptr<::PalSaber::Intention> { return std::make_unique<Type>(); }), \
                                            true)
}
