#include "Npc/HandOver.hpp"
#include "Npc/FloorSit.hpp"
#include "Npc/PlayerInput.hpp"

#include "Brain/SongEndHandBack.hpp"
#include "Brain/Tired.hpp"
#include "Npc/MenuHandles.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "Config.hpp"
#include "Core/Context.hpp"
#include "Core/LevelPicker.hpp"
#include "Core/ScoreGuard.hpp"
#include "Core/Song.hpp"
#include "GlobalNamespace/OVRInput.hpp"
#include "GlobalNamespace/VRController.hpp"
#include "Interop/TriickSaber.hpp"
#include "Npc/Companion.hpp"
#include "Npc/Catch.hpp"
#include "Npc/Duel.hpp"
#include "Npc/HandHaptics.hpp"
#include "Npc/Snack.hpp"
#include "Npc/MenuLaser.hpp"
#include "Npc/PlayerHands.hpp"
#include "Npc/GameHands.hpp"
#include "Npc/GiveGesture.hpp"
#include "Npc/PointGesture.hpp"
#include "Npc/RpsPump.hpp"
#include "Npc/NextSongHint.hpp"
#include "Npc/SaberControl.hpp"
#include "Npc/SaberPlayDriver.hpp"
#include "Npc/SoloShow.hpp"
#include "Utils/Rng.hpp"
#include "UnityEngine/Camera.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/Transform.hpp"
#include "UnityEngine/XR/XRNode.hpp"
#include "Utils/Guard.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "logging.hpp"

namespace PalSaber::HandOver {
using namespace M;
namespace Drv = SaberPlayDriver;
namespace TS = Interop::TriickSaber;
using GlobalNamespace::OVRInput;

namespace {
int inHerHand = -1;
float inHerHandAt = 0;
int songHand = -1;
int pauseTake = -1;
float retry = 0;
int takeBack = -1;
float takeBackFor = 0;
constexpr float kTakeBackNear = 1.2f;
PointGesture point;
bool pointNoticed = false;
constexpr float kArmGuess = 0.62f;
constexpr float kCatchWindow = 1.2f;
constexpr float kCatchSlack = 0.20f;
constexpr float kGrabDistance = 0.30f;
constexpr float kCatchGiveUp = 1.6f;
constexpr float kOfferHandDistance = 0.4f;
constexpr float kOfferCooldown = 2.5f;
constexpr float kRepeatCooldown = 1.3f;
constexpr float kPendingLifetime = 4.0f;
constexpr float kAimCone = 35.0f;
constexpr float kMinThrowDistance = 0.7f;

Pending pending;
bool havePending = false;
float pendingAge = 0;
float heldOut = 0;
float lastHers = -1e9f;
constexpr float kJustBack = 10;

struct Catch {
  bool on = false;
  int saber = -1;
  bool right = true;
  float t = 0, weight = 0, best = 1e9f;
  bool relaxing = false;
  V3 target{0, 0, 0};
};
Catch c;

struct ThrowWatch {
  bool on = false;
  bool tried = false;
  float aim = 180, from = 0;
  float miss = 1e9f, tau = 1e9f;
  float speed = 0;
  std::string gate;
};
ThrowWatch tw[2];
constexpr char const* kGateOff = "settings off";

bool gripWas[2] = {false, false};
GiveGesture outside;
GiveGesture give;
constexpr float kHoldInCatch = 5.0f;
constexpr float kNoReach = 12;
bool noticed = false;
float grinIn = -1;
bool grinFumbled = false;
float offerCooldown = 0;
float nodTime = -1;

bool SettingsAllow() {
  auto& cfg = getPluginConfig();
  return cfg.Enabled.GetValue() && cfg.InSong.GetValue();
}

std::string Doing() {
  auto comp = Companion::Instance();
  return comp ? comp->CurrentIntention() : std::string();
}
bool MapAllows(Song::Now const& s) {
  return s.active && !s.multiplayer && !s.replay && !s.rotating && !s.customGeometry;
}

char const* NeverTakes() {
  if (!getPluginConfig().DisableSubmissionOnInterference.GetValue()) return "\"No score upload if they helped\" is off";
  auto song = Song::Current();
  if (song.active && song.campaign) return "a campaign mission";
  if (TS::LoadedWithoutApi()) return "this TriickSaber version cannot share sabers";
  return nullptr;
}

void SetPending(Pending p) {
  if (p.kind == Pending::Kind::Offered) p.never = NeverTakes();
  pending = p;
  havePending = true;
  pendingAge = 0;
  auto comp = Companion::Instance();
  if (!comp) return;
  if (p.kind == Pending::Kind::Offered && !p.inPause && !p.resume && Context::Current() == GameContext::Menu)
    return comp->YouCall({"a saber held out", "hand-saber",
                          [](Actor& a, char const* with) {
                            havePending = false;
                            a.LookAtPlayer(2.5f);
                            a.Face(Expression::Joy, 0.5f, 2);
                            a.Say(Rng::Chance(0.5f) ? "one sec~ this first!" : "in a moment, okay?");
                          },
                          [](Actor const&) { return havePending; }});
  comp->ForceIntention("hand-saber");
}

V3 ShoulderOf(Body& body, bool right, UnityEngine::Transform* self) {
  V3 s;
  if (body.ShoulderPosition(right, s)) return s;
  return add(add(self->get_position(), v3(0, 1.35f, 0)), rot(self->get_rotation(), v3(right ? 0.18f : -0.18f, 0, 0)));
}
float ArmLength(Body& body, bool right, UnityEngine::Transform* self) {
  V3 h;
  if (!body.HandPosition(right, h)) return kArmGuess;
  return std::clamp(len(sub(h, ShoulderOf(body, right, self))) * 1.1f, 0.45f, 0.7f);
}

float ClosestApproach(V3 p, V3 v, V3 q, float window, float* tauOut, V3* pointOut) {
  float vv = dot(v, v);
  float tau = vv > 1e-6f ? std::clamp(dot(sub(q, p), v) / vv, 0.0f, window) : 0.0f;
  V3 at = add(p, mul(v, tau));
  if (tauOut) *tauOut = tau;
  if (pointOut) *pointOut = at;
  return len(sub(at, q));
}

float angleDeg(V3 a, V3 b) {
  float la = len(a), lb = len(b);
  if (la < 1e-5f || lb < 1e-5f) return 180;
  return std::acos(std::clamp(dot(a, b) / (la * lb), -1.0f, 1.0f)) * RAD;
}

float PointToSegment(V3 p, V3 a, V3 b) {
  V3 ab = sub(b, a);
  float l2 = dot(ab, ab);
  float u = l2 > 1e-8f ? std::clamp(dot(sub(p, a), ab) / l2, 0.0f, 1.0f) : 0.0f;
  return len(sub(p, add(a, mul(ab, u))));
}

int SaberInHand(int playerHand) {
  for (int s = 0; s < 2; s++)
    if (SaberControl::HeldInHand(s) == playerHand) return s;
  V3 a, b;
  if (SaberControl::PlayerHandPose(0, &a, nullptr) && SaberControl::PlayerHandPose(1, &b, nullptr) &&
      std::abs(a.x - b.x) > 0.05f) {
    int leftSaber = a.x < b.x ? 0 : 1;
    return playerHand == 0 ? leftSaber : 1 - leftSaber;
  }
  return playerHand == 0 ? 0 : 1;
}

void StartCatchIfComing(Actor& actor, Body& body, UnityEngine::Transform* self) {
  for (int s = 0; s < 2; s++) {
    if (TS::State((TS::Hand)s) != TS::SaberState::Thrown || SaberControl::State(s) != SaberControl::Owner::Player) continue;
    V3 p, v;
    if (!TS::InFlight((TS::Hand)s, &p, &v)) continue;
    auto& w = tw[s];
    w.speed = std::max(w.speed, len(v));
    if (len(v) < 1.0f) continue;
    float bestMiss = 1e9f;
    bool bestRight = true;
    for (bool right : {true, false}) {
      V3 sh = ShoulderOf(body, right, self);
      V3 toHer = sub(sh, p);
      float aim = angleDeg(v, toHer), dist = len(toHer);
      if (aim < w.aim) w.aim = aim, w.from = dist;
      if (dist < kMinThrowDistance || aim > kAimCone) continue;
      float tau;
      float miss = ClosestApproach(p, v, sh, kCatchWindow, &tau, nullptr) - ArmLength(body, right, self);
      if (miss < w.miss) w.miss = miss, w.tau = tau;
      if (tau >= kCatchWindow) continue;
      if (miss < bestMiss) bestMiss = miss, bestRight = right;
    }
    if (bestMiss > kCatchSlack) continue;
    w.tried = true;
    c = Catch{};
    c.on = true;
    c.saber = s;
    c.right = bestRight;
    actor.Face(Expression::Surprised, 0.8f, 0.8f);
    return;
  }
}

void WatchThrows() {
  for (int s = 0; s < 2; s++) {
    auto& w = tw[s];
    bool thrown = TS::State((TS::Hand)s) == TS::SaberState::Thrown && SaberControl::State(s) == SaberControl::Owner::Player;
    if (thrown && !w.on) {
      w = ThrowWatch{};
      w.on = true;
    } else if (!thrown && w.on && !(c.on && c.saber == s)) {
      w.on = false;
      if (w.tried || w.gate == kGateOff) continue;
      const char* name = s == 0 ? "A" : "B";
      if (!w.gate.empty()) ((void)0);
      else if (w.speed < 1.0f) ((void)0);
      else if (w.aim > kAimCone)
        ((void)0);
      else if (w.from < kMinThrowDistance)
        ((void)0);
      else if (w.miss > kCatchSlack)
        ((void)0);
      else
        ((void)0);
    }
  }
}

void StepCatch(Actor& actor, Body& body, UnityEngine::Transform* self, float dt) {
  c.t += dt;
  V3 p, v;
  auto ts = TS::State((TS::Hand)c.saber);
  bool flying = (ts == TS::SaberState::Thrown || ts == TS::SaberState::Returning) &&
                TS::InFlight((TS::Hand)c.saber, &p, &v) && SaberControl::State(c.saber) == SaberControl::Owner::Player;
  if (!flying || c.t > kCatchGiveUp) {
    if (c.t > kCatchGiveUp) ((void)0);
    else ((void)0);
    c.on = false;
    c.relaxing = true;
    return;
  }
  V3 sh = ShoulderOf(body, c.right, self);
  float arm = ArmLength(body, c.right, self);
  V3 meet;
  ClosestApproach(p, v, sh, kCatchWindow, nullptr, &meet);
  V3 off = sub(meet, sh);
  if (len(off) > arm * 0.95f) meet = add(sh, mul(norm(off), arm * 0.95f));
  c.target = meet;
  float wide = std::clamp((len(off) / std::max(0.2f, arm) - 0.6f) / 0.35f, 0.0f, 1.0f);
  c.weight = std::min(1.0f, c.weight + dt / (0.15f - 0.06f * wide));
  Drv::LeanInto(meet, c.weight);
  body.ApplyReach(c.right, meet, smoothstep(c.weight));
  body.OpenHand(c.right, 0.85f * smoothstep(c.weight), 0.25f);
  actor.LookAt(p, 0.3f);

  V3 palm, root;
  UnityEngine::Quaternion r;
  if (!body.HandPosition(c.right, palm) || !SaberControl::SaberPose(c.saber, &root, &r)) return;
  V3 tip = add(root, mul(rot(r, v3(0, 0, 1)), SaberControl::BladeLength(c.saber)));
  float d = PointToSegment(palm, root, tip);
  if (d < kGrabDistance) {
    if (SaberControl::CatchTriickThrow(c.saber)) {
      Drv::Adopt(c.saber, c.right);
      ScoreGuard::SetSettling(c.saber, true);
      float bad = std::clamp((d - 0.12f) / 0.18f, 0.0f, 1.0f) + std::clamp((len(v) - 6) / 4, 0.0f, 1.0f) + 0.5f * wide;
      grinFumbled = Rng::Chance(std::min(0.6f, 0.05f + 0.3f * bad));
      Drv::Absorb(c.saber, v, grinFumbled);
      if (grinFumbled) actor.Face(Expression::Surprised, 0.9f, 0.6f);
      grinIn = grinFumbled ? Rng::Range(0.7f, 0.9f) : Rng::Range(0.3f, 0.55f);
      Pending pd;
      pd.kind = Pending::Kind::Caught;
      pd.saber = c.saber;
      pd.rightArm = c.right;
      SetPending(pd);
      c.on = false;
      return;
    }
    c.on = false;
    c.relaxing = true;
    return;
  }
  V3 centre = lerp(root, tip, 0.5f);
  float dc = len(sub(centre, palm));
  c.best = std::min(c.best, dc);
  if (dot(v, sub(palm, p)) < 0 && dc > c.best + 0.15f) {
    actor.Face(Expression::Surprised, 0.6f, 1.0f);
    c.on = false;
    c.relaxing = true;
  }
}

struct Ctrl {
  bool found = false;
  V3 pos{0, 0, 0}, fwd{0, 0, 1};
  V3 rayPos{0, 0, 0}, rayFwd{0, 0, 1};
};

void ReadControllers(Ctrl out[2]) {
  PlayerHands::Update();
  for (int i : {0, 1}) {
    auto k = PlayerHands::Get(i);
    if (!k) continue;
    out[i].found = true;
    out[i].pos = k->get_position();
    out[i].fwd = k->get_forward();
    out[i].rayPos = out[i].pos;
    out[i].rayFwd = out[i].fwd;
    if (auto anchor = k->__cordl_internal_get__viewAnchorTransform())
      out[i].rayPos = anchor->get_position(), out[i].rayFwd = anchor->get_forward();
  }
}

bool gripIgnored[2] = {false, false};

void ShowNo(Actor& actor, char const* words) {
  actor.LookAtPlayer(2.8f);
  actor.Face(Expression::Sad, 0.6f, 2.5f);
  actor.SayNo();
  actor.Say(words);
}
void NotOnThisMap(Actor& actor) {
  ShowNo(actor, "not on this map...");
}

void RefuseThrows(Actor& actor, Body& body, UnityEngine::Transform* self) {
  static bool answered[2] = {false, false};
  for (int s = 0; s < 2; s++) {
    V3 p, v;
    if (TS::State((TS::Hand)s) != TS::SaberState::Thrown) answered[s] = false;
    else if (!answered[s] && TS::InFlight((TS::Hand)s, &p, &v) && len(v) >= 1.0f)
      for (bool right : {true, false}) {
        V3 sh = ShoulderOf(body, right, self), to = sub(sh, p);
        if (answered[s] || len(to) < kMinThrowDistance || angleDeg(v, to) > kAimCone ||
            ClosestApproach(p, v, sh, kCatchWindow, nullptr, nullptr) - ArmLength(body, right, self) > kCatchSlack)
          continue;
        answered[s] = true;
        NotOnThisMap(actor);
      }
  }
}

void DetectTakeBack(Body& body, UnityEngine::Transform* self, Ctrl const k[2], bool const gripNow[2], bool inPause, float rdt) {
  if (!inPause) return void(takeBack = -1);
  if (takeBack >= 0 && (takeBackFor += rdt) > 0.5f) {
    int i = SaberControl::HeldInHand(takeBack);
    if (i >= 0) HandHaptics::Tap(i, false);
    takeBack = -1;
  }
  for (int s : {0, 1}) {
    int i = SaberControl::HeldInHand(s);
    if (i < 0 || SaberControl::State(s) != SaberControl::Owner::Companion || !gripNow[i] || gripWas[i]) continue;
    V3 root;
    UnityEngine::Quaternion r;
    if (!SaberControl::SaberPose(s, &root, &r)) continue;
    float d = PointToSegment(k[i].pos, root, add(root, mul(rot(r, v3(0, 0, 1)), SaberControl::BladeLength(s))));
    float miss = PointGesture::RayMiss(k[i].rayPos, k[i].rayFwd, self->get_position(), body.HeadPivot()->get_position());
    bool points = miss < PointGesture::kRadius;
    char const* no = gripIgnored[i] ? "grip reserved for head" : d > kTakeBackNear && !points ? "too far away, not pointing at companion" : nullptr;
    if (no) {
      if (!gripIgnored[i]) HandHaptics::Tap(i, false);
      continue;
    }
    takeBack = s, takeBackFor = 0;
    offerCooldown = kOfferCooldown;
  }
}

void DetectOffer(Actor& actor, Body& body, UnityEngine::Transform* self, float rdt) {
  auto ctx = Context::Current();
  auto song = Song::Current();
  bool inMenu = ctx == GameContext::Menu;
  bool inPause = ctx == GameContext::Song && song.active && song.paused && !song.multiplayer;
  heldOut = 0;
  bool notHere = inPause && !MapAllows(song);
  Ctrl k[2];
  ReadControllers(k);
  bool gripNow[2] = {false, false};
  for (int i = 0; i < 2; i++) {
    gripNow[i] = k[i].found && PlayerInput::Grip(i);
  }
  DetectTakeBack(body, self, k, gripNow, inPause, rdt);
  bool herPick = inMenu && Doing() == "pick-song" && inHerHand < 0 && Drv::PeekOffer().kind == Drv::OfferKind::None;
  char const* why = !SettingsAllow()                                 ? kGateOff
                    : inMenu && GameHands::TakenForOffers()                   ? "hands used by a game"
                    : inMenu && SongEndHandBack::Pending()           ? "controller return pending"
                    : havePending || Doing() == "hand-saber"         ? "answering an offer"
                    : offerCooldown > 0                              ? "just answered"
                    : Drv::Active() || c.on                          ? "companion busy with a saber"
                    : inMenu && MenuLaser::PointersTaken() && !herPick ? "menu pointers taken"
                    : actor.Lying()                                  ? "napping"
                                                                     : nullptr;
  bool allowed = (inMenu || inPause) && !why;
  GiveGesture::Event given;
  {
    V3 herHead = body.HeadPivot()->get_position(), headPos = herHead, headFwd{0, 0, 1};
    PlayerInput::Head(headPos, headFwd);
    V3 hands[2] = {k[0].pos, k[1].pos};
    bool ok[2] = {k[0].found && (inMenu || inPause), k[1].found && (inMenu || inPause)};
    if (actor.HoldingHands())
      for (int i : {0, 1})
        for (bool right : {true, false}) {
          V3 h;
          if (ok[i] && body.HandPosition(right, h) && len(sub(k[i].pos, h)) < 0.25f) ok[i] = false;
        }
    bool const found[2] = {ok[0], ok[1]};
    bool mutual = actor.FacesPlayer(), sees = (mutual || inMenu) && !actor.Lying();
    if (!sees) ok[0] = ok[1] = false;
    bool off = inMenu && (!mutual || len(flat(sub(herHead, headPos))) >= GiveGesture::kFar);
    give.far = off ? GiveGesture::kFarOff : GiveGesture::kFar, give.lookIn = off ? GiveGesture::kLookRight : GiveGesture::kLook;
    if (Snack::Offering()) ok[0] = ok[1] = false;
    if (inMenu && GameHands::TakenForOffers()) ok[0] = ok[1] = false;
    static V3 pumpHands[2], pumpAt[2];
    static bool pumpUp = false, pumpLeft = false;
    static float sincePump = 1e9f;
    float since = inMenu ? Rps::SincePump() : 1e9f;
    if (since < sincePump) pumpLeft = false, pumpAt[0] = hands[0], pumpAt[1] = hands[1];
    sincePump = since;
    if (since < 4) {
      for (int i : {0, 1}) pumpLeft |= k[i].found && (hands[i].y < headPos.y - 0.6f || len(sub(hands[i], pumpAt[i])) > 0.4f);
      pumpUp = !pumpLeft, pumpHands[0] = hands[0], pumpHands[1] = hands[1];
      ok[0] = ok[1] = false;
    } else if (pumpUp) {
      bool there = inMenu && k[0].found && k[1].found && since < 30;
      for (int i : {0, 1}) there = there && len(sub(hands[i], pumpHands[i])) < 0.12f;
      if (there) ok[0] = ok[1] = false;
      else pumpUp = false;
    }
    bool asks = inMenu && PalSaber::Catch::AsksYou();
    for (int i : {0, 1}) ok[i] = ok[i] && (!PalSaber::Catch::Owns(i) || (inMenu && PalSaber::Catch::Playing() && PalSaber::Catch::OnlyNear(i)));
    give.need = inMenu && PalSaber::Catch::Playing() && !asks ? kHoldInCatch : off ? GiveGesture::kRegisterOff : GiveGesture::kRegister;
    give.wait = asks && PalSaber::Catch::Coming();
    give.arm = GiveGesture::ArmFor(FloorSit::YouStanding());
    given = give.Feed(headPos, headFwd, hands, ok, herHead, rdt);
    GiveGesture::Kind kind;
    int which = -1;
    float progress = give.Progress(kind, which);
    heldOut = (inMenu || inPause) && SettingsAllow() ? progress * GiveGesture::kRegister : 0;
    if (inMenu && progress * GiveGesture::kRegister >= 0.5f) MenuLaser::PlayerActed();
    if (asks && progress * GiveGesture::kRegister >= 0.5f)
      for (int i : {0, 1}) PalSaber::Catch::HeldOut(i, kind == GiveGesture::Kind::Both || which == i);
    if (progress * GiveGesture::kRegister >= GiveGesture::kNotice && allowed && given.kind == GiveGesture::Kind::None) {
      V3 at = kind == GiveGesture::Kind::Both ? mul(add(hands[0], hands[1]), 0.5f) : hands[std::max(0, which)];
      if (!noticed) {
        noticed = true;
        actor.LookAt(at, 1.2f);
        actor.FaceMicro(MicroKind::BrowFlash);
      }
      float w = std::clamp((progress * GiveGesture::kRegister - GiveGesture::kNotice) / (GiveGesture::kRegister - GiveGesture::kNotice), 0.0f, 1.0f) * 0.7f;
      if (kind == GiveGesture::Kind::One && actor.SinceNo() > kNoReach && Tired::RestWish() < 0.85f) actor.HoldOutHand(which == 1 ? false : true, at, w);
    } else if (progress == 0) {
      noticed = false;
    }
    {
      static float held = 0;
      static bool answered = false;
      static std::string reason, where;
      outside.far = 10, outside.loose = true;
      outside.Feed(headPos, headFwd, hands, found, herHead, rdt);
      if (float h = inMenu ? outside.Held() : 0; h > 0) {
        if (h < held) held = 0, answered = false;
        held = h;
        answered |= noticed || given.kind != GiveGesture::Kind::None || havePending || Doing() == "hand-saber" || inHerHand >= 0;
        float dist = len(flat(sub(herHead, headPos)));
        int out = outside.held[1] > outside.held[0] ? 1 : 0;
        where = fmt::format(" ({:.2f} m from the head, {:.2f} m {} the mouth; {:.2f} m to the player)", len(sub(hands[out], herHead)),
                            std::abs(hands[out].y - herHead.y), hands[out].y < herHead.y ? "under" : "over", dist);
        bool bent = give.reach[out] < give.arm * GiveGesture::kStretch || give.ahead[out] < GiveGesture::kReach;
        reason = actor.Lying()                                                 ? "asleep"
                 : actor.HoldingHands()                                        ? "holding hands"
                 : Snack::Offering()                                           ? "snack offered"
                 : GameHands::TakenForOffers()                                          ? "hands used by a game"
                 : pumpUp                                                      ? "hands still raised from a pump"
                 : PalSaber::Catch::Owns(0) || PalSaber::Catch::Owns(1)        ? "player hand not empty"
                 : PalSaber::Catch::Playing() && !asks                         ? "a game of catch"
                 : why                                                         ? why
                 : dist >= GiveGesture::kFarOff                                ? "distance too large"
                 : off                                                         ? "companion turned away or distant, player gaze too short"
                 : GiveGesture::AtFace(hands[out], herHead)                    ? "hand at the face"
                 : give.quiet > 0                                              ? "hand was at the head or nose just now"
                 : give.lingers[out]                                           ? "hand still at the head since a touch"
                 : bent ? fmt::format("arm not extended ({:.2f} m from the shoulder of {:.2f}, {:.2f} m ahead)", give.reach[out], give.arm, give.ahead[out])
                                                                               : std::string("held still too briefly");
      } else {
        if (held >= GiveGesture::kRegister && !answered) ((void)0);
        held = 0, answered = false;
      }
    }
    if (noticed)
      if (auto comp = Companion::Instance()) comp->Attend(0.3f);
    if (given.kind != GiveGesture::Kind::None) {
      int h = given.hand < 0 ? 1 : given.hand;
    }
    if (given.kind != GiveGesture::Kind::None) actor.Nudge("a saber held out");
  }
  if (given.kind == GiveGesture::Kind::Both) {
    noticed = false;
    if (inMenu) SoloShow::BothHeldOut(actor);
    else ((void)0);
  }
  int pointed = -1;
  {
    V3 feet = v3(0, 0, 0), herHead = body.HeadPivot()->get_position();
    if (self) feet = self->get_position();
    bool can = inPause && !actor.Lying() && allowed;
    bool on[2] = {can && k[0].found, can && k[1].found};
    V3 rp[2] = {k[0].rayPos, k[1].rayPos}, rf[2] = {k[0].rayFwd, k[1].rayFwd};
    pointed = point.Feed(on, rp, rf, feet, herHead, rdt);
    float heldFor = 0;
    int best = point.Leading(heldFor);
    if (heldFor >= PointGesture::kNotice && allowed && !pointNoticed) {
      pointNoticed = true;
      actor.LookAt(k[best].pos, 1.2f);
      actor.FaceMicro(MicroKind::BrowFlash);
    }
    if (heldFor < PointGesture::kNotice || pointed >= 0) pointNoticed = false;
  }
  for (int i = 0; i < 2 && (inMenu || inPause); i++) {
    bool gripPressed = gripNow[i] && !gripWas[i];
    bool offered = false;
    if (pointed == i) {
      offered = allowed;
      HandHaptics::Tap(i, allowed);
    }
    if (given.kind == GiveGesture::Kind::One && given.hand == i) {
      noticed = false;
      offered = allowed;
      HandHaptics::Tap(i, allowed);
    }
    if (!allowed) continue;
    if (!offered && gripPressed && inPause && !gripIgnored[i])
      for (bool right : {true, false}) {
        V3 h;
        if (body.HandPosition(right, h) && len(sub(k[i].pos, h)) < kOfferHandDistance) offered = true;
      }
    if (!offered) continue;
    if (notHere) {
      NotOnThisMap(actor);
      offerCooldown = kOfferCooldown;
      break;
    }
    auto prior = Drv::PeekOffer();
    bool hasIt = inMenu ? MenuHandles::Hers(prior.playerHand) : pauseTake >= 0 || inHerHand >= 0;
    if (prior.kind == Drv::OfferKind::Hand && !NeverTakes() && hasIt) {
      bool switched = prior.playerHand != i;
      if (switched) Drv::OfferHand(i);
      actor.LookAtPlayer(2.5f);
      actor.Face(Expression::Joy, 1, 2.0f);
      actor.FaceMicro(MicroKind::BrowFlash);
      actor.Say(switched ? "that one? okay~" : "I know~ soon!");
      HandHaptics::Tap(i, true);
      nodTime = 0;
      offerCooldown = kRepeatCooldown;
      if (inMenu) NextSongHint::Ask(actor.Now().songEndCount, true);
      break;
    }
    Pending pd;
    pd.kind = Pending::Kind::Offered;
    pd.playerHand = i;
    pd.inPause = inPause;
    if (inMenu) PalSaber::Catch::GiveWay();
    SetPending(pd);
    offerCooldown = kOfferCooldown;
    break;
  }
  for (int i = 0; i < 2; i++) gripWas[i] = gripNow[i];
}

void KeepInHand(Actor& actor) {
  static std::string away;
  std::string doing = Doing();
  bool hers = Context::Current() == GameContext::Menu && inHerHand >= 0 && Drv::PeekOffer().kind == Drv::OfferKind::Hand;
  if (!hers || havePending || doing == "hand-saber") return away.clear();
  int hand = inHerHand;
  if (MenuHandles::TakenBack(hand)) {
    Drv::TakeOffer();
    inHerHand = -1;
    actor.Say(Rng::Chance(0.5f) ? "oh, okay~" : "you play then!");
    return;
  }
  if (!MenuHandles::Hers(hand)) return;
  MenuHandles::HoldFor(hand, 2);
  if (away.empty()) away = doing;
  if (doing == away) return;
  away.clear();
  Pending pd;
  pd.kind = Pending::Kind::Offered;
  pd.playerHand = hand;
  pd.resume = true;
  SetPending(pd);
}

void WarnAboutMap(Actor& actor, float dt) {
  static float since = 0, look = 0;
  static std::string last, told;
  if (Context::Current() == GameContext::Song && Duel::TakeNotThisMap()) {
    actor.LookAtPlayer(2.5f);
    actor.Face(Expression::Shy, 0.5f, 2.5f);
    actor.Say(Rng::Chance(0.5f) ? "I can't follow this one... our duel's the next song, okay?" : "not this map~ I'll watch, then we duel!");
  }
  bool saber = Drv::PeekOffer().kind == Drv::OfferKind::Hand, duel = !saber && Duel::Armed() && !SoloShow::Hers();
  if (Context::Current() != GameContext::Menu || (!saber && !duel)) {
    since = 0, last.clear(), told.clear();
    return;
  }
  since += dt;
  if (since < 2.5f || (look -= dt) > 0 || MenuLaser::PointersTaken()) return;
  look = 0.4f;
  LevelPicker::Pick p;
  if (!LevelPicker::OpenNow(p)) return last.clear();
  std::string key = p.levelId + "|" + p.characteristic + "|" + std::to_string(p.difficulty);
  if (key != std::exchange(last, key) || key == told) return;
  told = key;
  if (!LevelPicker::CantJoin(p)) return;
  actor.LookAtPlayer(2.5f);
  actor.Face(Expression::Sad, 0.5f, 2.5f);
  if (saber) actor.Say(Rng::Chance(0.5f) ? "I can't play on this one... another?" : "not this map, I could only watch!");
  else actor.Say(Rng::Chance(0.5f) ? "a duel on this one? I can't follow it... another?" : "not this map for our duel~ pick another!");
}

void CollectOffer(Actor& actor, Song::Now const& song, float dt) {
  static std::string lastWhy;
  retry -= dt;
  if (inHerHand >= 0 && song.time - inHerHandAt > kInHandFor) inHerHand = -1;
  auto o = Drv::PeekOffer();
  if (o.kind != Drv::OfferKind::Hand) {
    lastWhy.clear();
    return;
  }
  if (SoloShow::Hers() || SoloShow::Performing() || Duel::SideBySideStarting()) {
    Drv::StampOffer(actor.Now().songEndCount);
    inHerHand = -1;
    if (lastWhy != "solo show or duel") ((void)0);
    lastWhy = "solo show or duel";
    return;
  }
  if (!MapAllows(song) && !song.kindPending) inHerHand = -1;
  Drv::StampOffer(actor.Now().songEndCount);
  if (auto never = NeverTakes(); never && song.time > 3 && !havePending && !c.on && !Drv::Active()) {
    Drv::TakeOffer();
    ShowNo(actor, "sorry, I can't...");
    return;
  }
  std::string why, doing = Doing();
  if (doing == "steal-saber") {
    retry = 4;
    lastWhy.clear();
    return;
  }
  if (!SettingsAllow()) why = "settings Enabled / Show while playing off";
  else if (!MapAllows(song)) why = "map type not supported";
  else if (c.on || havePending || Drv::Active()) why = "busy with a saber";
  else if (doing == "hand-saber" || doing == "walk-past" || doing == "pom-poms") why = "busy with " + doing;
  else if (actor.Now().posture != Posture::Standing) why = "not standing";
  else if (song.length - song.time < 18) why = "map ends within 18 s";
  else if (int s = SaberInHand(o.playerHand); auto no = SaberControl::WhyNotTake(s, inHerHand == o.playerHand)) why = std::string("saber not available: ") + no;
  else if ((song.time < 0.5f && inHerHand < 0) || retry > 0) return;
  static int shownFor = -1;
  if (SettingsAllow() && !MapAllows(song) && !song.multiplayer && !song.kindPending && song.time > 3 && shownFor != actor.Now().songEndCount) {
    shownFor = actor.Now().songEndCount;
    NotOnThisMap(actor);
  }
  if (!why.empty()) {
    if (why != lastWhy) ((void)0);
    lastWhy = why;
    return;
  }
  retry = 4;
  if (auto comp = Companion::Instance()) comp->ForceIntention("steal-saber");
}

}

void Touching() { give.Touched(); }

void LateUpdate(Actor& actor, Body& body, UnityEngine::Transform* self, V3 , float dt) {
  if (!self) return;
  Guard("HandOver", [&] {
    float rdt = std::min(UnityEngine::Time::get_unscaledDeltaTime(), 0.1f);
    offerCooldown -= rdt;
    if (MenuHandles::AnyHers()) lastHers = UnityEngine::Time::get_realtimeSinceStartup();
    if (Context::Current() != GameContext::Song) grinIn = -1;
    static float notHersFor = 0;
    notHersFor = Context::Current() == GameContext::Menu && inHerHand >= 0 && !MenuHandles::Hers(inHerHand) ? notHersFor + rdt : 0;
    if (notHersFor > 2) inHerHand = -1, notHersFor = 0;
    KeepInHand(actor);
    if (Context::Current() == GameContext::Menu) songHand = -1;
    if (auto o = Drv::PeekOffer(); Context::Current() == GameContext::Menu && o.kind == Drv::OfferKind::Hand && o.stamp >= 0) {
      Drv::TakeOffer();
      inHerHand = -1;
    }
    if (grinIn > 0 && (grinIn -= rdt) <= 0) {
      int pick = Rng::RangeInt(0, 2);
      if (grinFumbled && Rng::Chance(0.5f)) actor.Say(Rng::Chance(0.5f) ? "phew~" : "got it!");
      actor.Face(pick == 0 ? Expression::Joy : pick == 1 ? Expression::Smug : Expression::Relaxed, Rng::Range(0.55f, 0.85f), Rng::Range(1.0f, 1.8f));
    }
    if (havePending) {
      auto comp = Companion::Instance();
      if (!comp || !comp->CallWaits("hand-saber")) pendingAge += rdt;
      if (pendingAge > kPendingLifetime) {
        havePending = false;
        if (pending.kind == Pending::Kind::Caught && Drv::Holding(pending.saber)) Drv::GiveBack(pending.saber);
      }
    }

    auto song = Song::Current();
    bool playing = Context::Current() == GameContext::Song && MapAllows(song) && !song.paused;
    if (playing && TS::Available()) WatchThrows();
    else
      for (auto& w : tw) w.on = false;
    if (c.on) {
      if (!playing) {
        c.on = false;
        c.relaxing = true;
      } else {
        StepCatch(actor, body, self, dt);
        for (int s = 0; s < 2; s++)
          if (s != c.saber && tw[s].on && tw[s].gate.empty()) tw[s].gate = "already catching the other saber";
      }
    } else if (playing && TS::Available()) {
      std::string doing = Doing(), gate;
      if (!SettingsAllow()) gate = kGateOff;
      else if (havePending) gate = "still answering an earlier hand-over";
      else if (Drv::Active()) gate = "companion busy with a saber";
      else if (actor.Now().posture != Posture::Standing) gate = "not standing";
      else if (doing == "walk-past" || doing == "hand-saber") gate = "busy with " + doing;
      for (int s = 0; s < 2; s++)
        if (tw[s].on && tw[s].gate.empty()) tw[s].gate = gate;
      if (gate.empty()) StartCatchIfComing(actor, body, self);
    }
    else if (Context::Current() == GameContext::Song && song.active && !song.paused && song.customGeometry && !song.kindPending &&
             !song.multiplayer && !song.replay && SettingsAllow() && TS::Available())
      RefuseThrows(actor, body, self);
    if (c.relaxing && !c.on) {
      c.weight = std::max(0.0f, c.weight - dt / 0.35f);
      if (c.weight > 0) body.ApplyReach(c.right, c.target, smoothstep(c.weight));
      else c.relaxing = false;
    }
    if (Context::Current() == GameContext::Song && song.active && !song.paused) CollectOffer(actor, song, dt);
    if (nodTime >= 0) {
      NodYes(actor, nodTime, rdt);
      nodTime = nodTime + rdt > 1.2f ? -1 : nodTime + rdt;
    }
    DetectOffer(actor, body, self, rdt);
    WarnAboutMap(actor, rdt);
    if (Context::Current() == GameContext::Song && song.paused)
      for (int s : {0, 1})
        if (SaberControl::State(s) == SaberControl::Owner::Returning) {
          auto hand = PlayerHands::Get(SaberControl::HeldInHand(s));
          SaberControl::ReturnPaused(s, hand ? hand->get_transform().ptr() : nullptr, rdt);
        }
    SoloShow::Update(actor, rdt);
  });
}

void NodYes(Actor& actor, float t, float dt) {
  for (float at : {0.0f, 0.5f})
    if (t <= at && t + dt > at) actor.HeadTilt(26, 0, 0.25f);
}

void IgnoreGrip(int playerHand, bool ignore) {
  if (playerHand == 0 || playerHand == 1) gripIgnored[playerHand] = ignore;
}

void SetInHerHand(int playerHand) {
  inHerHand = playerHand;
  inHerHandAt = playerHand >= 0 && Context::Current() == GameContext::Song ? Song::Current().time : 0;
}
int InHerHand() { return inHerHand; }
bool KeepsHerUp() { return Context::Current() == GameContext::Menu && (havePending || inHerHand >= 0 || MenuHandles::AnyHers()); }
void BothAreHers() {
  if (inHerHand < 0) return;
  Drv::TakeOffer();
  inHerHand = -1;
}
void YouPlayIt() { songHand = -1; }
int StartsMapWith() {
  if (songHand >= 0 && Drv::PeekOffer().kind == Drv::OfferKind::None) {
    Drv::OfferHand(songHand);
  }
  auto o = Drv::PeekOffer();
  if (o.kind != Drv::OfferKind::Hand || !SettingsAllow() || NeverTakes()) return -1;
  auto song = Song::Current();
  if (song.active && !song.kindPending && !MapAllows(song)) return -1;
  SetInHerHand(o.playerHand);
  retry = 0;
  return songHand = o.playerHand;
}
float InHerHandAt() { return inHerHandAt; }
void SetPauseTake(int playerHand) {
  if (playerHand != pauseTake) ((void)0);
  pauseTake = playerHand;
}
int PauseTake() { return pauseTake; }
bool PassInFront() { return pauseTake >= 0 && Context::Current() == GameContext::Song; }
bool PauseRealTime() {
  if (pauseTake < 0) return false;
  auto song = Song::Current();
  return Context::Current() == GameContext::Song && song.active && song.paused;
}

bool PauseTakeBack(int saber) {
  if (saber < 0 || takeBack != saber) return false;
  takeBack = -1;
  return true;
}

bool HasPending() { return havePending; }
bool HeldOut(float seconds) { return heldOut >= seconds; }
bool OfferWaits() {
  auto comp = Companion::Instance();
  return havePending || (comp && comp->CallWaits("solo-ask"));
}
char const* Claimed() {
  if (HeldOut()) return "player holds out a saber";
  if (OfferWaits()) return "answering a saber offer";
  if (c.on || Drv::Active()) return "companion busy with a saber";
  if (SoloShow::Hers()) return "next song is a solo show";
  if (inHerHand >= 0 || pauseTake >= 0 || Drv::PeekOffer().kind != Drv::OfferKind::None) return "saber offer accepted";
  if (SongEndHandBack::Pending()) return "controller return pending";
  if (Context::Current() != GameContext::Menu) return nullptr;
  if (MenuHandles::AnyHers()) return "controller not returned yet";
  if (UnityEngine::Time::get_realtimeSinceStartup() - lastHers < kJustBack) return "controller just returned";
  return nullptr;
}

bool TakePending(Pending& out) {
  if (!havePending) return false;
  out = pending;
  havePending = false;
  return true;
}

bool Catching() { return c.on; }

bool ArmBusy() { return c.on || (c.relaxing && c.weight > 0); }

}
