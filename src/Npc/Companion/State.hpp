#pragma once
#include "Npc/TreeShape.hpp"
#include "Npc/HeadPat.hpp"
#include "Npc/GameHands.hpp"
#include "Npc/NosePinch.hpp"
#include "Npc/Companion.hpp"

#include <ctime>
#include <memory>

#include "Brain/Activities.hpp"
#include "Brain/Brain.hpp"
#include "Brain/Personality.hpp"
#include "Brain/PlayUrge.hpp"
#include "Brain/SongShow.hpp"
#include "Brain/Tired.hpp"
#include "Config.hpp"
#include "Core/Context.hpp"
#include "Core/Exertion.hpp"
#include "Core/Festive.hpp"
#include "Core/Memory.hpp"
#include "Npc/SpeechBubble.hpp"
#include "Npc/BehindGesture.hpp"
#include "Npc/Body.hpp"
#include "Npc/Catch.hpp"
#include "Npc/Confetti.hpp"
#include "Npc/FloorSit.hpp"
#include "Npc/SitPose.hpp"
#include "Npc/RpsHand.hpp"
#include "Npc/WaterBottle.hpp"
#include "Npc/Content.hpp"
#include "Npc/Face.hpp"
#include "Npc/GestureAnswers.hpp"
#include "Npc/HandGestures.hpp"
#include "Npc/HandHaptics.hpp"
#include "Npc/Invites.hpp"
#include "Npc/HandProps.hpp"
#include "Npc/PomPoms.hpp"
#include "Npc/HighFive.hpp"
#include "Npc/FiveGesture.hpp"
#include "Npc/FreeHand.hpp"
#include "Npc/HandUpDetector.hpp"
#include "Npc/PlayerHands.hpp"
#include "Npc/RpsPump.hpp"
#include "Npc/SaberControl.hpp"
#include "Npc/Motion.hpp"
#include "Npc/MusicNotes.hpp"
#include "Npc/Motor.hpp"
#include "Npc/MenuHandles.hpp"
#include "Npc/MenuLaser.hpp"
#include "Npc/HopSkip.hpp"
#include "Npc/LookHold.hpp"
#include "Npc/Pat.hpp"
#include "Npc/ThumbUp.hpp"
#include "Npc/Rivalry.hpp"
#include "Npc/RubDetector.hpp"
#include "Npc/HandOver.hpp"
#include "Npc/SaberPlayDriver.hpp"
#include "Npc/Voice.hpp"
#include "Npc/Singing.hpp"
#include "Npc/SoloShow.hpp"
#include "Npc/Spectator.hpp"
#include "Npc/SpectatorSpot.hpp"
#include "Npc/Stare.hpp"
#include "Npc/TiltGame.hpp"
#include "Core/HerScores.hpp"
#include "Core/Music.hpp"
#include "Core/Song.hpp"
#include "Npc/Duel.hpp"
#include "Npc/RestLook.hpp"
#include "GlobalNamespace/OVRInput.hpp"
#include "UnityEngine/XR/XRNode.hpp"
#include "UnityEngine/Camera.hpp"
#include "UnityEngine/Collider.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/PrimitiveType.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/Transform.hpp"
#include "Utils/Guard.hpp"
#include "Utils/Rng.hpp"
#include "beatsaber-hook/shared/utils/il2cpp-utils.hpp"
#include "logging.hpp"

namespace PalSaber {
using namespace M;

namespace companion_internal {

inline float FaceTowards(V3 from, V3 to) { return std::atan2(to.x - from.x, to.z - from.z) * RAD; }
inline V3 Polar(float angleDeg, float radius) { return v3(std::sin(angleDeg * DEG) * radius, 0, std::cos(angleDeg * DEG) * radius); }

inline Spot RandomStandSpot() {
  float social = std::clamp(CurrentPersonality().mood.sociability, 0.0f, 1.0f), off = (0.6f - social) * 1.0f;
  float side = Rng::Chance(0.5f) ? 1.0f : -1.0f;
  float angle = Rng::Chance(0.75f + 0.3f * std::max(0.0f, 0.6f - social)) ? Rng::Range(62, 112) : Rng::Range(120, 150);
  V3 p = Polar(side * angle, Rng::Range(1.35f, 2.1f) + off);
  V3 look = Rng::Chance(0.6f) ? v3(0, 0, 0) : v3(0, 0, 1.6f);
  return {p, FaceTowards(p, look) + Rng::Jitter(15)};
}

inline Spot NearPlayerSpot(V3 playerHead) {
  float side = Rng::Chance(0.5f) ? 1.0f : -1.0f;
  V3 head = flat(playerHead);
  V3 p = add(head, Polar(side * Rng::Range(70, 100), 0.55f));
  return {p, FaceTowards(p, head)};
}

inline Spot RandomSeatSpot(float side) {
  V3 p = Polar(side * Rng::Range(62, 82), Rng::Range(1.75f, 2.05f));
  return {p, FaceTowards(p, v3(0, 0, 1.2f))};
}

inline Spot SofaSpot(float side) {
  V3 p = Polar(side * Rng::Range(TreeShape::kSofaFrom, TreeShape::kSofaTo), 2.55f);
  return {p, FaceTowards(p, v3(0, 0, 0.3f))};
}
constexpr float kSofaSeatX = 0.25f;

inline float NightFactor(float h) {
  if (h >= 6) return 0;
  if (h < 0.5f) return h / 0.5f;
  if (h > 5.5f) return (6 - h) / 0.5f;
  return 1;
}
inline float LocalHour() {
  std::time_t now = std::time(nullptr);
  std::tm local{};
  localtime_r(&now, &local);
  return local.tm_hour + local.tm_min / 60.0f;
}

inline Body* BuildBody(UnityEngine::Transform* parent, std::string& builtFor) {
  std::string wanted = getPluginConfig().Character.GetValue();
  std::vector<std::string> candidates{wanted};
  for (auto& c : Content::Characters())
    if (c != wanted) candidates.push_back(c);
  for (auto& c : candidates) {
    if (c.empty()) continue;
    Body* body = nullptr;
    Guard("CreateHumanoidBody(" + c + ")", [&] { body = CreateHumanoidBody(parent, c); });
    if (body) {
      builtFor = wanted;
      return body;
    }
  }
  builtFor = wanted;
  return CreatePlaceholderBody(parent);
}
}
using namespace companion_internal;

struct CompanionState : public Actor, public SaberPlayDriver::Walker {
  UnityEngine::Transform* self = nullptr;
  std::unique_ptr<Body> body;
  std::string builtFor;
  Gaze gaze;
  Blinker blinker;
  Breath breath;
  class Face face;
  TiltGame tiltGame;
  StareReactor stare;
  Motion motion;
  Brain brain;
  Mood mood;
  Personality personality;
  World world;
  PatDetector pat;
  BehindGesture behind;
  float behindLog = 0;
  LookHold lookHold;
  float sinceNote = 9;
  int waveLog = 0;
  Memory memory;
  bool memoryIn = false;
  SpeechBubble bubble;
  SafePtrUnity<UnityEngine::GameObject> chair;
  Spot seat;
  SafePtrUnity<UnityEngine::GameObject> sofaGo;
  Spot sofa;
  float time = 0, faceTimer = 0, moodFaceTimer = 0, saveTimer = 30, ignoredTimer = 0;
  bool faceHeld = false;
  std::string said;
  float saidTimer = 0;
  float waveTime = -1, waveLength = 0;
  float lastBeckonAt = -1e9f, beckonGap = 0;
  HandGestures gestures;
  bool shooIgnored = false;
  float bowTime = -1, bowDeg = 0;
  float watchedFor = 0;
  float lookedAtYouAt = -1e9f;
  float beckonBackTime = -1, beckonBackLength = 0;
  float beckonBackW = 0;
  float beckonBackCurlT = 0;
  bool beckonBackRight = true;
  float tiltPitch = 0, tiltRoll = 0, tiltTimer = 0, tiltPitchNow = 0, tiltRollNow = 0;
  float grooveTimer = 3, grooveLeft = 0, grooveAmp = 0, grooveBig = 0, grooveLean = 0;
  bool grooveSway = false, grooveOn = false;
  int holdingWith = -1;
  int pendingHold = -1;
  bool pendingHoldRight = true;
  V3 holdVel{0, 0, 0};
  bool holdingRight = true, grumpyHold = false, holdWalking = false, holdBack = false;
  float holdTime = 0, holdSpeed = 0, pullFreeAt = 3;
  int holdingSecond = -1;
  bool secondRight = false;
  float secondTime = 0, bothW = 0;
  V3 bothVel{0, 0, 0};
  V3 bothWant{0, 0, 0}, bothOut{0, 0, 1};
  V3 reachAt[2] = {{0, 0, 0}, {0, 0, 0}};
  float easeOutW[2] = {0, 0};
  bool easeOutQuick = false;
  void EaseOutHands(float dt);
  bool Holds(int c) const { return c >= 0 && (holdingWith == c || holdingSecond == c); }
  bool gripWas[2] = {false, false};
  bool held = false;
  bool hasResume = false, resumeSit = false;
  Spot resumeTo;
  float resumeIn = 0;
  GameContext resumeContext = GameContext::Unknown;
  bool Grabbable() const {
    Spot to;
    bool sit;
    return !motion.Busy() || motion.Heading(to, sit) || motion.PushingSeat();
  }
  int patWith = -1;
  bool patFake = false;
  bool patGripWas[2] = {false, false};
  bool patClaims[2] = {false, false};
  float patNear[2] = {-1, -1};
  V3 patStart{0, 0, 0};
  V3 patHead{0, 0, 0};
  HandUpDetector handUp[2];
  float fiveTime = -1, fiveCool = 0, fiveLog = 0, handUpLog[2] = {0, 0};
  FiveGesture askFive;
  int askedHand = -1;
  float askCool = 0, askLog[2] = {0, 0}, bothUpFor = 0;
  float waveLater = -1;
  bool fiveQuick = false;
  float patTime = 0, patNext = 0;
  RubDetector patRub;
  V3 patSide{1, 0, 0};
  struct NoseNow {
    NosePinch::Pinch pinch;
    Characters::Profile who;
    int with = -1;
    bool fake = false;
    bool on[2] = {false, false}, downWas[2] = {false, false};
    bool mine[2] = {false, false};
    V3 from{0, 0, 0}, off{0, 0, 0}, grip{0, 0, 0}, along{0, 0, 0};
    bool low = false;
    float step = 0, stepFor = 0;
    float armW = 0, hint = 0;
  } nose;
  char const* NoseTaken() const;
  V3 NoseTip(Q& face) const;
  bool NoseHand(int i, bool found, bool faked, V3 grip, V3 along, bool gripDown);
  void NoseLetGo(char const* why);
  void NoseCue(NosePinch::Cue cue);
  void UpdateNose(float dt, V3 playerHead);
  bool patBliss = false;
  float patBlissFace = 0;
  float patLogTimer[2] = {0, 0}, patLogged[2] = {9, 9};
  float patRollWant = 0, patPitchWant = 0, patRollNow = 0, patPitchNow = 0;
  float hapticNear[2] = {-1, -1};
  float hapticTug = 0;
  bool hapticFake = false;
  float hourTimer = 0;
  RestLook::Look restLook;
  RestLook::Pose restPose = RestLook::Pose::Calm;
  bool restSet = false;
  float restHeadWant = 0, restHeadCalled = 0, restHeadNow = 0;
  float songWatched = 0, songPlayed = 0, songNotes = 0, songMetres = 0;
  M::V3 songHand[2] = {M::v3(0, 0, 0), M::v3(0, 0, 0)};
  bool songHandKnown[2] = {false, false};
  void CountHerPlaying(float dt);
  float patHeadLeft = 0, patHeadTime = 0, patSeconds = 0;
  int patHand = -1;
  bool patStarted = false;
  HeadPat::Plan patPlan;
  int patWant = -1;
  float patWantBy = 0;
  int patLast = -1, patStreak = 0;
  int patForce = 0;
  float eyesShut = 0, eyesShutNow = 0;
  bool pointRight = true;
  V3 pointTarget{0, 1.4f, 3.0f};
  float pointWant = 0, pointFresh = 0;
  struct MovedHand {
    V3 to{0, 0, 0}, at{0, 0, 0};
    float want = 0, fist = 0, fresh = 0, now = 0;
  } movedHand[2];
  struct HeldOut {
    V3 to{0, 1.4f, 0};
    float want = 0, fresh = 0, now = 0;
  } holdOut[2];
  struct GameHandsNow {
    bool right = true;
    float lift = 0, show = 0, want = 0, fresh = 0, now = 0;
    int shape = 0;
    int count = 0;
    float dip = 0, twist = 0, pumpFresh = 0;
    float bob = 0, countWant = 0, countFresh = 0, countNow = 0;
  } gameHands;
  Rps::Pump rpsPump;
  Rps::Answerer pumpAnswer;
  float pumpNoteAt = -99;
  bool playedLast = false;
  float pointNow[2] = {0, 0};
  V3 lastPlayerHead{0, 1.7f, 0};
  V3 carryFromSong{0, 0, 0};
  float carriedAt = -100;
  HopSkip hop;
  V3 hopLast{0, 0, 0};
  GameContext placedFor = GameContext::Unknown;
  float recentMisses = 0;
  int milestone = 0;
  float comboCountAgo = 99, comboShakeIn = -1;
  std::string comboWince, comboShake;
  float cheerCooldown = 0, busyFor = 0;
  bool busyMissed = false;
  float reactCooldown = 0;
  Posture lastPosture = Posture::Standing;
  bool placed = false;
  bool spotWide = false;
  float spotAge = 99;
  bool spotBad = false;

  World const& Now() const override { return world; }
  Mood& Feel() override { return mood; }
  Mood const& Feel() const override { return mood; }
  bool HasAnim(char const* s) const override { return motion.HasAnim(s); }
  void Loop(char const* s, float fade) override { motion.Loop(s, fade); }
  void Once(char const* s, float fade) override {
    if (thumbOn = std::string_view(s) == ThumbUp::kClip; !thumbOn) return motion.Once(s, fade);
    thumbTime = 0, thumbFade = 1, thumbHold = Rng::Range(0.8f, 1.2f);
    thumbRight = waveTime < 0 && Rng::Chance(0.5f);
    HeadTilt(8, thumbRight ? -4 : 4, 0.35f);
  }
  bool thumbOn = false, thumbRight = false;
  float thumbTime = -1, thumbFade = 0, thumbHold = 1;
  void UpdateThumbUp(float dt, V3 playerHead) {
    if (thumbTime < 0) return;
    thumbTime += dt;
    if (!thumbOn || SaberPlayDriver::ArmBusy() || HandOver::ArmBusy() || holdingWith >= 0 || patHeadLeft > 0) thumbFade -= dt / 0.3f;
    if (thumbFade <= 0 || thumbTime > ThumbUp::kUp + thumbHold + ThumbUp::kDown) thumbTime = -1;
    else ThumbUp::LateUpdate(*body, playerHead, thumbRight, thumbTime, thumbHold, smoothstep(thumbFade));
  }
  bool OnceDone() const override { return motion.OnceDone() && thumbTime < 0; }
  void StopOnce(char const* s) override { motion.StopOnce(s); }
  Spot FreeStandSpot() const {
    Spot s = RandomStandSpot();
    for (int i = 0; i < 8 && SeatSpace::Clear(motion.Seats(), s.pos) < SeatSpace::kRound; i++) s = RandomStandSpot();
    return motion.Free(s);
  }
  void UpdateSeats(float dt);
  float seatRetry = 0;
  float inSeatFor = 0, seatNotice = 0, seatLogIn = 0;
  bool steppingOut = false;
  std::string seatDoing;
  Posture seatPosture = Posture::Standing;
  bool KeepsPlaySpot(char const* who, bool asked = false) {
    bool duel = Duel::SideBySide() || (Duel::SideBySideStarting() && world.context == GameContext::Song);
    if (!SaberPlayDriver::Active() && !duel) return refusedWalk.clear(), false;
    if (refusedWalk != who) refusedWalk = who, ((void)0);
    if (asked) {
      std::string id = brain.CurrentId();
      if (!id.empty() && id != "steal-saber" && id != "solo-show" && id != "solo-bow" && id != "duel-play") endForRefusedWalk = id;
    }
    return true;
  }
  std::string refusedWalk;
  std::string endForRefusedWalk;
  bool KeepsPlaySpotFromIntention(char const* who) {
    std::string id = brain.CurrentId();
    if (id == "steal-saber" || id == "solo-show" || id == "solo-bow" || id == "duel-play") return false;
    return KeepsPlaySpot(who, true);
  }
  void WalkToRandomStandSpot() override {
    if (KeepsPlaySpot("a walk to another spot", true)) return;
    bool song = world.context == GameContext::Song;
    motion.SetMinRadius(song ? 2.0f : 0.5f);
    motion.WalkTo(song ? SpectatorSpot::Pick() : FreeStandSpot());
    world.sinceLastMove = 0;
  }
  bool StaysUp(char const* seat) const {
    if (!HandOver::KeepsHerUp()) return false;
    return true;
  }
  void WalkToSeatAndSit() override {
    if (KeepsPlaySpot("a walk to sit down", true) || StaysUp("the chair")) return;
    motion.SetMinRadius(world.context == GameContext::Song ? 1.2f : 0.5f);
    motion.WalkToSeat(seat);
    world.sinceLastMove = 0;
  }
  void StandUp() override {
    motion.StandUp();
    if (Rng::Chance(0.4f)) Voice::Play(Voice::Sound::Effort);
  }
  void WalkNearPlayer() override {
    if (KeepsPlaySpot("a walk to player", true)) return;
    motion.SetMinRadius(0.4f);
    motion.WalkTo(NearPlayerSpot(lastPlayerHead));
    world.sinceLastMove = 0;
  }
  void PatPlayerHead(float seconds) override {
    patHeadLeft = patSeconds = seconds;
    patHeadTime = 0;
    patStarted = false;
    if (patWant < 0 || time > patWantBy) patHand = -1, patWant = -1;
  }
  float PrepareHeadPat() override;
  void MoveSeat() override {
    if (!chair || KeepsPlaySpot("a walk to move the chair", true) || StaysUp("the chair")) return;
    std::vector<SeatSpace::Seat> others;
    if (HasSofa()) others.push_back(SeatSpace::Sofa(sofa.pos, sofa.yaw));
    if (treeInRoom) others.push_back(SeatSpace::Tree(TreeShape::Spot(sofa.pos.x)));
    auto good = [&](Spot const& to) { return SeatSpace::GoodDrag(others, seat.pos, to.pos, 0.8f) && ChairClear(to); };
    auto any = [] { return RandomSeatSpot(Rng::Chance(0.5f) ? 1.0f : -1.0f); };
    Spot next = any();
    for (int i = 0; i < 24 && !good(next); i++) next = any();
    if (!good(next)) return ((void)0);
    motion.SetMinRadius(0.5f);
    motion.PushSeat(chair->get_transform().ptr(), seat, next);
    world.sinceLastMove = 0;
  }
  bool MoveSeatTo(V3 pos, float yawDeg) override {
    if (!chair || (world.context != GameContext::Menu && !songChair)) return false;
    if (KeepsPlaySpot("a walk to drag the chair", true) || StaysUp("the chair")) return false;
    motion.SetMinRadius(world.context == GameContext::Song ? 1.2f : 0.5f);
    motion.PushSeat(chair->get_transform().ptr(), seat, {pos, yawDeg});
    world.sinceLastMove = 0;
    return true;
  }
  bool songChair = false;
  bool ChairIntoSong(V3 from, float yawDeg) override {
    if (!chair || world.context != GameContext::Song) return false;
    seat = {from, yawDeg};
    PlaceChair();
    chair->SetActive(true);
    songChair = true, songChairWhich = Song::Which();
    return true;
  }
  void ChairOutOfSong() override {
    songChair = false;
    if (chair && world.context == GameContext::Song) chair->SetActive(false);
    if (world.context != GameContext::Song) return;
    if (body) body->SetObstacles({});
    motion.SetSeats({});
  }
  bool ChairInSong() const override { return songChair && world.context == GameContext::Song; }
  void NoSitAfterDrag() override { motion.NoSitAfterPush(); }
  int songChairWhich = -1;
  bool DragSeatTo(V3 pos, float yawDeg) override {
    if (!chair || (world.context != GameContext::Menu && !songChair)) return false;
    if (KeepsPlaySpot("a walk to drag the chair", true)) return false;
    motion.SetMinRadius(world.context == GameContext::Song ? 1.2f : 0.5f);
    motion.PushSeat(chair->get_transform().ptr(), seat, {pos, yawDeg}, false);
    world.sinceLastMove = 0;
    return true;
  }
  bool SeatNear(V3 p, float m) const override { return !motion.Seats().empty() && SeatSpace::Clear(motion.Seats(), p) < m; }
  bool ChairSpot(V3& pos, float& yawDeg) const override {
    if (!chair) return false;
    pos = seat.pos, yawDeg = seat.yaw;
    return true;
  }
  Spot SofaSeat() const { return {add(sofa.pos, rot(euler(0, sofa.yaw, 0), v3(kSofaSeatX, 0, 0))), sofa.yaw}; }
  bool HasSofa() const override { return sofaGo && world.context == GameContext::Menu; }
  bool OnSofa() const override;
  void WalkToSofaAndSit() override;
  void LieDown() override;
  void SitUp() override { motion.SitUp(); }
  bool Lying() const override { return motion.Lying(); }
  V3 OffSofa(V3 p) const;
  void Nudge(char const* what) override;
  void StopHere() override;
  bool Moving() const override { return motion.Busy(); }
  void LoopOwnerGone() override { motion.LoopOwnerGone(); }
  V3 Position() const override { return self ? self->get_position() : v3(0, 0, 0); }
  float Yaw() const override { return self ? self->get_eulerAngles().y : 0; }
  void WalkStraightTo(V3 pos, float yaw, float speed) override;
  void SetWalkSpeed(float speed) override { motion.SetWalkSpeed(speed); }
  void Face(Expression e, float weight, float seconds) override;
  void LookAt(V3 world, float seconds) override;
  void LookAtPlayer(float seconds) override;
  void ShakeHead(float seconds) override { gaze.Shake(seconds); }
  struct SayingNo {
    float t = -1, weight = 1, speed = 1, size = 1, said = -1e9f;
    int style = 0, last = -1;
    bool right = true, upper = false;
  } no;
  void SayNo(NoGesture::Mood mood) override;
  float SinceNo() const override;
  bool NoHandTaken(bool right) const;
  void UpdateNo(float dt);
  void ResetLook(char const* why) override;
  struct LookLog {
    std::string from, what;
    float at = -99;
    int quiet = 0;
  } lookLog;
  void LogLook(char const* what, float seconds);
  float turnedFor = 0, turnedLog = 0;
  void WatchHead(float dt);
  void FacePart(FaceChannel c, Expression e, float weight, float seconds) override;
  void FaceMicro(MicroKind m, float strength) override { face.Micro(m, strength); }
  void Lips(float open, int vowel) override { face.Lips(open, vowel); }
  V3 MenuScreens() const override { return v3(0, 1.4f, 3.0f); }
  void Say(std::string const& what) override;
  void SayVoiced(std::string const& what, std::string const& soundFrom) override;
  void SayWithSound(std::string const& what, int sound) override;
  void AnimSpeed(float speed) override;
  void CloseEyes(float seconds) override { eyesShut = seconds; }
  void WalkTo(V3 pos, float yawDeg) override;
  void PointAt(bool right, V3 target, float weight) override;
  V3 PlayerHead() const override { return lastPlayerHead; }
  void MoveHand(bool right, V3 to, float weight, float fist) override;
  void TouchWith(bool right, V3 world, float weight) override;
  bool OwnChin(V3& out, Q& face) const override;
  void HandAt(bool right, V3 wrist, float weight, float fist) override;
  void GameHands(bool fistRight, float lift, float show, int shape, float weight) override;
  void GameCount(int fingers, float bob, float weight) override;
  void GamePump(float dip, float twist) override { gameHands.dip = dip, gameHands.twist = twist, gameHands.pumpFresh = 0.2f; }
  void UpdateGameHands(float dt);
  void HoldOutHand(bool right, V3 towards, float weight) override;
  bool HoldingHands() const override { return holdingWith >= 0; }
  void RestHead(float pitchDeg) override { restHeadWant = pitchDeg, restHeadCalled = 0.15f; }
  void HeadTilt(float pitchDeg, float rollDeg, float seconds) override;

  void WalkToSpot(V3 pos, float yaw, float minRadius) override {
    motion.SetMinRadius(minRadius);
    motion.WalkTo({pos, yaw});
    world.sinceLastMove = 0;
  }
  void StepToSpot(V3 pos, float yaw, float minRadius, float speed) override {
    motion.SetMinRadius(minRadius);
    motion.StepTo({pos, yaw}, speed);
    world.sinceLastMove = 0;
  }
  V3 StepLeft(float& speed) const override { return motion.StepLeft(speed); }
  void KeepOutRadius(float r) override { motion.SetMinRadius(r); }

  void PlaceChair();

  void SeatObstacles();
  bool TreeUp() const;
  bool TreePlaceFree() const;
  void PlaceSeats();
  static bool ChairClear(Spot const& s);
  static Spot ClearSeatSpot(float side);
  bool treeInRoom = false;

  void ResetInteractions();

  void Spawn();

  Festive::Festival const* wearing = nullptr;
  void Dress();
  int spawnStep = 0;
  void StepSpawn();

  void Rebuild();

  void SetVisible(bool v);

  void UpdateGroove(float dt);

  Q HeadExtra(float dt);

  void UpdatePat(float dt, V3 headPos, bool paused);

  bool PlayingNow() const { return world.context == GameContext::Song && !Song::Current().paused; }
  bool FaceOnly() const { return PlayingNow() && world.densityAhead >= 3; }
  void PatLook(float seconds);

  void ContinuePat(float dt, V3 p, V3 headPos);

  void StopPat(char const* why);

  bool UpdateHolding(float dt, std::vector<std::pair<V3, int>> const& hands);

  void StartHolding(int controller, bool right);

  void StartSecond(int controller);
  void StopSecond(bool pulledFree);
  void LetGoFirst();

  void StopHolding(bool pulledFree);

  bool UpdateResume(float dt);

  void UpdateWorld(float dt);

  void UpdateFace(float dt);

  void OnPat(bool again = false);

  bool FacesPlayer() const override;

  void UpdateAskedFive(float dt, V3 playerHead, V3 headPos, bool facingIt, bool const busy[2]);

  static constexpr float kArmsUp = 2.0f;
  Invites::ArmsUp armsUp;
  Invites::FloorTap floorTap;
  bool armsSeen = false, armsAnswered = false, armsLogged = false, callLogged = false;
  float callLeft = 0, tapQuiet[2] = {0, 0}, tapLog = 0;
  char const* CantJoin() const;
  void DropWalk();
  int UpdateInvites(float dt, V3 playerHead, V3 playerFwd);

  static constexpr float kFastFive = 0.9f;
  void UpdateQuickFive(float dt, V3 playerHead, V3 headPos, bool paused);

  void OnWave(bool evenMoving = false);

  void UpdateBehind(float dt, V3 playerHead, V3 playerFwd, V3 headPos);

  void UpdatePauseIdle(bool paused, float pdt);
  void Lean(float degrees) override { leanWant = degrees, leanCalled = 0.15f; }
  void Upper(UpperMove const& m) override { upperWant = m, upperFresh = 0.15f; }
  void StepUpper(float dt);
  UpperMove upperWant, upperNow;
  float upperFresh = 0;
  bool upperMoves = false;
  void Jolt(float headDeg, float bowDeg) override { tiltPitchNow += headDeg, lean += bowDeg; }
  bool UpperBody(char const* s) override;
  char const* upperClip = nullptr;
  bool upperOn = false;
  float upperW = 0;
  char const* pauseIdle = nullptr;
  Body* pauseBody = nullptr;
  float lean = 0, leanWant = 0, leanCalled = 0;
  char const* pauseLast = nullptr;
  float pauseFor = 0, pauseGlance = 0, pauseSound = 0;
  bool pauseWaved = true;

  void UpdateWave(float dt);

  bool WantsToReact(float base);

  void OnSongEvent(Song::Event e, int value);

  void SongEffort(char const* how);

  void CompareScores();
  std::string RivalKey() const { return body && body->Model() && !face.ModelKey().empty() ? face.ModelKey() : getPluginConfig().Character.GetValue(); }
  Rivalry::Tally RivalTally() const;

  bool WantsToCheer(float base);
  void UpdatePlayUrge(float dt);

  void UpdatePassage(float dt);

  void UpdateNiceTrick(float dt);
  void UpdateTrickCheer(float dt, M::V3 playerHead);
  float trickCheer = -1, trickCheerFade = 0;
  bool trickCheerRight = false, trickThumb = false;

  void Cheer(float strength, Voice::Moment words = Voice::Moment::None, std::string const* say = nullptr);
  bool MayHype() const;
  void CountCombo(int combo, bool test = false);
  void ComboBroke(int broken, bool test = false);
  void UpdateComboHype(float dt);
  int MapNotes() const;

  void UpdatePointing(float dt);
  void DrawPointing();

  void UpdateMovedHands(float dt);
  void UpdateHoldOut(bool right, float dt);

  void UpdateHeadPat(float dt, V3 playerHead);
  int PatHand(float side) const;
  bool HeadPatHer(HeadPat::Her& her, V3 fwd);

  void OnBeckon(int outcome);

  char const* CantAnswer() const;
  bool SmallThing(std::string const& cur) const;

  void OnShoo(int outcome);

  void OnClap();

  void UpdateBow(float dt);

  Catch::Input CatchInput(V3 playerHead, V3 playerFwd, V3 headPos) const;

  void UpdateBeckonBack(float dt);

  bool LooksAtYou(V3 headPos, V3 playerHead) const;
  bool NoticesYou(bool beckon) const;

  void UpdateTiltGame(Q playerRot, V3 playerHead, V3 headPos, StareReactor::Allow const& calm, float dt);

  StareReactor::Allow StareAllow(bool paused) const;

};
}
