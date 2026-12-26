#include "Npc/SaberPlayDriver.hpp"
#include "Npc/PlayerInput.hpp"
#include "Npc/SaberBodyNow.hpp"
#include "Npc/SoloFeet.hpp"
#include "Npc/SoloShow.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

#include "Config.hpp"
#include "Core/Song.hpp"
#include "Npc/Duel.hpp"
#include "GlobalNamespace/OVRInput.hpp"
#include "GlobalNamespace/PauseController.hpp"
#include "Npc/HandHaptics.hpp"
#include "Npc/HandleGrip.hpp"
#include "Npc/HoldOutAt.hpp"
#include "Npc/PlayerHands.hpp"
#include "Npc/SaberControl.hpp"
#include "Npc/SaberPlay.hpp"
#include "Npc/SaberPlay/MakeRoom.hpp"
#include "Npc/SaberPlay/WallDodge.hpp"
#include "Npc/SaberTricks.hpp"
#include "Npc/TrickEnv.hpp"
#include "Npc/TrickFollow.hpp"
#include "Npc/SaberGesture.hpp"
#include "UnityEngine/Renderer.hpp"
#include "UnityEngine/Time.hpp"
#include "Utils/Guard.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber::SaberPlayDriver {
using namespace M;
namespace {
constexpr float kGripBack = 0.04f;
constexpr float kTakeDistance = 0.15f;
constexpr float kPullDistance = 0.80f;
constexpr float kPullAfter = 0.9f;
constexpr float kReachGiveUp = 1.6f;
constexpr float kGripEase = 0.15f;
constexpr float kRaiseTime = 0.45f;
constexpr float kRestTimeout = 2.5f;
constexpr float kFollowThrough = 0.45f;
constexpr float kNoThanks = 0.3f;
constexpr float kBladeToHead = 0.18f;
constexpr float kPresentTime = 0.35f;
constexpr float kNiceRaiseTime = 0.35f;
constexpr float kMinCalmToThrow = 1.8f;
constexpr float kHoldOutReach = 0.47f, kHoldGrab = 0.25f, kHoldLongest = 3.5f, kHoldLongestNicely = 2.6f;
constexpr float kHoldYouWithin = 1.3f;
constexpr float kHoldCalm = 6.0f;
constexpr float kLookAhead = 1.5f;
constexpr float kFarLookAhead = 1.9f;
constexpr float kStayOver = 0.7f;
constexpr float kMeetAhead = 0.82f;
constexpr float kTurnBoth = 0.20f;
constexpr float kTorsoLead = 0.20f;
constexpr float kDanceSway = 0.11f;
constexpr float kDanceBounce = 0.034f;
constexpr float kMaxShift = 0.42f;
constexpr float kLaneSway = 0.9f, kLaneCalm = 1.5f;
constexpr float kMaxLean = 0.30f;
constexpr float kPlayerSpace = 0.28f;
constexpr float kDiagEvery = 3.5f;

struct Arm {
  char const* backHow = "";
  Phase phase = Phase::Idle;
  bool right = true;
  float t = 0;
  float weight = 0;
  bool flowing = false;
  float grip = 0;
  V3 absorb{0, 0, 0};
  float absorbT = -1, absorbTau = 0.08f;
  bool fumble = false;
  float wristOver = 0, wristBefore = 0, gripGap = 0;
  V3 relaxTarget{0, 0, 0}, relaxGoal{0, 0, 0};
  SaberPlayer player;
  SaberTricks tricks;
  Interop::TriickSaber::Style trickStyle;
  SaberPose shown{};
  BladeByEyes byEyes;
  BladeByEyes backByEyes;
  bool goesBack = false;
  float joinSpin = 0;
  float joinAt = -1e9f;
  bool gesture = false;
  SaberGesture::Kind gKind = SaberGesture::Kind::Point;
  float gT = 0, gDur = 0;
  float gFade = -1;
  bool gLead = false;
  std::vector<SaberGesture::Key> gKeys;
  SaberGesture::Pose gCue;
  SaberPose last{V3(0, 0, 0), Q(0, 0, 0, 1)};
  SaberPose raiseFrom{V3(0, 0, 0), Q(0, 0, 0, 1)};
  float beat = 0.5f;
  bool thrown = false;
  bool giveBackAsked = false;
  bool nicely = false;
  float present = 0;
  SaberPose presentFrom{V3(0, 0, 0), Q(0, 0, 0, 1)};
  float homeIn = 0;
  int style = -1;
  bool mayHold = true, gripWas = true;
  bool byHand = false;
  float patience = 0;
  bool inHand = false;
  float holdT = 0;
  HoldOut::Held out;
  bool walking = false;
  bool switched = false;
  float diagFrom = 0;
  Song::CompanionPlay diagStats;
  int swings = 0;
  int laneHit[4] = {}, laneAll[4] = {};
  std::string wristPerCut;
  struct Total {
    float from = -1;
    int planned = 0, cut = 0, close = 0, unreachable = 0, good = 0, bad = 0, missed = 0, swings = 0;
    int goodCuts = 0, wrist40 = 0, crossed = 0, seen = 0, turnN = 0;
    float worstReach = 0, wristOver = 0, wristBefore = 0, gripGap = 0, turnSum = 0, rootYawSum = 0;
    float roomMax = 0, hipsMax = 0;
  } total;
  struct Trace {
    float t;
    V3 base, dir;
    Body::GripInfo grip;
  };
  Trace trace[160];
  int traceN = 0;
  int crossed = 0, seen = 0;
  float runK = 0;
  float turnSum = 0, rootYawSum = 0;
  int turnN = 0;
  float armLength = 0;
};

Arm arms[2];
float trickSong = 1;
SaberTricks::Pace trickPace;
BladesApart bladesApart;
float trickSongLen = -1, trickSongAt = 0;
V3 gestureSpot{0, 0, 0}, gestureFwd{0, 0, 1};
struct {
  float k = 0;
  bool on = false;
  float tilt = 0.6f;
  bool idle = false;
  bool resuming = false;
  float resumeFor = 0;
  SafePtrUnity<GlobalNamespace::PauseController> menu;
} pausePose;
float PauseK() { return pausePose.k * pausePose.k * (3 - 2 * pausePose.k); }
float NextNoteReal(Song::Now const& song) {
  float next = 9;
  for (auto& a : arms)
    if (a.phase == Phase::Playing && a.player.Active()) next = std::min(next, a.player.NextNoteIn(song.time) / std::max(0.5f, song.songSpeed));
  return next;
}
float logGrip = -1;
constexpr float kGripTrace = 40;
bool logNotes = false;
void LogTotal(int s, Arm& a);
struct Letting {
  bool right = true;
  float weight = 0;
  V3 target{0, 0, 0};
  Q saber{0, 0, 0, 1};
  float grip = 0;
};
Letting letting;
float styleSkill = 0.95f, styleSwing = 1.0f;
enum Style { Flip, Lob, Hold, kStyles };
char const* const kStyleNames[] = {"a flip", "a gentle lob", "held out to the player"};
int lastStyle = -1;

bool Valid(int s) { return s == 0 || s == 1; }
const char* Name(int s) { return s == 0 ? "A" : "B"; }

bool HasSaber(Phase p) { return p == Phase::Playing || p == Phase::Resting || p == Phase::Raising; }
Offer offer;
bool offerThisMapOnly = false;

void SetSaber(int s, Arm& a, V3 pos, Q rot) {
  if (PauseK() <= 0) SaberControl::SetPose(s, pos, rot);
  a.last = {pos, rot};
}

V3 Handle(Arm const& a) { return add(a.last.position, rot(a.last.rotation, v3(0, 0, -kGripBack))); }

void ToIdle(Arm& a, V3 relaxTarget) {
  LogTotal(static_cast<int>(&a - arms), a);
  if (a.player.Active()) a.player.End();
  a.phase = Phase::Idle;
  a.nicely = false;
  a.t = 0;
  a.relaxTarget = a.relaxGoal = relaxTarget;
}

V3 Shoulder(Body& body, bool right, UnityEngine::Transform* self) {
  V3 s;
  if (body.ShoulderPosition(right, s)) return s;
  V3 side = rot(self->get_rotation(), v3(right ? 0.18f : -0.18f, 0, 0));
  return add(add(self->get_position(), v3(0, 1.35f, 0)), side);
}

template <typename T>
float NjsOf(T const& now) {
  if constexpr (requires { now.njs; }) return now.njs;
  else return 0;
}

void StartPlaying(int s, Arm& a, Body& body, UnityEngine::Transform* self) {
  SaberPlayConfig cfg;
  float njs = NjsOf(Song::Current());
  if (njs > 1) cfg.njs = njs;
  cfg.skill = styleSkill;
  cfg.swing = styleSwing;
  cfg.flow = 1.0f;
  a.flowing = cfg.flow > 0;
  cfg.seed = (uint32_t)Rng::RangeInt(1, 1 << 30);
  cfg.hand = a.right ? 1 : -1;
  cfg.bladeLength = SaberControl::BladeLength(s);
  cfg.gripBack = kGripBack;
  cfg.tipAcross = 0.8f;
  cfg.avoidOtherColour = false;
  V3 sh = Shoulder(body, a.right, self), hand;
  float reach;
  if (body.ArmReach(a.right, reach)) cfg.armLength = std::clamp(reach * 0.98f, 0.35f, 0.75f);
  else if (a.armLength > 0) cfg.armLength = a.armLength;
  else if (body.HandPosition(a.right, hand)) cfg.armLength = std::clamp(len(sub(hand, sh)) * 1.02f, 0.4f, 0.7f);
  a.armLength = cfg.armLength;
  V3 pos;
  Q r;
  if (!SaberControl::SaberPose(s, &pos, &r)) pos = Shoulder(body, a.right, self), r = self->get_rotation();
  a.last = {pos, r};
  a.player.Begin(s, cfg, PlayerSpace{}, Song::Current().time, a.last);
  a.tricks.Reset();
  a.byEyes = {};
  a.joinSpin = 0;
  a.gesture = false;
  a.tricks.Seed(cfg.seed * 2654435761u + 17);
  a.trickStyle = Interop::TriickSaber::ReadStyle(a.right);
  if (auto sg = Song::Current(); sg.length != trickSongLen || sg.time < trickSongAt - 1) {
    trickSongLen = sg.length, trickSongAt = sg.time;
    trickSong = Rng::Range(0.85f, 1.25f), trickPace = {}, bladesApart = {};
  }
  trickSongAt = std::max(trickSongAt, Song::Current().time);
  a.phase = Phase::Playing;
  a.t = 0;
  LogTotal(s, a);
  a.diagFrom = Song::Current().time;
  a.total = {}, a.total.from = a.diagFrom;
  a.diagStats = Song::CompanionStats(s);
  a.traceN = a.swings = a.crossed = a.seen = a.turnN = 0;
  a.turnSum = a.rootYawSum = 0;
  a.runK = 0;
  a.wristPerCut.clear();
  a.grip = a.wristOver = a.wristBefore = a.gripGap = 0;
  for (int i = 0; i < 4; i++) a.laneHit[i] = a.laneAll[i] = 0;
  a.thrown = false;
  if (a.giveBackAsked) {
    a.player.Finish(Song::Current().time);
    a.phase = Phase::Resting;
  }
}

struct {
  using Spring = SoloFeet::Spring;
  Spring shift, lean, turn , freeHand, duck ;
  float weight = 0, freeWeight = 0, leaving = 0;
  float gaveUpAt = -1;
  bool freeRight = false;
  V3 stepTo{0, 0, 0};
  float stepNote = -1;
  V3 laneSway{0, 0, 0};
  float laneAt = 0;
  V3 applied{0, 0, 0};
  V3 playerHead{0, 1.6f, 0};
  bool clear = true;
  V3 root{0, 0, 0};
  int frame = -1;
  bool walking = false;
  float dance = 0;
  float sway = 0, bounce = 0, heel[2] = {0, 0};
  bool halfTime = false;
  SP::MakeRoom room;
  V3 aside{0, 0, 0};
  SP::WallDodge walls;
  float top = 0;
  float wallFor = -1, tookWall = -1;
  bool soloFeet = false;
  V3 soonShift{0, 0, 0};
} moves;
struct {
  V3 origin{0, 0, 0};
  Q rotation{0, 0, 0, 1};
  int frame = -1;
  LaneHand hands[2];
  int n = 0;
} lane;
BodyNow bodyNow;

struct {
  float degrees = 0, hold = 0, t = -1;
  float k = 0, release = -1;
} bow;
bool InOwnLane() { return lane.frame >= 0 && UnityEngine::Time::get_frameCount() - lane.frame <= 1; }
struct PlayHand {
  SaberPlayer const* player = nullptr;
  bool right = false, flowing = false, playing = false;
  SaberPose last{};
  float armLength = 0;
  bool own = false;
};
int PlayHands(PlayHand (&out)[2]) {
  int n = 0;
  for (auto& x : arms)
    if (HasSaber(x.phase) && x.player.Active()) out[n++] = {&x.player, x.right, x.flowing, x.phase == Phase::Playing, x.last, x.armLength, true};
  if (n == 0 && InOwnLane())
    for (int i = 0; i < lane.n && n < 2; i++)
      if (auto const& h = lane.hands[i]; h.player && h.player->Active()) out[n++] = {h.player, h.right, h.flowing, true, h.last, h.armLength, false};
  return n;
}
struct {
  V3 at{0, 0, 0};
  float weight = 0, k = 1;
  int frame = -1;
} into;
bool LeansIn() { return into.frame >= 0 && UnityEngine::Time::get_frameCount() - into.frame <= 1 && into.weight > 0; }
struct {
  BodyExtra e;
  int frame = -1;
} extra;
bool Extra() { return extra.frame >= 0 && UnityEngine::Time::get_frameCount() - extra.frame <= 1 && extra.e.weight > 0; }

SP::WallDodge::Want DodgeWalls(V3 root, V3 laneOrigin, Q laneRot, float pref, float notes, V3 playerHead,
                               std::vector<SP::WallDodge::Note>& coming) {
  auto song = Song::Current();
  float speed = std::max(0.5f, song.songSpeed);
  static std::vector<Song::WallInfo> got;
  static std::vector<SP::WallDodge::Wall> walls;
  static float upTo = -1, last = -1;
  static int map = -1;
  float ahead = song.time + 2.5f * speed;
  if (Song::Which() != map || song.time < last - 0.5f) walls.clear(), upTo = song.time - 1, map = Song::Which();
  last = song.time;
  if (ahead > upTo) {
    Song::WallsBetween(upTo, ahead, got);
    upTo = ahead;
    for (auto const& w : got)
      if (walls.size() < 400 && w.width >= 1 && w.width <= 4 && w.height >= 1 && w.lineIndex >= -1 && w.lineIndex + w.width <= 5 && w.lineLayer >= 0 && w.lineLayer <= 2)
        walls.push_back({w.time, w.duration, w.lineIndex, w.width, w.lineLayer, w.height});
  }
  std::erase_if(walls, [&](SP::WallDodge::Wall const& w) { return w.time + w.duration < song.time - 1; });
  V3 inLane = rot(inv(laneRot), sub(root, laneOrigin)), you = rot(inv(laneRot), sub(playerHead, laneOrigin));
  SP::WallDodge::Body b;
  b.x = inLane.x, b.z = inLane.z;
  if (moves.top > 1.0f) b.top = moves.top, b.hips = 0.56f * moves.top;
  float njs = song.njs > 1 ? song.njs : 16.0f;
  float youX = std::abs(you.z - inLane.z) < 0.8f ? you.x : 1e6f;
  return moves.walls.Plan(walls, b, song.time, njs, pref, notes, youX, coming.data(), (int)coming.size());
}
struct {
  V3 left{0, 0, 0};
  float speed = 0;
  int frame = -1;
} walk;
bool PlaysWalking() { return walk.frame >= 0 && UnityEngine::Time::get_frameCount() - walk.frame <= 1 && len(walk.left) > 0.02f; }

void StepBody(Body& body, UnityEngine::Transform* self, V3 playerHead, float dt) {
  V3 root = self->get_position();
  int frame = UnityEngine::Time::get_frameCount();
  float moved = len(flat(sub(root, moves.root)));
  bool fresh = moves.frame < 0 || frame > moves.frame + 1 || moved > 0.3f;
  moves.frame = frame, moves.root = root, moves.playerHead = playerHead;
  Body::PlayPose pose;
  if (fresh) {
    moves.shift = moves.lean = moves.turn = moves.freeHand = {};
    moves.weight = moves.freeWeight = moves.leaving = 0;
    moves.dance = moves.sway = moves.bounce = moves.heel[0] = moves.heel[1] = 0;
    moves.stepNote = -1;
    moves.clear = true;
    moves.duck = {};
    moves.walls.Reset();
    moves.wallFor = moves.tookWall = -1;
    moves.applied = moves.aside = moves.laneSway = v3(0, 0, 0);
    moves.room.Reset();
    letting.weight = 0;
    for (auto& x : arms)
      if (x.phase == Phase::Idle || x.phase == Phase::Failed) x.weight = x.grip = 0;
    return body.ApplyPlayPose(pose, dt);
  }
  bool paused = dt <= 0;
  PlayHand hands[2];
  int holding = PlayHands(hands);
  bool const laneHands = holding > 0 && !hands[0].own;
  PlayHand* a = nullptr;
  auto song = Song::Current();
  for (int i = 0; i < holding; i++)
    if (!a || hands[i].player->NextNoteIn(song.time) < a->player->NextNoteIn(song.time)) a = &hands[i];
  bool walking = PlaysWalking();
  if (walking && !moves.walking) moves.stepNote = -1;
  if (!paused) moves.walking = walking;
  bool standing = paused || moved < 0.1f * dt || walking;
  bool on = a && standing;
  bool posed = on || (!a && (InOwnLane() || LeansIn() || Extra()) && standing);
  if (!paused) {
    moves.leaving = posed ? 0 : moves.leaving + dt;
    bool back = !standing || moves.leaving > 1.6f || (moves.leaving > 0.1f && len(moves.shift.now) < 0.03f && body.PlayFeetHome());
    moves.weight = std::clamp(moves.weight + (posed ? dt / 0.35f : back ? -dt / 0.25f : 0), 0.0f, 1.0f);
  }
  Q facing = self->get_rotation();
  V3 right = rot(facing, v3(1, 0, 0)), fwd = rot(facing, v3(0, 0, 1));
  V3 wantShift{0, 0, 0}, wantLean{0, 0, 0}, wantTurn{0, 0, 0}, wantFree{0, 0, 0};
  float duckTo = 0;
  static std::vector<SP::WallDodge::Note> coming;
  coming.clear();
  auto dodge = [&](float notes) {
    if (laneHands && Duel::HerFailed()) return;
    bool own = InOwnLane();
    V3 origin = own ? lane.origin : v3(0, 0, 0);
    Q laneRot = own ? lane.rotation : Q(0, 0, 0, 1);
    V3 across = rot(laneRot, v3(1, 0, 0));
    float pref = dot(add(wantShift, wantLean), across);
    auto d = DodgeWalls(root, origin, laneRot, pref, notes, playerHead, coming);
    duckTo = d.crouch;
    if (d.walls == 0) return;
    float hips = std::clamp(d.side, -kMaxShift, kMaxShift);
    wantShift = add(sub(wantShift, mul(across, dot(wantShift, across))), mul(across, hips));
    wantLean = add(sub(wantLean, mul(across, dot(wantLean, across))), mul(across, d.side - hips));
    if (d.first != moves.wallFor && (std::abs(d.side - pref) > 0.1f || d.crouch > 0.08f)) {
      moves.wallFor = d.first;
    }
    if (d.hit && d.hitWall != moves.tookWall) {
      moves.tookWall = d.hitWall;
      moves.turn.vel.y += Rng::Range(0.35f, 0.6f);
      moves.lean.vel = sub(moves.lean.vel, mul(fwd, Rng::Range(0.25f, 0.45f)));
    }
  };
  if (!laneHands || song.time < moves.laneAt) moves.laneSway = v3(0, 0, 0);
  moves.laneAt = laneHands ? song.time : 0;
  if (on && !paused) {
    float speed = std::max(0.5f, song.songSpeed), sum = 0.25f, low = 0, next = 9;
    V3 pull{0, 0, 0};
    if (moves.stepNote >= 0 && (song.time > moves.stepNote + 0.1f || song.time < moves.stepNote - 3)) moves.stepNote = -1;
    float out = a->right ? 1.0f : -1.0f;
    bool both = holding == 2 && hands[0].playing && hands[1].playing;
    for (int i = 0; i < holding; i++) {
      auto& x = hands[i];
      if (!x.playing) continue;
      V3 upright = sub(Shoulder(body, x.right, self), moves.applied);
      for (auto const& n : x.player->Notes()) {
        float in = (n.noteTime - song.time) / speed;
        if (in < -0.03f || in > (n.outcome == SaberNoteOutcome::Unreachable ? kFarLookAhead : kLookAhead)) continue;
        next = std::min(next, std::max(in, 0.0f));
        float w = std::exp(-in / 0.45f);
        if (in >= 0 && in < 0.8f && coming.size() < 24)
          coming.push_back({InOwnLane() ? rot(inv(lane.rotation), sub(n.target, lane.origin)).x : n.target.x, n.target.y - root.y, w});
        V3 from = add(n.target, mul(right, x.right ? 0.22f : -0.22f));
        V3 off = flat(sub(from, upright));
        if (walking)
          off = sub(off, mul(norm(walk.left), std::min(len(walk.left), walk.speed * std::max(in, 0.0f))));
        off = mul(right, dot(off, right));
        if (n.outcome == SaberNoteOutcome::Unreachable) {
          if (in > 0.3f && len(flat(n.shift)) > 0.01f && (moves.stepNote < 0 || n.noteTime < moves.stepNote + 1e-3f))
            moves.stepTo = add(sub(moves.applied, moves.aside), flat(n.shift)), moves.stepNote = n.noteTime;
          if (n.target.y < 1) low += w;
          continue;
        }
        if (moves.stepNote >= 0 && n.noteTime > moves.stepNote && n.noteTime < moves.stepNote + kStayOver * speed &&
            std::abs(dot(sub(n.target, upright), right)) > 1.1f)
          moves.stepNote = n.noteTime;
        pull = add(pull, mul(off, w));
        if (n.target.y < 1) low += w;
        sum += w;
      }
    }
    if (laneHands) moves.laneSway = add(moves.laneSway, mul(sub(mul(pull, 1 / sum), moves.laneSway), 1 - std::exp(-dt / kLaneCalm)));
    wantShift = both ? (laneHands ? mul(moves.laneSway, kLaneSway) : v3(0, 0, 0)) : mul(pull, 0.75f / sum);
    if (float l = len(wantShift); l > kMaxShift * 0.7f) wantShift = mul(wantShift, kMaxShift * 0.7f / l);
    if (moves.stepNote >= 0) {
      V3 must = moves.stepTo;
      float l = len(must);
      wantShift = l > kMaxShift ? mul(must, kMaxShift / l) : must;
      wantLean = sub(must, wantShift);
      if (float ll = len(wantLean); ll > kMaxLean) wantLean = mul(wantLean, kMaxLean / ll);
    }
    dodge(std::clamp(sum - 0.25f, 0.0f, 1.0f));
    float beat = song.beat;
    float calm = std::clamp(1.3f - Song::Density(song.time, song.time + 2) / 7, 0.35f, 1.0f);
    float bounce = song.bpm > 0 ? 0.5f + 0.5f * std::cos(2 * PI * beat) : 0;
    wantShift = add(wantShift, mul(right, 0.03f * calm * std::sin(PI * beat)));
    auto midOf = [&](PlayHand const& x) {
      SaberPose soon = x.last;
      if (x.playing) soon = x.player->PoseAt(song.time + kTorsoLead * speed);
      return add(soon.position, mul(rot(soon.rotation, v3(0, 0, 1)), 0.45f));
    };
    V3 mid = midOf(*a);
    if (both) {
      float n0 = std::max(0.0f, hands[0].player->NextNoteIn(song.time)), n1 = std::max(0.0f, hands[1].player->NextNoteIn(song.time));
      float w0 = std::exp(-(n0 - std::min(n0, n1)) / 0.3f), w1 = std::exp(-(n1 - std::min(n0, n1)) / 0.3f);
      mid = mul(add(mul(midOf(hands[0]), w0), mul(midOf(hands[1]), w1)), 1 / (w0 + w1));
    }
    V3 to = sub(mid, add(root, moves.shift.now));
    float yaw = std::atan2(dot(to, right), std::max(0.15f, dot(to, fwd))) * RAD;
    float turnBy = (both ? kTurnBoth : 0.65f) * (a->flowing ? 1.2f : 1.0f);
    wantTurn = v3(std::clamp(turnBy * yaw, -42.0f, 42.0f),
                  0.025f + 0.022f * calm * bounce + 0.05f * std::min(1.0f, low / sum),
                  4.0f * calm * std::sin(PI * beat) + 14 * dot(moves.shift.vel, right) * 0.35f);
    V3 saberSide = sub(a->last.position, Shoulder(body, a->right, self));
    wantFree = add(add(mul(right, -out * (0.24f + 0.10f * std::abs(dot(saberSide, right)))), v3(0, -0.24f - 0.22f * saberSide.y, 0)),
                   mul(fwd, 0.16f - 0.35f * dot(saberSide, fwd) + (0.05f * calm + 0.06f * moves.dance) * std::sin(PI * beat)));
  } else if (posed && !paused) {
    dodge(0);
  }
  if (LeansIn() && !paused) {
    V3 chestNow = sub(mul(add(Shoulder(body, true, self), Shoulder(body, false, self)), 0.5f), moves.applied);
    V3 to = flat(sub(into.at, chestNow));
    float far = len(to), w = smoothstep(into.weight) * into.k;
    float need = std::clamp(far - 0.30f, 0.0f, 0.40f) * w;
    if (far > 1e-3f) {
      V3 dir = mul(to, 1 / far);
      wantShift = add(wantShift, mul(dir, 0.4f * need));
      wantLean = add(wantLean, mul(dir, 0.6f * need));
      float yaw = std::atan2(dot(to, right), std::max(0.1f, dot(to, fwd))) * RAD;
      wantTurn.x += std::clamp(0.5f * yaw, -30.0f, 30.0f) * w;
    }
    wantTurn.y += std::clamp((chestNow.y - 0.35f - into.at.y) * 0.5f, 0.0f, 0.18f) * w;
  }
  SaberGesture::BodyAdd gBody;
  for (auto& x : arms)
    if (x.gesture && x.gLead && !paused) {
      V3 to = flat(sub(gestureSpot, root));
      float across = dot(to, right), side = across >= 0 ? 1.0f : -1.0f;
      if (std::abs(across) < 0.5f * len(to)) side = (x.right ? 1.0f : -1.0f) * (x.gKind == SaberGesture::Kind::WaveOver ? -1.0f : 1.0f);
      gBody = SaberGesture::BodyOf(x.gCue, side);
    }
  wantShift = add(wantShift, gBody.shift);
  if (Extra() && !paused) {
    wantShift = add(wantShift, mul(extra.e.shift, extra.e.weight));
    wantLean = add(wantLean, mul(extra.e.lean, extra.e.weight));
  }
  bool gaveUp = laneHands && Duel::HerFailed();
  if (!gaveUp) moves.gaveUpAt = -1;
  else {
    if (moves.gaveUpAt < 0) moves.gaveUpAt = song.time;
    float since = std::max(0.0f, song.time - moves.gaveUpAt), u = song.time;
    float slump = std::exp(-since / 1.8f) * std::clamp(since / 0.35f, 0.0f, 1.0f);
    float weightTo = 0.028f * std::sin(u * 0.75f) + 0.008f * std::sin(u * 1.9f + 1.3f);
    wantShift = mul(right, weightTo);
    wantLean = add(mul(fwd, 0.06f * slump + 0.012f), mul(right, -0.35f * weightTo));
    wantTurn = v3(4.0f * std::sin(u * 0.5f + 0.4f), 0.05f * slump + 0.006f * (0.5f + 0.5f * std::sin(u * 1.6f)), -2.5f * weightTo / 0.028f);
  }
  bool const solo = SoloShow::Performing() || laneHands;
  if (solo != moves.soloFeet) body.SetFeetTune(solo), moves.soloFeet = solo;
  if (V3 fm; solo && body.FeetMid(fm)) SoloFeet::ClampToFeet(wantShift, wantLean, sub(sub(fm, root), toU(moves.room.Hips())));
  if (!paused) {
    moves.duck.To(v3(duckTo, 0, 0), 8, dt);
    wantTurn.y += moves.duck.now.x;
    moves.shift.To(wantShift, SoloFeet::kShiftK, dt);
    if (solo) moves.soonShift = SoloFeet::SoonShift(moves.shift, wantShift);
    moves.lean.To(wantLean, 9, dt);
    moves.turn.To(wantTurn, 14, dt);
    if (on) {
      Q laneRot = InOwnLane() ? lane.rotation : Q(0, 0, 0, 1);
      V3 lf = rot(laneRot, v3(0, 0, 1)), lr = rot(laneRot, v3(1, 0, 0));
      float rootYaw = std::atan2(dot(fwd, lr), dot(fwd, lf)) * RAD;
      float room = len(flat(toU(moves.room.Hips()))), hips = len(flat(add(moves.shift.now, toU(moves.room.Hips()))));
      for (auto& x : arms)
        if (x.phase == Phase::Playing) {
          x.turnSum += moves.turn.now.x, x.rootYawSum += rootYaw, x.turnN++;
          x.total.roomMax = std::max(x.total.roomMax, room), x.total.hipsMax = std::max(x.total.hipsMax, hips);
        }
    }
    if (a && moves.freeWeight <= 0) moves.freeRight = !a->right, moves.freeHand.now = wantFree, moves.freeHand.vel = v3(0, 0, 0);
    bool balancing = holding == 1 && on && moves.freeRight == !a->right;
    if (balancing) moves.freeHand.To(wantFree, 9, dt);
    moves.freeWeight = std::clamp(moves.freeWeight + (balancing ? dt / 0.4f : -dt / 0.2f), 0.0f, 1.0f);
  }
  V3 sh = Shoulder(body, true, self), sh2 = Shoulder(body, false, self);
  V3 chest = mul(add(sh, sh2), 0.5f), head = body.HeadPivot() ? body.HeadPivot()->get_position() : chest;
  if (body.HeadPivot() && moves.turn.now.y < 0.06f && !paused) {
    float top = head.y - root.y + 0.12f;
    moves.top = moves.top <= 0 ? top : moves.top + (top - moves.top) * damp(0.5f, dt);
  }
  bool plays = false, careful = false;
  for (auto const& x : arms) {
    plays |= x.phase == Phase::Playing;
    careful |= x.phase != Phase::Playing && x.phase != Phase::Idle && x.phase != Phase::Failed;
  }
  plays |= laneHands;
  if (!plays && !paused) moves.stepNote = -1;
  plays = plays && !careful;
  V3 const aside = toU(moves.room.Now()), hipsAside = toU(moves.room.Hips());
  V3 const wants = add(add(moves.shift.now, moves.lean.now), aside);
  V3 moving = wants, was = moves.applied;
  if (!plays)
    for (V3 p : {sub(chest, was), sub(head, was)}) {
      V3 d = flat(sub(add(p, moving), playerHead));
      float l = len(d), own = len(flat(sub(p, playerHead)));
      if (l < kPlayerSpace && l < own) moving = add(moving, mul(l > 1e-3f ? norm(d) : norm(flat(sub(p, playerHead))), std::min(kPlayerSpace, own) - l));
    }
  V3 clipped = sub(moving, wants);
  if (float l = len(clipped); l > 1e-4f && !paused) {
    V3 away = mul(clipped, 1 / l);
    moves.shift.now = add(moves.shift.now, mul(away, std::min(l, 2.5f * dt)));
    for (auto* s : {&moves.shift, &moves.lean})
      if (float in = dot(s->vel, away); in < 0) s->vel = sub(s->vel, mul(away, in));
  }
  float mySide = root.x < 0 ? -1.0f : 1.0f;
  moves.clear = len(flat(was)) < 0.15f || mySide * (chest.x - playerHead.x) > kPlayerSpace;
  float wantDance = 0;
  int combo = song.combo;
  float energyNow = song.energy;
  if (laneHands && Duel::SideBySide()) {
    auto her = Duel::HerScore();
    combo = her.combo, energyNow = her.energy;
  }
  if (on && a->playing && song.bpm > 0 && !walking)
    wantDance = (0.2f + 0.8f * std::clamp((combo - 15) / 60.0f, 0.0f, 1.0f)) * (0.55f + 0.45f * std::clamp(energyNow, 0.0f, 1.0f)) *
                std::clamp((5.5f - Song::Density(song.time, song.time + 2)) / 3, 0.0f, 1.0f);
  if (gaveUp) wantDance = 0;
  if (!paused) moves.dance += (wantDance - moves.dance) * damp(wantDance < moves.dance ? 2.5f : 0.6f, dt);
  if (song.bpm > 115) moves.halfTime = true;
  else if (song.bpm < 105) moves.halfTime = false;
  float bar = song.beat / (moves.halfTime ? 2 : 1), hips = std::sin(PI * bar);
  float lift = (0.35f + 0.65f * moves.dance) * std::clamp(moves.dance / 0.3f, 0.0f, 1.0f);
  if (!paused) {
    float k = damp(20, dt);
    moves.sway += (kDanceSway * moves.dance * hips - moves.sway) * k;
    moves.bounce += (kDanceBounce * moves.dance * (0.5f + 0.5f * std::cos(2 * PI * bar)) - moves.bounce) * k;
    for (int i = 0; i < 2; i++) moves.heel[i] += (lift * std::max(0.0f, i == 0 ? hips : -hips) - moves.heel[i]) * k;
  }
  pose.sway = moves.sway, pose.bounce = moves.bounce;
  pose.heel[0] = moves.heel[0], pose.heel[1] = moves.heel[1];
  if (moves.dance > 0.12f && !walking && song.bpm > 0) {
    float half = 30 / song.bpm / std::max(0.5f, song.songSpeed), gone = song.beat * 2 - std::floor(song.beat * 2);
    pose.beatEvery = half, pose.beatIn = (1 - gone) * half;
  }
  if (moves.dance > 0.45f && moves.stepNote < 0 && len(moves.shift.vel) < 0.25f) {
    int step = ((int)std::floor(bar) % 6 + 6) % 6;
    if (step == 0) pose.out[1] = 0.09f + 0.05f * moves.dance;
    if (step == 3) pose.out[0] = 0.09f + 0.05f * moves.dance;
  }
  pose.weight = moves.weight * (1 - 0.75f * PauseK());
  pose.paused = PauseK() > 0.001f || Song::Current().paused;
  pose.roomShift = hipsAside, pose.roomLean = sub(aside, hipsAside);
  pose.shift = add(moves.shift.now, pose.roomShift), pose.lean = add(moves.lean.now, pose.roomLean);
  pose.hasSoon = solo, pose.soonShift = add(moves.soonShift, pose.roomShift);
  pose.leaving = !posed || gaveUp;
  pose.twist = moves.turn.now.x, pose.crouch = moves.turn.now.y, pose.hipRoll = moves.turn.now.z;
  if (Extra()) pose.bounce += extra.e.bounce * extra.e.weight, pose.crouch += extra.e.crouch * extra.e.weight;
  pose.lean = add(pose.lean, gBody.lean), pose.twist += gBody.twist, pose.crouch += gBody.crouch;
  moves.applied = mul(add(pose.shift, pose.lean), smoothstep(moves.weight));
  moves.aside = mul(aside, smoothstep(moves.weight));
  {
    float w = smoothstep(moves.weight);
    bodyNow.frame = frame, bodyNow.weight = w;
    bodyNow.shift = mul(pose.shift, w), bodyNow.lean = mul(pose.lean, w), bodyNow.twist = pose.twist;
    auto palm = [&](bool right, bool playing, SaberPlayer const& player) {
      auto& o = bodyNow.palm[right ? 1 : 0];
      o.playing = playing;
      if (!o.playing) return;
      SaberPose soon = player.PoseAt(song.time + BodyNow::kSoon * std::max(0.5f, song.songSpeed));
      o.soon = sub(soon.position, mul(rot(soon.rotation, v3(0, 0, 1)), kGripBack));
      o.reach = len(sub(o.soon, Shoulder(body, right, self)));
      o.noteIn = player.NextNoteIn(song.time);
    };
    if (laneHands) {
      bodyNow.palm[0].playing = bodyNow.palm[1].playing = false;
      for (int i = 0; i < holding; i++) palm(hands[i].right, hands[i].playing, *hands[i].player);
    } else {
      for (auto& x : arms) palm(x.right, x.phase == Phase::Playing && x.player.Active(), x.player);
    }
  }
  {
    body.ApplyPlayPose(pose, dt);
  }
  if (bow.t >= 0) {
    if (!paused) bow.t += dt;
    if (!ArmBusy() && bow.release < 0) bow.release = bow.t;
    float u = bow.t, k = u < 0.6f ? smoothstep(u / 0.6f) : u < 0.6f + bow.hold ? 1.0f : smoothstep(1 - (u - 0.6f - bow.hold) / 0.7f);
    if (bow.release >= 0) k = std::min(k, bow.k * smoothstep(1 - (u - bow.release) / 0.5f));
    else bow.k = k;
    if (u >= 0.6f + bow.hold + 0.7f || (bow.release >= 0 && u >= bow.release + 0.5f)) bow.t = -1;
    else body.ApplyFullBow(bow.degrees * k, 0);
  }
  if (moves.freeWeight > 0)
    body.ApplyReach(moves.freeRight, add(Shoulder(body, moves.freeRight, self), moves.freeHand.now), 0.85f * smoothstep(moves.freeWeight) * (1 - PauseK()));
}

void StepRoom(Body& body, UnityEngine::Transform* self, float dt) {
  if (dt <= 0) return;
  SP::MakeRoom::Look look;
  auto song = Song::Current();
  PlayHand hands[2];
  int n = PlayHands(hands);
  for (int k = 0; k < n; k++) {
    auto const& a = hands[k];
    if (!a.playing) continue;
    float speed = std::max(0.5f, song.songSpeed);
    for (int i = 0; i < SP::MakeRoom::kPoses; i++) {
      float in = SP::lerpf(SP::MakeRoom::kFrom, SP::MakeRoom::kTo, i / (SP::MakeRoom::kPoses - 1.0f));
      SaberPose p = a.player->PoseAt(song.time + in * speed);
      look.Add(SP::fromU(add(p.position, rot(p.rotation, v3(0, 0, -kGripBack)))), SP::fromU(rot(p.rotation, v3(0, 0, 1))), a.right);
    }
    look.reach = a.armLength > 0 ? a.armLength : 0.45f;
  }
  if (look.poses > 0) {
    V3 l = body.WithoutDance(Shoulder(body, false, self)), r = body.WithoutDance(Shoulder(body, true, self));
    look.shoulder[0] = SP::fromU(l), look.shoulder[1] = SP::fromU(r), look.middle = SP::fromU(mul(add(l, r), 0.5f));
    V3 across = flat(sub(r, l));
    look.halfWidth = len(across) * 0.5f;
    if (look.halfWidth < 0.03f) return;
    look.right = SP::fromU(norm(across)), look.fwd = SP::V{-look.right.z, 0, look.right.x};
    int first = 0;
    for (auto& a : arms) {
      if (n == 0 || !hands[0].own) break;
      if (a.phase != Phase::Playing || !a.player.Active()) continue;
      a.seen++;
      a.crossed += SP::MakeRoom::Inside(look, look.pose[first].palm, a.right, moves.room.Now()) > SP::MakeRoom::kSkin + 0.01f;
      first += SP::MakeRoom::kPoses;
    }
  }
  moves.room.Step(look, dt);
}

void StepReaching(int s, Arm& a, Body& body, float dt) {
  a.t += dt;
  V3 target;
  if (!SaberControl::PlayerHandPose(s, &target, nullptr)) {
    a.phase = Phase::Failed;
    return;
  }
  a.weight = std::min(1.0f, a.t / 0.45f);
  a.grip = 0;
  a.relaxTarget = a.relaxGoal = target;
  body.ApplyReach(a.right, target, smoothstep(a.weight));
  V3 palm;
  float d = body.HandPosition(a.right, palm) ? len(sub(palm, target)) : 1e9f;
  bool take = d < kTakeDistance || (a.t > kPullAfter && d < kPullDistance);
  if (take) {
    if (SaberControl::Take(s)) {
      a.giveBackAsked = false;
      return;
    }
    a.phase = Phase::Failed;
    a.relaxTarget = target;
  } else if (a.t > kReachGiveUp) {
    a.phase = Phase::Failed;
    a.relaxTarget = target;
  }
}

void KeepTrace(int s, Arm& a, float t, Body::GripInfo const& grip) {
  if (a.traceN > 0 && t < a.trace[(a.traceN - 1) % 160].t) a.traceN = 0;
  V3 p;
  Q q;
  if (!SaberControl::SaberPose(s, &p, &q)) return;
  a.trace[a.traceN++ % 160] = {t, p, rot(q, v3(0, 0, 1)), grip};
}

constexpr float kRealSpeed = 10.6f, kRealBefore = 44;

void LogNotes() {
  static std::vector<Song::CompanionNote> done;
  Song::TakeCompanionNotes(done);
  if (done.empty()) return;
  float njs = std::max(1.0f, NjsOf(Song::Current()));
  for (auto const& n : done) {
    if (!Valid(n.note.color)) continue;
    Arm& a = arms[n.note.color];
    if (!HasSaber(a.phase)) continue;
    int lane = std::clamp(n.note.lineIndex, 0, 3);
    a.laneAll[lane]++, a.laneHit[lane] += n.result == 0;
    V3 cut = Song::NoteCutPosition(n.note);
    int count = std::min(a.traceN, 160), first = a.traceN - count, best = -1;
    auto at = [&](int i) -> Arm::Trace const& { return a.trace[i % 160]; };
    float near = 1e9f, along = 0;
    for (int i = first; i < a.traceN; i++) {
      if (std::abs(at(i).t - n.note.time) > 0.35f) continue;
      V3 c = add(cut, v3(0, 0, njs * (n.note.time - at(i).t)));
      float u = std::clamp(dot(sub(c, at(i).base), at(i).dir), 0.0f, 1.0f), d = len(sub(c, add(at(i).base, mul(at(i).dir, u))));
      if (d < near) near = d, best = i, along = u;
    }
    if (best < 0) continue;
    float before = 0, speed = 0;
    for (int i = best; i >= first && at(best).t - at(i).t < 0.4f; i--)
      before = std::max(before, std::acos(std::clamp(dot(at(i).dir, at(best).dir), -1.0f, 1.0f)) * RAD);
    if (int i = std::max(first, best - 2), j = std::min(a.traceN - 1, best + 2); at(j).t > at(i).t)
      speed = len(sub(add(at(j).base, at(j).dir), add(at(i).base, at(i).dir))) / (at(j).t - at(i).t);
    if (n.result == 0) {
      if (n.saberSpeed >= kRealSpeed && before >= kRealBefore) a.swings++;
      float over = 0, alone = 0;
      for (int i = first; i < a.traceN; i++)
        if (std::abs(at(i).t - at(best).t) < 0.15f) over = std::max(over, at(i).grip.over), alone = std::max(alone, at(i).grip.before);
      a.wristPerCut += fmt::format(" {}:{:.0f}/{:.0f}", n.note.cutDirection, over, alone);
      a.total.goodCuts++, a.total.wrist40 += over > 40;
      continue;
    }
    SaberNotePlan const* plan = nullptr;
    for (auto const& p : a.player.Notes())
      if (std::abs(p.noteTime - n.note.time) < 2e-3f && p.lineIndex == n.note.lineIndex && p.lineLayer == n.note.lineLayer) plan = &p;
    V3 off = sub(n.position, add(cut, v3(0, 0, njs * (n.note.time - n.at))));
    char const* why = !plan ? "never planned"
                      : plan->outcome == SaberNoteOutcome::Unreachable ? "out of reach"
                      : plan->outcome == SaberNoteOutcome::TooClose ? "too little time"
                      : n.result == 2 && std::abs(off.x) + std::abs(off.y) > 0.25f ? "note position differed"
                      : near > 0.35f && std::abs(at(best).t - plan->cutTime) > 0.06f ? "wrong time"
                      : near > 0.35f ? "path beside the note"
                      : n.result == 1 && !n.speedOk ? "too slow"
                      : n.result == 1 ? "wrong angle" : "touched, not counted";
  }
}

void LogPlay(int s, Arm& a, V3 shoulder, UnityEngine::Transform* self) {
  float now = Song::Current().time;
  int planned = 0, cut = 0, skipped = 0, unreachable = 0;
  float worstReach = 0;
  for (auto const& n : a.player.Notes()) {
    if (n.noteTime <= a.diagFrom || n.noteTime > now) continue;
    planned++;
    switch (n.outcome) {
      case SaberNoteOutcome::Cut:
      case SaberNoteOutcome::Grouped: cut++; break;
      case SaberNoteOutcome::TooClose: skipped++; break;
      case SaberNoteOutcome::Unreachable:
        unreachable++;
        worstReach = std::max(worstReach, n.reach);
        break;
    }
  }
  auto g = Song::CompanionStats(s);
  int good = g.good - a.diagStats.good, bad = g.bad - a.diagStats.bad, missed = g.missed - a.diagStats.missed;
  auto& T = a.total;
  T.planned += planned, T.cut += cut, T.close += skipped, T.unreachable += unreachable;
  T.good += good, T.bad += bad, T.missed += missed, T.swings += a.swings, T.worstReach = std::max(T.worstReach, worstReach);
  T.wristOver = std::max(T.wristOver, a.wristOver), T.wristBefore = std::max(T.wristBefore, a.wristBefore);
  T.gripGap = std::max(T.gripGap, a.gripGap), T.crossed += a.crossed, T.seen += a.seen;
  T.turnSum += a.turnSum, T.rootYawSum += a.rootYawSum, T.turnN += a.turnN;
  if (logNotes && self && (planned > 0 || good + bad + missed > 0)) {
    V3 root = self->get_position();
  }
  if (logNotes && !a.wristPerCut.empty()) ((void)0);
  a.wristPerCut.clear();
  a.crossed = a.seen = a.turnN = 0;
  a.turnSum = a.rootYawSum = 0;
  a.diagFrom = now;
  a.diagStats = g;
  a.swings = 0;
  a.wristOver = a.wristBefore = a.gripGap = 0;
  for (int i = 0; i < 4; i++) a.laneHit[i] = a.laneAll[i] = 0;
}

void LogTotal(int s, Arm& a) {
  if (a.total.from < 0) return;
  float now = Song::Current().time;
  if (now >= a.diagFrom) LogPlay(s, a, v3(0, 0, 0), nullptr);
  else now = a.diagFrom;
  auto const& T = a.total;
  if (T.planned > 0 || T.good + T.bad + T.missed > 0)
    ((void)0);
  a.tricks.ResetCounts();
  a.total.from = -1;
}

struct GestureAsk {
  bool pending = false;
  int kind = 0;
  V3 spot{0, 0, 0};
  float seconds = 0;
} gestureAsk;
void StartGesture(Body& body, UnityEngine::Transform* self) {
  gestureAsk.pending = false;
  using SaberGesture::Kind;
  Kind asked = gestureAsk.kind == 1 ? Kind::Shoo : gestureAsk.kind == 2 ? Kind::WaveOver : Kind::Point;
  float room = gestureAsk.seconds;
  V3 spot = gestureAsk.spot, fwd = SaberGesture::Forward(rot(self->get_rotation(), v3(0, 0, 1)), v3(0, 0, 1), self->get_position(), spot);
  uint32_t seed = (uint32_t)Rng::RangeInt(1, 1 << 20);
  int nearArm = -1, farArm = -1;
  float best = 1e9f;
  for (int s : {0, 1})
    if (arms[s].phase == Phase::Playing) {
      float d = len(flat(sub(Shoulder(body, arms[s].right, self), spot)));
      if (d < best) farArm = nearArm, nearArm = s, best = d;
      else farArm = s;
    }
  char const* why = nullptr;
  if (nearArm < 0) why = "no saber held";
  else if (arms[0].tricks.Doing() != SaberTricks::Kind::None || arms[1].tricks.Doing() != SaberTricks::Kind::None) why = "a saber trick is under way";
  if (why) return void(((void)0));
  struct Plan { int s; Kind k; };
  Kind order[3] = {asked, asked == Kind::Point ? Kind::Shoo : Kind::Point, asked == Kind::WaveOver ? Kind::Shoo : Kind::WaveOver};
  if (Rng::Chance(0.5f)) std::swap(order[1], order[2]);
  std::string tried;
  for (Kind kind : order) {
    float dur = SaberGesture::Length(kind, room, seed);
    Plan plan[2] = {{-1, kind}, {-1, kind}};
    why = nullptr;
    if (kind == Kind::WaveOver && farArm < 0) why = "the wave needs both sabers";
    else if (kind == Kind::WaveOver) plan[0] = {farArm, Kind::WaveOver}, plan[1] = {nearArm, Kind::Lowered};
    else plan[0] = {nearArm, kind};
    for (auto const& p : plan) {
      if (why || p.s < 0) continue;
      Arm& a = arms[p.s];
      float next = a.player.NextNoteIn(Song::Current().time) / std::max(0.5f, Song::Current().songSpeed);
      V3 planDir = rot(a.last.rotation, v3(0, 0, 1));
      if (next < dur + 0.2f) why = "next note too early";
      else if (!SaberGesture::Fits(p.k, room, seed, Shoulder(body, a.right, self), spot, fwd, moves.playerHead, SaberControl::BladeLength(p.s), a.last.position, planDir))
        why = room < SaberGesture::kLeast || dur > room ? "intro too short" : "blade too close to player head";
    }
    if (why) {
      tried += fmt::format("{}{}: {}", tried.empty() ? "" : "; ", SaberGesture::Name(kind), why);
      continue;
    }
    gestureSpot = spot, gestureFwd = fwd;
    for (auto const& p : plan)
      if (p.s >= 0) {
        Arm& a = arms[p.s];
        a.gesture = true, a.gKind = p.k, a.gT = 0, a.gKeys = SaberGesture::Keys(p.k, room, seed), a.gDur = a.gKeys.back().t;
        a.gLead = &p == &plan[0], a.gCue = {}, a.gFade = -1;
      }
    return;
  }
}
void Gesture(int s, Arm& a, Body& body, UnityEngine::Transform* self, float songTime, float dt, SaberPose& pose) {
  if (a.phase != Phase::Playing || a.player.Busy(songTime) || PauseK() > 0) return void(a.gesture = false);
  a.gT += dt;
  if (a.gT >= a.gDur) return void(a.gesture = false);
  auto g = SaberGesture::At(a.gKeys, a.gT, Shoulder(body, a.right, self), gestureSpot, gestureFwd);
  if (a.gFade >= 0) {
    float k = 1 - std::clamp((a.gT - a.gFade) / SaberGesture::kOut, 0.0f, 1.0f);
    g.weight *= k * k * (3 - 2 * k);
    if (k <= 0) return void(a.gesture = false);
  }
  a.gCue = g;
  V3 grip, dir;
  SaberGesture::Blend(g, pose.position, rot(pose.rotation, v3(0, 0, 1)), grip, dir);
  float blade = SaberControl::BladeLength(s);
  if (a.gFade < 0 && SaberGesture::FromBlade(moves.playerHead, grip, dir, blade) < SaberGesture::kFromHead) {
    for (auto& x : arms)
      if (x.gesture && x.gFade < 0) x.gFade = x.gT;
  }
  pose.position = grip;
  pose.rotation = slerp(pose.rotation, look(dir), g.weight);
  float floor = self->get_position().y + 0.05f;
  if (V3 d = rot(pose.rotation, v3(0, 0, 1)); grip.y + d.y * blade < floor) {
    V3 h = flat(d);
    h = len(h) > 1e-3f ? norm(h) : flat(rot(self->get_rotation(), v3(0, 0, 1)));
    float vy = std::clamp((floor - grip.y) / blade, -1.0f, 1.0f);
    pose.rotation = look(add(mul(h, std::sqrt(1 - vy * vy)), v3(0, vy, 0)));
  }
}

float trickMischief = 0.4f, trickEnergy = 0.6f;
TrickMode trickMode = TrickMode::Auto;
SaberPose Trick(int s, Arm& a, Body& body, float t, float dt, SaberPose planned) {
  if (trickMode == TrickMode::Off) return planned;
  auto const& tot = a.total;
  float conf = (tot.good + 4 * 0.85f) / float(tot.good + tot.bad + tot.missed + 4);
  int coming = 0;
  for (auto const& n : a.player.Notes()) coming += n.noteTime > t && n.noteTime < t + 2.5f;
  trickPace.slow = trickSong * (1.25f - 0.35f * std::clamp(trickMischief, 0.0f, 1.0f) - 0.15f * std::clamp(trickEnergy, 0.0f, 1.0f)) *
                   std::clamp(1 + (0.75f - conf) / 0.15f, 1.0f, 2.0f) *
                   (SoloShow::Performing() ? 1.0f : 0.7f);
  SaberTricks::Env env = TrickEnv(a.player, s, t, {}, SaberControl::State(1 - s) != SaberControl::Owner::Companion);
  trickPace.follow = YourTricksPerMinute();
  env.pace = &trickPace, env.style = a.trickStyle;
  env.force = trickMode == TrickMode::On;
  env.blade = SaberControl::BladeLength(s);
  env.gripBack = kGripBack;
  if (Arm& o = arms[1 - s]; o.phase == Phase::Playing)
    env.other = [&o, blade = env.blade](float x) {
      SaberPose p = o.player.PoseAt(x);
      SaberTricks::Pose plan{p.position, p.rotation};
      return std::pair{plan, o.tricks.At(x, plan, blade, kGripBack)};
    };
  bool solo = SoloShow::Performing();
  env.hasBody = true, env.herRoot = moves.root;
  if (V3 hips; body.HipsPosition(hips)) env.herRoot.x = hips.x, env.herRoot.z = hips.z;
  if (body.HeadPivot()) env.herHead = body.HeadPivot()->get_position();
  env.ignoreYou = true;
  auto kind = a.tricks.Doing();
  if (std::abs(t - a.joinAt) > 0.05f) a.joinSpin = 0;
  if (a.joinSpin != 0 && dt > 0 && a.tricks.Join(t, {planned.position, planned.rotation}, env, a.joinSpin))
    ((void)0);
  a.joinSpin = 0;
  SaberTricks::Pose got = a.tricks.Apply(t, dt, {planned.position, planned.rotation}, env);
  if (a.byEyes.Step(a.tricks.Doing() != SaberTricks::Kind::None, t, got, moves.playerHead, env.blade))
    ((void)0);
  if (kind == SaberTricks::Kind::None && a.tricks.Doing() == SaberTricks::Kind::Spin && Rng::Chance(env.force ? 1.0f : 0.9f))
    if (Arm& o = arms[1 - s]; o.phase == Phase::Playing && o.tricks.Doing() == SaberTricks::Kind::None) o.joinSpin = a.tricks.SpinWay(), o.joinAt = t;
  if (a.tricks.Doing() != kind && a.tricks.Doing() != SaberTricks::Kind::None)
    ((void)0);
  if (trickPace.askedTook >= 0) ((void)0), trickPace.askedTook = -1;
  if (trickPace.Dropped(t)) ((void)0);
  return {got.position, got.rotation};
}

Body::GripInfo HoldSaber(Arm& a, Body& body, float dt) {
  Body::GripInfo info;
  V3 handle = Handle(a);
  a.grip = std::min(1.0f, a.grip + dt / kGripEase);
  float const paused = PauseK();
  float w = smoothstep(a.weight) * (1 - paused);
  if (a.grip < 1 || w < 1) body.ApplyReach(a.right, handle, w);
  body.GripSaber(a.right, handle, a.last.rotation, w * smoothstep(a.grip), &info);
  if (paused > 0) {
    V3 palm;
    float k = body.Root() && body.PalmPosition(a.right, palm) ? smoothstep(std::min(1.0f, 4 * paused)) : 0;
    if (k <= 0) return SaberControl::SetPose((int)(&a - arms), a.last.position, a.last.rotation), info;
    V3 dir = norm(rot(body.Root()->get_rotation(), v3(a.right ? 0.15f : -0.15f, -0.62f, pausePose.tilt + 0.15f)));
    Q hang = slerp(a.last.rotation, look(dir), k);
    SaberControl::SetPose((int)(&a - arms), lerp(a.last.position, add(palm, rot(hang, v3(0, 0, kGripBack))), k), hang);
  }
  return info;
}

void SendBack(int s, Arm& a) {
  SaberControl::Release(s);
  a.thrown = true;
  ToIdle(a, Handle(a));
}

struct Toss {
  V3 toPlayer, palm, pos;
  Q up;
  V3 v, spin;
  float flight = 0, dist = 0;
};
Toss PlanToss(int s, V3 shoulder) {
  Toss o;
  V3 playerHand;
  if (!SaberControl::PlayerHandPose(s, &playerHand, nullptr)) playerHand = v3(0, 1.1f, 0);
  o.toPlayer = norm(flat(sub(playerHand, shoulder)));
  o.palm = add(add(shoulder, v3(0, 0.28f, 0)), mul(o.toPlayer, 0.18f));
  o.up = Q::LookRotation(v3(0, 1, 0), o.toPlayer);
  o.pos = add(o.palm, rot(o.up, v3(0, 0, kGripBack)));
  V3 target = add(playerHand, v3(0, 0.05f, 0));
  o.dist = len(sub(target, o.pos));
  o.flight = std::clamp(0.45f + 0.12f * o.dist, 0.45f, 0.8f);
  o.v = SaberControl::BallisticVelocity(o.pos, target, o.flight);
  o.spin = mul(norm(v3(o.toPlayer.z, 0, -o.toPlayer.x)), 2 * PI / o.flight);
  return o;
}

bool ClearOfHead(Toss const& o, SaberPose const& from, int flips = 1) {
  auto off = [](V3 base, V3 blade) {
    float along = std::clamp(dot(sub(moves.playerHead, base), blade), 0.0f, 1.0f);
    return len(sub(moves.playerHead, add(base, mul(blade, along))));
  };
  constexpr int kSteps = 12;
  for (int i = 0; i <= kSteps; i++) {
    float k = static_cast<float>(i) / kSteps, t = k * o.flight, turn = 2 * PI * k * flips;
    if (off(lerp(from.position, o.pos, k), rot(slerp(from.rotation, o.up, k), v3(0, 0, 1))) < kBladeToHead) return false;
    if (flips < 0) continue;
    V3 base = add(add(o.pos, mul(o.v, t)), v3(0, -0.5f * 9.81f * t * t, 0));
    if (off(base, add(v3(0, std::cos(turn), 0), mul(o.toPlayer, std::sin(turn)))) < kBladeToHead) return false;
  }
  return true;
}

Toss Lobbed(Toss o, V3 from) {
  V3 target = add(o.pos, mul(o.v, o.flight));
  target.y -= 0.5f * 9.81f * o.flight * o.flight;
  o.flight = std::clamp(o.flight * 1.3f, 0.6f, 0.95f);
  o.pos = from;
  o.v = SaberControl::BallisticVelocity(from, target, o.flight);
  o.spin = v3(0, 0, 0);
  return o;
}

bool YoursFor(int s, V3& at) {
  int hand = SaberControl::HeldInHand(s);
  if (hand < 0) return false;
  PlayerHands::Update();
  auto k = PlayerHands::Get(hand);
  if (k) at = k->get_position();
  return k;
}
SaberPose HeldOut(int s, V3 shoulder, V3 palm, float t, bool* clear = nullptr) {
  V3 toYou = norm(flat(sub(moves.playerHead, shoulder))), at = add(palm, v3(0, 0.012f * std::sin(t * 2.3f), 0));
  SaberPose p{at, Q(0, 0, 0, 1)};
  float front = dot(sub(palm, shoulder), toYou), most = std::clamp((front - 0.06f) / 0.4f, 0.1f, 0.7f), off = 0;
  for (float lean = std::min(0.25f, most); lean <= most; lean += 0.02f) {
    V3 blade = norm(add(v3(0, 1, 0), mul(toYou, -lean)));
    p.rotation = Q::LookRotation(blade, toYou);
    p.position = add(at, rot(p.rotation, v3(0, 0, kGripBack)));
    float along = std::clamp(dot(sub(moves.playerHead, p.position), blade), 0.0f, SaberControl::BladeLength(s));
    off = len(sub(moves.playerHead, add(p.position, mul(blade, along))));
    if (off >= HoldOut::kClear) break;
  }
  if (clear) *clear = off >= HoldOut::kClear - 0.01f && front > 0.14f;
  return p;
}

int PickStyle(int s, Arm const& a, Toss const& toss, V3 shoulder) {
  auto song = Song::Current();
  float calm = Song::TimeToNextNote(song.time) / std::max(0.5f, song.songSpeed);
  V3 yours;
  auto spot = HoldOut::Place(shoulder, moves.playerHead, YoursFor(s, yours) ? &yours : nullptr, kHoldOutReach);
  bool clear = false;
  HeldOut(s, shoulder, spot.at, 0, &clear);
  float w[kStyles] = {1.0f, 0.9f, 0.0f};
  bool reach = spot.ok && clear && len(sub(spot.at, moves.playerHead)) < kHoldYouWithin;
  if (a.byHand && reach && SaberControl::HeldInHand(s) >= 0) {
    return lastStyle = Hold;
  }
  if (a.mayHold && reach && SaberControl::HeldInHand(s) >= 0 && (a.nicely || calm > kHoldCalm)) w[Hold] = a.nicely ? 1.1f : 0.6f;
  if (!ClearOfHead(toss, a.last, 1)) w[Flip] = 0;
  float sum = 0;
  for (int i = 0; i < kStyles; i++)
    if (i != lastStyle) sum += w[i];
  int got = Flip;
  if (sum > 0)
    for (float r = Rng::Range(0.0f, sum); got < kStyles; got++)
      if (got != lastStyle && (r -= w[got]) <= 0 && w[got] > 0) break;
  if (got >= kStyles) got = w[Lob] > 0 && lastStyle != Lob ? Lob : Flip;
  lastStyle = got;
  return got;
}

bool YouTakeIt(int s, Arm& a) {
  int hand = SaberControl::HeldInHand(s);
  if (hand < 0) return false;
  PlayerHands::Update();
  auto k = PlayerHands::Get(hand);
  bool grip = PlayerInput::Grip(hand);
  bool pressed = grip && !a.gripWas;
  a.gripWas = grip;
  if (!pressed || !k) return false;
  V3 at = k->get_position(), base = a.last.position, tip = add(base, rot(a.last.rotation, v3(0, 0, SaberControl::BladeLength(s))));
  V3 ab = sub(tip, base);
  float along = std::clamp(dot(sub(at, base), ab) / std::max(1e-4f, dot(ab, ab)), 0.0f, 1.0f);
  return len(sub(at, add(base, mul(ab, along)))) < kHoldGrab;
}

bool StepHoldOut(int s, Arm& a, Body& body, V3 shoulder, Toss const& toss, float dt) {
  a.holdT += dt;
  V3 yours;
  bool room = a.out.Step(shoulder, moves.playerHead, YoursFor(s, yours) ? &yours : nullptr, kHoldOutReach, dt);
  SaberPose held = HeldOut(s, shoulder, a.out.at, a.holdT);
  float k = smoothstep(std::min(1.0f, a.holdT / 0.45f));
  SetSaber(s, a, lerp(toss.pos, held.position, k), slerp(toss.up, held.rotation, k));
  HoldSaber(a, body, dt);
  if (dt <= 0) return true;
  if (k >= 0.6f && YouTakeIt(s, a)) {
    int hand = SaberControl::HeldInHand(s);
    SaberControl::Release(s, true);
    HandHaptics::Tap(hand, true);
    a.thrown = true;
    ToIdle(a, Handle(a));
    a.relaxGoal = add(held.position, v3(0, -0.25f, 0));
    a.weight = 1;
    return true;
  }
  if (!room) {
    a.style = Lob;
    if (a.nicely) return false;
    SendBack(s, a);
    return true;
  }
  auto song = Song::Current();
  float calm = Song::TimeToNextNote(song.time) / std::max(0.5f, song.songSpeed);
  float longest = a.byHand ? a.patience : a.nicely ? kHoldLongestNicely : std::min(kHoldLongest, calm - kMinCalmToThrow - 1.0f);
  if (a.holdT < longest) return true;
  a.style = Lob;
  return false;
}

void StepPresent(int s, Arm& a, Body& body, UnityEngine::Transform* self, V3 shoulder, float dt) {
  Q facing = self->get_rotation();
  if (a.present <= 0)
    a.presentFrom = {rot(inv(facing), sub(a.last.position, shoulder)), qmul(inv(facing), a.last.rotation)};
  a.present = std::min(1.0f, a.present + dt / kPresentTime);
  V3 toPlayer = norm(flat(sub(moves.playerHead, shoulder)));
  Q held = Q::LookRotation(norm(add(v3(0, 1, 0), mul(toPlayer, -0.3f))), toPlayer);
  V3 palm = add(add(shoulder, v3(0, -0.2f, 0)), rot(facing, v3(0, 0, 0.24f)));
  V3 pos = add(palm, rot(held, v3(0, 0, kGripBack)));
  float k = smoothstep(a.present);
  SetSaber(s, a, lerp(add(shoulder, rot(facing, a.presentFrom.position)), pos, k), slerp(qmul(facing, a.presentFrom.rotation), held, k));
  HoldSaber(a, body, dt);
  if (!a.giveBackAsked || a.present < (a.beat < 0.1f ? 0.5f : 1) || dt <= 0) return;
  a.phase = Phase::Raising;
  a.t = 0;
  a.raiseFrom = a.last;
}

void RunWithIt(Arm& a, Body& body, UnityEngine::Transform* self, float songTime, float dt, SaberPose& pose) {
  V3 fist;
  float run = 0, want = 0;
  Q facing = self ? self->get_rotation() : Q(0, 0, 0, 1);
  float out = a.right ? 1.0f : -1.0f;
  V3 blade = norm(rot(facing, v3(0.25f * out, 0.85f, 0.45f))), back = rot(facing, v3(0, 0, -1));
  if (self && a.absorbT < 0 && body.RunFist(a.right, fist, run) && run > 0 && !a.player.Busy(songTime)) {
    static std::vector<Song::NoteInfo> bombs;
    bombs.clear();
    Song::BombsBetween(songTime, songTime + 1.2f, bombs);
    float along = std::clamp(dot(sub(moves.playerHead, fist), blade), 0.0f, 1.0f);
    bool head = len(sub(moves.playerHead, add(fist, mul(blade, along)))) < kBladeToHead + 0.1f;
    if (bombs.empty() && !head) want = run * smoothstep(std::clamp((a.player.NextNoteIn(songTime) - 0.7f) / 0.5f, 0.0f, 1.0f));
  }
  a.runK = want < a.runK ? want : std::min(want, a.runK + std::max(dt, 0.0f) / 0.3f);
  if (a.runK <= 0) return;
  Q carry = Q::LookRotation(blade, back);
  pose.position = lerp(pose.position, add(fist, mul(blade, kGripBack)), a.runK);
  pose.rotation = slerp(pose.rotation, carry, a.runK);
}

void StepHeld(int s, Arm& a, Body& body, UnityEngine::Transform* self, float dt) {
  a.t += dt;
  auto now = Song::Current();
  float songTime = now.time + dt * std::max(0.5f, now.songSpeed);
  V3 shoulder = body.WithoutDance(Shoulder(body, a.right, self));
  a.weight = std::min(1.0f, a.weight + dt / 0.25f);
  if (a.phase == Phase::Resting && a.nicely && (a.present > 0 || !a.player.Busy(songTime) || a.t > 0.5f) &&
      (a.present > 0 || a.tricks.Doing() == SaberTricks::Kind::None))
    return StepPresent(s, a, body, self, shoulder, dt);
  if (a.phase == Phase::Playing || a.phase == Phase::Resting) {
    if (dt > 0) a.walking = PlaysWalking();
    V3 ahead = a.walking ? v3(0, 0, kMeetAhead) : rot(self->get_rotation(), v3(0, 0, kMeetAhead));
    a.player.SetMeetPoint(add(self->get_position(), ahead));
    a.player.SetWalk(a.walking ? walk.left : v3(0, 0, 0), walk.speed / std::max(0.5f, now.songSpeed));
    a.player.SetBodyMiddle(mul(add(shoulder, body.WithoutDance(Shoulder(body, !a.right, self))), 0.5f));
    a.player.Plan(songTime, shoulder, self->get_rotation());
    SaberPose pose = a.player.SaberAt(songTime);
    if (a.absorbT >= 0) {
      a.absorbT += dt;
      float x = a.absorbT / a.absorbTau;
      pose.position = add(pose.position, mul(a.absorb, x * std::exp(1 - x)));
      if (a.fumble && a.absorbT < 0.5f) {
        float u = a.absorbT / 0.5f;
        pose.position = add(pose.position, v3(0, 0.17f * std::sin(PI * u), 0));
        pose.rotation = qmul(pose.rotation, euler(55 * std::sin(2 * PI * u), 0, 0));
      }
      if (a.absorbT > std::max(0.6f, 6 * a.absorbTau)) a.absorbT = -1;
    }
    RunWithIt(a, body, self, songTime, dt, pose);
    if (a.gesture) Gesture(s, a, body, self, songTime, dt, pose);
    bool tricking = a.absorbT < 0 && (a.phase == Phase::Playing || a.tricks.Doing() != SaberTricks::Kind::None);
    bool gesturing = arms[0].gesture || arms[1].gesture;
    SaberPose shown = tricking ? Trick(s, a, body, songTime, PauseK() > 0 || PlayPaused() || a.phase != Phase::Playing || gesturing ? 0 : dt, pose) : pose;
    SetSaber(s, a, shown.position, shown.rotation);
    a.shown = shown;
    a.last = pose;
    Body::GripInfo grip = HoldSaber(a, body, dt);
    if (logGrip >= 0 && a.grip >= 1 && dt > 0) {
      if (logGrip == 0) logGrip = std::max(1e-3f, songTime);
      if (songTime > logGrip + kGripTrace || songTime < logGrip - 1) {
        logGrip = -1;
      } else {
        V3 h = Handle(a), b = rot(a.last.rotation, v3(0, 0, 1)), sh = Shoulder(body, a.right, self);
        Q r = self->get_rotation();
      }
    }
    if (a.grip >= 1)
      a.wristOver = std::max(a.wristOver, grip.over), a.wristBefore = std::max(a.wristBefore, grip.before), a.gripGap = std::max(a.gripGap, grip.gap);
    if (dt > 0) KeepTrace(s, a, songTime, grip);
    if (now.time - a.diagFrom >= kDiagEvery) LogPlay(s, a, shoulder, self);
    if (a.nicely) return;
    if (a.phase == Phase::Resting && a.t > kNoThanks && dt > 0 && !a.player.Busy(songTime) &&
        Song::TimeToNextNote(now.time) / std::max(0.5f, now.songSpeed) < kRaiseTime + 0.35f + kMinCalmToThrow) {
      SendBack(s, a);
      return;
    }
    if (a.phase == Phase::Resting && a.t > kRestTimeout && !moves.clear && dt > 0) {
      SendBack(s, a);
      return;
    }
    if (a.phase == Phase::Resting && moves.clear && (a.player.AtRest(songTime) || a.t > kRestTimeout) &&
        a.tricks.Doing() == SaberTricks::Kind::None) {
      if (dt > 0 && !ClearOfHead(PlanToss(s, shoulder), a.last)) {
        SendBack(s, a);
        return;
      }
      a.phase = Phase::Raising;
      a.t = 0;
      a.raiseFrom = a.last;
      a.beat = Rng::Range(0.35f, 0.75f);
    }
    return;
  }
  Toss const toss = PlanToss(s, shoulder);
  if (dt > 0 && !a.byHand && !(a.style == Hold && a.holdT > 0) && !ClearOfHead(toss, a.last, a.nicely ? -1 : 1)) {
    SendBack(s, a);
    return;
  }
  float const raise = a.nicely ? kNiceRaiseTime : kRaiseTime;
  if (a.style == Hold && a.holdT > 0) {
    if (StepHoldOut(s, a, body, shoulder, toss, dt)) return;
  } else {
    float k = smoothstep(std::min(1.0f, a.t / raise));
    SetSaber(s, a, lerp(a.raiseFrom.position, toss.pos, k), slerp(a.raiseFrom.rotation, toss.up, k));
    HoldSaber(a, body, dt);
    if (a.t < raise + a.beat) return;
  }
  if (a.style < 0) a.style = PickStyle(s, a, toss, shoulder);
  if (a.style == Hold) {
    if (a.holdT <= 0) {
      a.holdT = 1e-4f, a.out = {};
    }
    if (StepHoldOut(s, a, body, shoulder, toss, dt)) return;
  }
  bool lob = a.style == Lob;
  Toss const lobbed = lob ? Lobbed(toss, a.holdT > 0 ? a.last.position : toss.pos) : toss;

  if (a.nicely) {
    bool flip = !lob && ClearOfHead(toss, a.last, 1), upright = !flip && ClearOfHead(lobbed, a.last, 0);
    if (!flip && !upright) SaberControl::Release(s);
    else if (SaberControl::Throw(s, a.last.position, flip ? toss.v : lobbed.v, flip ? toss.spin : v3(0, 0, 0))) a.homeIn = 0.92f * (flip ? toss.flight : lobbed.flight);
    a.thrown = true;
    ToIdle(a, Handle(a));
    a.relaxGoal = add(add(toss.palm, mul(toss.toPlayer, 0.3f)), v3(0, -0.1f, 0));
    a.weight = 1;
    return;
  }

  if (Song::TimeToNextNote(now.time) / std::max(0.5f, now.songSpeed) < kMinCalmToThrow) {
    SendBack(s, a);
    return;
  }

  if (lob && !ClearOfHead(lobbed, a.last, 0)) lob = false;
  if (SaberControl::Throw(s, a.last.position, lob ? lobbed.v : toss.v, lob ? v3(0, 0, 0) : toss.spin)) {
    a.thrown = true;
  }
  ToIdle(a, Handle(a));
  a.relaxGoal = add(add(toss.palm, mul(toss.toPlayer, 0.3f)), v3(0, -0.1f, 0));
  a.weight = 1;
}
}

const char* ToString(Phase p) {
  switch (p) {
    case Phase::Idle: return "idle";
    case Phase::Reaching: return "reaching";
    case Phase::Playing: return "playing";
    case Phase::Resting: return "resting";
    case Phase::Raising: return "raising";
    case Phase::Failed: return "failed";
    case Phase::Adopting: return "adopting";
  }
  return "?";
}

void Reach(int saber, bool rightArm) {
  if (!Valid(saber)) return;
  Arm& a = arms[saber];
  if (a.player.Active()) a.player.End();
  a.phase = Phase::Reaching;
  a.right = rightArm;
  a.t = 0;
  a.absorbT = -1, a.fumble = false;
  a.weight = a.grip = 0;
  a.switched = false;
  a.thrown = false;
  a.giveBackAsked = false;
  a.nicely = false;
  a.homeIn = 0;
  a.style = -1, a.holdT = 0, a.mayHold = true, a.gripWas = true;
  a.byHand = false, a.patience = 0, a.inHand = false;
  a.armLength = 0;
}

void Absorb(int saber, V3 velocity, bool fumble) {
  if (!Valid(saber)) return;
  Arm& a = arms[saber];
  float speed = len(velocity);
  a.absorb = speed > 0.1f ? mul(norm(velocity), std::clamp(0.012f * speed, 0.02f, 0.11f) * Rng::Range(0.8f, 1.2f)) : v3(0, 0, 0);
  a.absorbT = 0, a.absorbTau = Rng::Range(0.06f, 0.1f), a.fumble = fumble;
}

void Adopt(int saber, bool rightArm) {
  if (!Valid(saber)) return;
  Reach(saber, rightArm);
  arms[saber].phase = Phase::Adopting;
}

void AdoptInHand(int saber, bool rightArm) {
  if (!Valid(saber)) return;
  Adopt(saber, rightArm);
  arms[saber].inHand = true;
}

void HandBack(int saber, float patience) {
  if (!Valid(saber)) return;
  GiveBack(saber);
  arms[saber].byHand = true, arms[saber].patience = std::max(1.0f, patience);
}

bool SwitchHand(int saber) {
  if (!Valid(saber)) return false;
  Arm& a = arms[saber];
  if (a.phase != Phase::Playing && a.phase != Phase::Adopting) return false;
  if (a.tricks.Doing() != SaberTricks::Kind::None) return false;
  Arm const& o = arms[1 - saber];
  bool otherBusy = o.phase == Phase::Reaching || o.phase == Phase::Adopting || HasSaber(o.phase);
  if (otherBusy && o.right == !a.right) return false;
  bool asked = a.giveBackAsked;
  float arm = a.armLength;
  letting = {a.right, std::max(a.weight, 0.5f), Handle(a), a.last.rotation, a.grip};
  Adopt(saber, !a.right);
  arms[saber].giveBackAsked = asked;
  arms[saber].switched = true;
  arms[saber].armLength = arm;
  return true;
}

bool RightArm(int saber) { return Valid(saber) && arms[saber].right; }

Phase State(int saber) { return Valid(saber) ? arms[saber].phase : Phase::Idle; }

float Dancing() {
  for (auto const& a : arms)
    if (a.phase == Phase::Playing) return moves.dance;
  return -1;
}

bool HalfTime() { return moves.halfTime; }

void IntroGesture(int kind, M::V3 spot, float seconds) { gestureAsk = {true, kind, spot, seconds}; }
bool GestureCue(SaberGesture::Pose& cue) {
  for (auto const& x : arms)
    if (x.gesture && x.gLead) return cue = x.gCue, true;
  return false;
}

void SetTrickMood(float mischief, float energy) { trickMischief = mischief, trickEnergy = energy; }
TrickMode GetTrickMode() { return trickMode; }
void SetTrickMode(TrickMode mode) {
  trickMode = mode;
}

bool AskTrick(float within) {
  auto song = Song::Current();
  if (trickMode == TrickMode::Off || !song.active || song.paused || PlayPaused()) return false;
  bool room = false, plays = false;
  for (int s : {0, 1})
    if (arms[s].phase == Phase::Playing) plays = true, room |= TrickRoom(s, song.time, within);
  if (!room) {
    if (plays) ((void)0);
    return false;
  }
  trickPace.Ask(song.time, within);
  return true;
}

void SetLogGrip(bool on) {
  logGrip = on ? 0 : -1;
}

void SetLogNotes(bool on) {
  logNotes = on;
}

void Bow(float degrees, float hold) {
  float t = bow.t >= 0 ? 0.6f * std::clamp(bow.k, 0.0f, 1.0f) : 0;
  bow.degrees = std::clamp(degrees, 0.0f, 60.0f), bow.hold = std::max(0.0f, hold), bow.t = t, bow.release = -1;
}
bool Bowing() { return bow.t >= 0; }
BodyNow const& CurrentBody() { return bodyNow; }

void AddBody(BodyExtra const& e) { extra.e = e, extra.frame = UnityEngine::Time::get_frameCount(); }

void LeanInto(V3 at, float weight) {
  int f = UnityEngine::Time::get_frameCount();
  if (into.frame < 0 || f - into.frame > 1) into.k = Rng::Range(0.8f, 1.15f);
  into.at = at, into.weight = std::clamp(weight, 0.0f, 1.0f), into.frame = f;
}

void PlaysInLane(UnityEngine::Vector3 origin, UnityEngine::Quaternion rotation, LaneHand const* hands, int n) {
  lane.origin = origin, lane.rotation = rotation, lane.frame = UnityEngine::Time::get_frameCount();
  lane.n = hands ? std::clamp(n, 0, 2) : 0;
  for (int i = 0; i < lane.n; i++) lane.hands[i] = hands[i];
}

void Walking(V3 left, float speed) { walk.left = left, walk.speed = speed, walk.frame = UnityEngine::Time::get_frameCount(); }

bool NextNote(V3& where, float& in) {
  auto song = Song::Current();
  in = 1e9f;
  for (auto const& a : arms) {
    if (a.phase != Phase::Playing || !a.player.Active()) continue;
    for (auto const& n : a.player.Notes()) {
      if (n.outcome == SaberNoteOutcome::Unreachable || n.outcome == SaberNoteOutcome::TooClose) continue;
      float left = (n.noteTime - song.time) / std::max(0.5f, song.songSpeed);
      if (left > 0.05f && left < in) in = left, where = n.target;
    }
  }
  return in < 1e8f;
}

bool Holding(int saber) {
  return Valid(saber) && HasSaber(arms[saber].phase) &&
         SaberControl::State(saber) == SaberControl::Owner::Companion;
}

void Present(int saber) {
  if (!Valid(saber) || arms[saber].phase != Phase::Playing) return;
  GiveBack(saber);
  arms[saber].nicely = true;
  arms[saber].present = 0;
  arms[saber].giveBackAsked = false;
}

void GiveBack(int saber, float hold) {
  if (!Valid(saber)) return;
  Arm& a = arms[saber];
  a.mayHold = hold < 0;
  if (a.phase == Phase::Resting && a.nicely) {
    a.giveBackAsked = true;
    a.beat = std::max(0.0f, hold);
    return;
  }
  if (a.phase == Phase::Adopting) {
    a.giveBackAsked = true;
    return;
  }
  if (a.phase != Phase::Playing) return;
  a.player.Finish(Song::Current().time);
  a.phase = Phase::Resting;
  a.t = 0;
}

bool Thrown(int saber) { return Valid(saber) && arms[saber].thrown; }

void ReleaseAll(int keep) {
  for (int s = 0; s < 2; s++)
    if (s != keep) Release(s);
}

void Release(int s) {
  if (!Valid(s)) return;
  {
    Arm& a = arms[s];
    if (SaberControl::State(s) == SaberControl::Owner::Companion) {
      SaberControl::Release(s);
    }
    if (a.phase == Phase::Reaching || a.phase == Phase::Adopting || HasSaber(a.phase)) {
      ToIdle(a, HasSaber(a.phase) ? Handle(a) : a.relaxGoal);
      if (Song::Current().paused) a.weight = a.grip = 0;
    }
  }
}

bool Active() {
  for (auto& a : arms)
    if (a.phase == Phase::Reaching || a.phase == Phase::Adopting || HasSaber(a.phase)) return true;
  return false;
}

bool PlayPaused() { return pausePose.on; }
void PauseBodyIdle(bool on) { pausePose.idle = on; }

bool ArmBusy() {
  if (Active()) return true;
  for (auto& a : arms)
    if (a.weight > 0) return true;
  return false;
}

void SetStyle(float skill, float swing) {
  styleSkill = std::clamp(skill, 0.0f, 1.0f);
  styleSwing = std::clamp(swing, 0.8f, 1.15f);
  for (auto& a : arms)
    if (a.player.Active()) {
      a.player.SetSkill(styleSkill);
      a.player.SetSwing(styleSwing);
    }
}

static void LogWayBack(int s, Arm& a, V3 eyes) {
  using Owner = SaberControl::Owner;
  auto owner = SaberControl::State(s);
  bool back = (a.phase == Phase::Raising && owner == Owner::Companion) || owner == Owner::Flying || owner == Owner::Returning;
  V3 at;
  Q turn;
  if (!SaberControl::SaberPose(s, &at, &turn)) return void(a.goesBack = false);
  if (back && !a.goesBack) a.backByEyes = {}, a.backHow = "straight back";
  if (back && a.style >= 0) a.backHow = a.style == Lob ? "a lob" : a.style == Hold ? "held out" : "a flip";
  a.backByEyes.Step(back, Song::Current().time, {at, turn}, eyes, SaberControl::BladeLength(s));
  if (!back && a.goesBack)
    ((void)0);
  a.goesBack = back;
}

void LateUpdate(Actor& actor, Body& body, UnityEngine::Transform* self, float dt) {
  if (!self) return;
  if (gestureAsk.pending) StartGesture(body, self);
  {
    bool held = false;
    for (auto& a : arms) held |= a.phase == Phase::Playing || a.phase == Phase::Resting || a.phase == Phase::Raising;
    held |= InOwnLane() && lane.n > 0;
    auto song = Song::Current();
    bool on = (held || pausePose.on) && song.paused;
    float rdt = std::min(UnityEngine::Time::get_unscaledDeltaTime(), 0.1f);
    if (on && !pausePose.on) {
      pausePose.tilt = Rng::Range(0.5f, 0.75f);
      auto all = UnityEngine::Object::FindObjectsOfType<GlobalNamespace::PauseController*>();
      pausePose.menu = all.size() > 0 ? all[0] : nullptr;
    } else if (!on && pausePose.on) {
    }
    pausePose.on = on;
    pausePose.resuming = on && pausePose.menu &&
                         pausePose.menu->__cordl_internal_get__paused() == GlobalNamespace::PauseController_PauseState::Resuming;
    if (!on || !pausePose.resuming) pausePose.resumeFor = 0;
    else pausePose.resumeFor += rdt;
    if (on && pausePose.idle && !pausePose.resuming) {
      pausePose.k = std::min(1.0f, pausePose.k + rdt / 0.6f);
    } else if (pausePose.k > 0) {
      float in = on ? 0.3f : std::clamp(0.5f * NextNoteReal(song), 0.02f, 0.3f);
      pausePose.k = std::max(0.0f, pausePose.k - rdt / in);
    }
  }
  Guard("SaberPlayDriver body", [&] { StepBody(body, self, actor.PlayerHead(), dt); });
  Guard("SaberPlayDriver notes", [] { LogNotes(); });
  for (int s = 0; s < 2; s++) {
    Guard("SaberPlayDriver", [&] {
      Arm& a = arms[s];
      if (a.homeIn > 0 && (a.homeIn -= dt) <= 0 && SaberControl::State(s) == SaberControl::Owner::Flying) SaberControl::Release(s);
      switch (a.phase) {
        case Phase::Reaching:
          if (Song::Current().paused) break;
          StepReaching(s, a, body, dt);
          if (SaberControl::State(s) == SaberControl::Owner::Companion) StartPlaying(s, a, body, self);
          break;
        case Phase::Adopting:
          if (SaberControl::State(s) != SaberControl::Owner::Companion) {
            a.phase = Phase::Failed;
            break;
          }
          a.weight = a.switched ? 0.0f : 0.3f;
          a.switched = false;
          if (a.inHand) {
            a.inHand = false;
            V3 h;
            if (body.PalmPosition(a.right, h)) {
              Q facing = self->get_rotation();
              Q r = Q::LookRotation(rot(facing, norm(v3(0, 0.6f, 1))), rot(facing, v3(0, 1, 0)));
              V3 wrist;
              Q f;
              float palm;
              if (body.HandFrame(a.right, wrist, f, palm)) {
                auto rest = HandleGrip::Rest(a.right, palm);
                h = add(wrist, rot(f, rest.at)), r = Q::LookRotation(rot(f, rest.dir), rot(facing, v3(0, 1, 0)));
              }
              SaberControl::SetPose(s, add(h, rot(r, v3(0, 0, kGripBack))), r);
              a.weight = 1;
            }
          }
          StartPlaying(s, a, body, self);
          break;
        case Phase::Playing:
        case Phase::Resting:
        case Phase::Raising:
          if (SaberControl::State(s) != SaberControl::Owner::Companion) {
            ToIdle(a, Handle(a));
            break;
          }
          StepHeld(s, a, body, self, dt);
          break;
        case Phase::Idle:
        case Phase::Failed:
          if (a.weight > 0) {
            a.weight = std::max(0.0f, a.weight - dt / kFollowThrough);
            a.relaxTarget = lerp(a.relaxTarget, a.relaxGoal, 1 - std::exp(-12 * dt));
            body.ApplyReach(a.right, a.relaxTarget, smoothstep(a.weight) * (1 - PauseK()));
            a.grip = std::max(0.0f, a.grip - dt / kGripEase);
            if (a.grip > 0) body.GripSaber(a.right, a.relaxTarget, a.last.rotation, smoothstep(a.weight) * smoothstep(a.grip) * (1 - PauseK()));
          }
          break;
      }
    });
  }
  Guard("SaberPlayDriver way back", [&] {
    for (int s : {0, 1}) LogWayBack(s, arms[s], actor.PlayerHead());
  });
  Guard("SaberPlayDriver blades", [&] {
    bool both = HasSaber(arms[0].phase) && HasSaber(arms[1].phase), trick = false;
    for (auto const& a : arms) trick |= a.tricks.Doing() != SaberTricks::Kind::None;
    SaberTricks::Pose shown[2], plan[2];
    for (int s : {0, 1}) shown[s] = {arms[s].shown.position, arms[s].shown.rotation}, plan[s] = {arms[s].last.position, arms[s].last.rotation};
    if (bladesApart.Step(both && trick, Song::Current().time, shown, plan, SaberControl::BladeLength(0)))
      ((void)0);
  });
  Guard("SaberPlayDriver room", [&] { StepRoom(body, self, dt); });
  if (letting.weight > 0) {
    letting.weight = std::max(0.0f, letting.weight - dt / 0.3f);
    for (auto const& a : arms)
      if (a.right == letting.right && (a.phase != Phase::Idle && a.phase != Phase::Failed)) letting.weight = 0;
    if (letting.weight > 0) {
      body.ApplyReach(letting.right, letting.target, smoothstep(letting.weight));
      letting.grip = std::max(0.0f, letting.grip - dt / kGripEase);
      if (letting.grip > 0) body.GripSaber(letting.right, letting.target, letting.saber, smoothstep(letting.weight) * smoothstep(letting.grip));
    }
  }
}

void OfferHeld(int saber) {
  if (!Valid(saber)) return;
  offer = {OfferKind::Held, saber, -1, -1};
  offerThisMapOnly = false;
}
void MapOver() {
  if (offer.kind == OfferKind::None || !offerThisMapOnly) return;
  offer = {};
}
void OfferHand(int playerHand, bool thisMapOnly) {
  if (playerHand != 0 && playerHand != 1) return;
  offer = {OfferKind::Hand, -1, playerHand, -1};
  offerThisMapOnly = thisMapOnly;
}
bool OfferPending() { return offer.kind != OfferKind::None; }
Offer PeekOffer() { return offer; }
void StampOffer(int songEndCount) {
  if (offer.kind == OfferKind::None) return;
  if (offer.stamp < 0) offer.stamp = songEndCount;
}
Offer TakeOffer() {
  Offer o = offer;
  offer = {};
  return o;
}

}
