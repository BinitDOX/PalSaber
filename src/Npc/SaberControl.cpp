#include "Core/Paths.hpp"
#include "Npc/SaberControl.hpp"
#include "Npc/PlayerInput.hpp"

#include "Npc/FreeHand.hpp"
#include "Npc/HandHaptics.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

#include "Config.hpp"
#include "Core/ScoreGuard.hpp"
#include "Core/Song.hpp"
#include "UnityEngine/GameObject.hpp"
#include "GlobalNamespace/BombNoteController.hpp"
#include "GlobalNamespace/BurstSliderGameNoteController.hpp"
#include "GlobalNamespace/ColorType.hpp"
#include "GlobalNamespace/GameNoteController.hpp"
#include "GlobalNamespace/HapticFeedbackManager.hpp"
#include "GlobalNamespace/NoteCutter.hpp"
#include "GlobalNamespace/NoteData.hpp"
#include "GlobalNamespace/OVRInput.hpp"
#include "GlobalNamespace/Saber.hpp"
#include "GlobalNamespace/SaberManager.hpp"
#include "GlobalNamespace/SaberModelController.hpp"
#include "GlobalNamespace/SaberType.hpp"
#include "GlobalNamespace/VRController.hpp"
#include "UnityEngine/Color.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/Transform.hpp"
#include "UnityEngine/XR/XRNode.hpp"
#include "Utils/Guard.hpp"
#include "Utils/Math.hpp"
#include "beatsaber-hook/shared/rapidjson/include/rapidjson/document.h"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "Utils/ReadFile.hpp"
#include "Utils/SafeJson.hpp"
#include "logging.hpp"
#include "main.hpp"

#if __has_include("Interop/TriickSaber.hpp")
#include "Interop/TriickSaber.hpp"
#include "Utils/SafeHook.hpp"
#define PALSABER_TRIICK_INTEROP 1
#else
#define PALSABER_TRIICK_INTEROP 0
#endif

using namespace GlobalNamespace;
using namespace PalSaber::M;
using UnityEngine::Transform;

namespace PalSaber::SaberControl {
namespace {
constexpr int kBlockFramesAfterTeleport = 2;
constexpr float kLyingHeight = 0.025f;
constexpr float kSettleTime = 0.25f;
constexpr float kMaxSlide = 0.4f;

struct Slot {
  SafePtrUnity<Saber> saber;
  SafePtrUnity<Transform> tr;
  SafePtrUnity<Transform> hand;
  OVRInput::Controller controller = OVRInput::Controller::LTouch;
  V3 localPos{0, 0, 0};
  Q localRot = Q::get_identity();
  V3 baseLocal{0, 0, 0};
  V3 tipLocal{0, 0, 1};
  Owner owner = Owner::None;
  V3 vel{0, 0, 0};
  V3 angVel{0, 0, 0};
  float timer = 0;
  V3 settleFromPos, settleToPos;
  Q settleFromRot, settleToRot;
  float settleT = 1;
  V3 retPos;
  Q retRot;
  float retT = 0;
  int blockCut = 0;
  bool tsSuppressed = false;
  bool hasLastPose = false;
  V3 lastPos;
  float sincePose = 0;
};

Settings settings;
Slot slots[2];

bool ValidHand(int h) { return h == 0 || h == 1; }
const char* Name(int h) { return h == 0 ? "A (left)" : "B (right)"; }

bool Alive(Slot& s) { return s.saber && s.tr && s.hand; }

bool IsOwned(Owner o) { return o != Owner::Player && o != Owner::None; }
bool BlocksCutting(Slot const& s) {
  return s.owner == Owner::Flying || s.owner == Owner::OnFloor || s.owner == Owner::Returning || s.blockCut > 0;
}

bool TsBlocksTaking([[maybe_unused]] int h) {
#if PALSABER_TRIICK_INTEROP
  namespace TS = PalSaber::Interop::TriickSaber;
  if (TS::LoadedWithoutApi()) return true;
  if (TS::Available() && TS::Busy((TS::Hand)h)) return true;
#endif
  return false;
}
void TsSuppress(Slot& s, [[maybe_unused]] int h, bool on) {
#if PALSABER_TRIICK_INTEROP
  namespace TS = PalSaber::Interop::TriickSaber;
  if (on && !s.tsSuppressed && TS::Available()) {
    TS::SetSuppressed((TS::Hand)h, true);
    s.tsSuppressed = true;
  } else if (!on && s.tsSuppressed) {
    TS::SetSuppressed((TS::Hand)h, false);
    s.tsSuppressed = false;
  }
#else
  s.tsSuppressed = false;
#endif
}

SafePtrUnity<SaberManager> manager;
bool OneSaberMap() { return manager && manager->____initData && manager->____initData->oneSaberMode; }

V3 HandTargetPos(Slot& s) { return s.hand->TransformPoint(s.localPos); }
Q HandTargetRot(Slot& s) { return qmul(s.hand->get_rotation(), s.localRot); }

float DistToSegment(V3 p, V3 a, V3 b) {
  V3 ab = sub(b, a);
  float l2 = dot(ab, ab);
  float t = l2 > 1e-6f ? clamp01(dot(sub(p, a), ab) / l2) : 0.0f;
  return len(sub(p, add(a, mul(ab, t))));
}

float Smooth(float t) {
  t = clamp01(t);
  return t * t * (3 - 2 * t);
}

void SetOwner(Slot& s, int h, Owner o) {
  if (s.owner == o) return;
  s.owner = o;
  s.timer = 0;
}

void SnapToHand(Slot& s, int h) {
  if (Alive(s)) {
    s.tr->SetParent(s.hand.ptr(), false);
    s.tr->set_localPosition(s.localPos);
    s.tr->set_localRotation(s.localRot);
  }
  s.blockCut = kBlockFramesAfterTeleport;
  s.vel = s.angVel = V3(0, 0, 0);
  s.hasLastPose = false;
  bool wasOwned = IsOwned(s.owner);
  SetOwner(s, h, Alive(s) ? Owner::Player : Owner::None);
  TsSuppress(s, h, false);
  if (wasOwned) ScoreGuard::SetCompanionPlaying(h, false);
}

void Arrive(Slot& s, int h) {
  SnapToHand(s, h);
  if (s.owner == Owner::Player) HandHaptics::Tap(s.controller == OVRInput::Controller::LTouch ? 0 : 1, true);
}

void BeginReturn(Slot& s, int h) {
  s.retPos = s.tr->get_position();
  s.retRot = s.tr->get_rotation();
  s.retT = 0;
  SetOwner(s, h, Owner::Returning);
}

bool PlayerGrabs(Slot& s) {
  if (!PlayerInput::Grip(s.controller == OVRInput::Controller::LTouch ? 0 : 1)) return false;
  V3 handPos = s.hand->get_position();
  V3 a = s.tr->TransformPoint(s.baseLocal), b = s.tr->TransformPoint(s.tipLocal);
  return DistToSegment(handPos, a, b) <= settings.catchRadius;
}

void Land(Slot& s, int h) {
  V3 pos = s.tr->get_position();
  Q r = s.tr->get_rotation();
  V3 fwd = flat(rot(r, V3(0, 0, 1)));
  if (len(fwd) < 0.1f) fwd = flat(s.vel);
  if (len(fwd) < 0.1f) fwd = V3(0, 0, 1);
  V3 slide = mul(flat(s.vel), 0.08f);
  if (len(slide) > kMaxSlide) slide = mul(norm(slide), kMaxSlide);
  s.settleFromPos = pos;
  s.settleFromRot = r;
  s.settleToRot = look(norm(fwd));
  V3 to = add(pos, slide);
  to.y = settings.floorY + kLyingHeight - rot(s.settleToRot, s.baseLocal).y;
  s.settleToPos = to;
  s.settleT = 0;
  s.vel = s.angVel = V3(0, 0, 0);
  SetOwner(s, h, Owner::OnFloor);
}

void StepFlying(Slot& s, int h, float dt) {
  s.timer += dt;
  if (PlayerGrabs(s)) {
    return Arrive(s, h);
  }
  if (s.timer > settings.flightTimeout) {
    return BeginReturn(s, h);
  }
  s.vel.y -= settings.gravity * dt;
  V3 pos = add(s.tr->get_position(), mul(s.vel, dt));
  Q r = s.tr->get_rotation();
  float w = len(s.angVel);
  if (w > 1e-4f) r = qmul(Q::AngleAxis(w * dt * RAD, mul(s.angVel, 1.0f / w)), r);
  s.tr->SetPositionAndRotation(pos, r);
  if (s.vel.y <= 0) {
    float lowest = std::min(s.tr->TransformPoint(s.baseLocal).y, s.tr->TransformPoint(s.tipLocal).y);
    if (lowest <= settings.floorY + kLyingHeight) Land(s, h);
  }
}

void StepFloor(Slot& s, int h, float dt) {
  s.timer += dt;
  if (s.settleT < 1) {
    s.settleT = std::min(1.0f, s.settleT + dt / kSettleTime);
    float k = Smooth(s.settleT);
    s.tr->SetPositionAndRotation(lerp(s.settleFromPos, s.settleToPos, k), slerp(s.settleFromRot, s.settleToRot, k));
  }
  if (PlayerGrabs(s)) {
    return Arrive(s, h);
  }
  if (s.timer > settings.floorTimeout) {
    BeginReturn(s, h);
  }
}

void StepReturning(Slot& s, int h, float dt) {
  float d = std::max(0.01f, settings.returnDuration);
  s.retT += dt / d;
  if (s.retT >= 1) return Arrive(s, h);
  float k = Smooth(s.retT);
  s.tr->SetPositionAndRotation(lerp(s.retPos, HandTargetPos(s), k), slerp(s.retRot, HandTargetRot(s), k));
}

void StartCompanion(Slot& s, int h) {
  s.lastPos = s.tr->get_position();
  s.hasLastPose = true;
  s.sincePose = 0;
  SetOwner(s, h, Owner::Companion);
  ScoreGuard::SetCompanionPlaying(h, true);
}

void Unbind(Slot& s, int h) {
  if (IsOwned(s.owner)) {
    ScoreGuard::SetCompanionPlaying(h, false);
  }
  TsSuppress(s, h, false);
  s.saber.clear();
  s.tr.clear();
  s.hand.clear();
  s.owner = Owner::None;
  s.blockCut = 0;
  s.hasLastPose = false;
}

void Bind(Saber* saber) {
  if (!saber) return;
  int h = (int)saber->get_saberType().value__;
  if (!ValidHand(h)) return;
  Slot& s = slots[h];
  if (Alive(s) && s.saber.ptr() == saber) return;
  if (s.owner != Owner::None || s.tsSuppressed) Unbind(s, h);
  Transform* tr = saber->get_transform();
  Transform* parent = tr ? tr->get_parent().unsafePtr() : nullptr;
  if (!parent) return;
#if PALSABER_TRIICK_INTEROP
  {
    namespace TS = PalSaber::Interop::TriickSaber;
    if (TS::Available() && TS::Spinning((TS::Hand)h)) return;
  }
#endif
  s.saber = saber;
  s.tr = tr;
  s.hand = parent;
  s.localPos = tr->get_localPosition();
  s.localRot = tr->get_localRotation();
  auto bottom = saber->__cordl_internal_get__saberBladeBottomTransform();
  auto top = saber->__cordl_internal_get__saberBladeTopTransform();
  if (bottom && top) {
    s.baseLocal = tr->InverseTransformPoint(bottom->get_position());
    s.tipLocal = tr->InverseTransformPoint(top->get_position());
  }
  auto controller = parent->GetComponent<VRController*>();
  bool left = h == 0;
  if (controller) left = controller->get_node() == UnityEngine::XR::XRNode::LeftHand;
  s.controller = left ? OVRInput::Controller::LTouch : OVRInput::Controller::RTouch;
  s.owner = Owner::Player;
  s.blockCut = 0;
}

SafePtrUnity<Saber> modelInit[2];
SafePtrUnity<SaberManager> tsCheckedFor;
bool tsHazard = false;
int tsSkipped = 0;
float tsSkipSince = 0;
constexpr float kTsMaxSkip = 3.0f;

bool TsOldVisualOnly() {
#if PALSABER_TRIICK_INTEROP
  namespace TS = PalSaber::Interop::TriickSaber;
  if (!(TS::LoadedWithoutApi() || (TS::Available() && TS::ApiVersion() < 2))) return false;
  bool enabled = true, actual = false;
  if (std::string text; ReadUpTo(Paths::OtherConfig("TriickSaber"), 1u << 20, text) == Read::Ok) {
    rapidjson::Document doc;
    if (SafeJson::Parse(doc, text) && doc.IsObject()) {
      auto read = [&](const char* key, bool& out) {
        auto it = doc.FindMember(key);
        if (it != doc.MemberEnd() && it->value.IsBool()) out = it->value.GetBool();
      };
      read("Enable TriickSaber Mod", enabled);
      read("Perform Tricks on Actual Sabers", actual);
    }
  }
  return enabled && !actual;
#else
  return false;
#endif
}

bool TsCutHazard(SaberManager* mgr) {
  if (modelInit[0] && modelInit[1]) return false;
  if (!(tsCheckedFor && tsCheckedFor.ptr() == mgr)) {
    tsCheckedFor = mgr;
    tsHazard = TsOldVisualOnly();
    tsSkipped = 0;
    tsSkipSince = UnityEngine::Time::get_realtimeSinceStartup();
  }
  if (!tsHazard) return false;
  if (UnityEngine::Time::get_realtimeSinceStartup() - tsSkipSince > kTsMaxSkip) {
    if (tsSkipped >= 0) {
      ERROR("SaberControl: saber model missing after {:.0f} s: saber updates resumed with an unsupported "
            "TriickSaber version: cuts may not register. TriickSaber update required.", kTsMaxSkip);
      tsSkipped = -1;
    }
    return false;
  }
  if (tsSkipped++ % 600 == 0)
    WARN("SaberControl: saber update paused until both sabers are initialised (unsupported TriickSaber), {} "
         "frame(s) so far", tsSkipped);
  return true;
}

void PreUpdate(SaberManager* mgr) {
  if (!manager || manager.ptr() != mgr) manager = mgr;
  Bind(mgr->get_leftSaber().unsafePtr());
  Bind(mgr->get_rightSaber().unsafePtr());
  float dt = std::min(UnityEngine::Time::get_deltaTime(), 0.05f);
  for (int h = 0; h < 2; h++) {
    Slot& s = slots[h];
    if (s.owner == Owner::None) continue;
    if (!Alive(s)) {
      Unbind(s, h);
      continue;
    }
    if (IsOwned(s.owner) && !ScoreGuard::CompanionPlaying(h)) ScoreGuard::SetCompanionPlaying(h, true);
    if (dt <= 0) continue;
    switch (s.owner) {
      case Owner::Companion:
        s.sincePose += dt;
        if (s.sincePose > settings.companionTimeout) {
          BeginReturn(s, h);
        }
        break;
      case Owner::Flying: StepFlying(s, h, dt); break;
      case Owner::OnFloor: StepFloor(s, h, dt); break;
      case Owner::Returning: StepReturning(s, h, dt); break;
      default: break;
    }
  }
}

int passTotal = 0;
NoteData const* passSeen[8]{};
int passNext = 0;
float passLogAt = -99;

bool PassesThrough(Saber* saber, NoteController* note, bool allowBadCut) {
  if (!saber || !note) return false;
  int h = saber->get_saberType().value__;
  if (!ValidHand(h) || slots[h].owner != Owner::Companion || slots[1 - h].owner == Owner::Companion) return false;
  NoteData* data = note->get_noteData();
  if (!data || data->get_colorType().value__ != 1 - h) return false;
  if (!allowBadCut) return true;
  for (auto seen : passSeen)
    if (seen == data) return true;
  passSeen[passNext] = data;
  passNext = (passNext + 1) % 8;
  passTotal++;
  float now = UnityEngine::Time::get_realtimeSinceStartup();
  if (now - passLogAt >= 1) {
    passLogAt = now;
  }
  return true;
}

int bombTotal = 0;
void const* bombSeen[4]{};
int bombNext = 0;
bool BombPassesThrough(Saber* saber, void const* bomb) {
  if (!saber) return false;
  int h = saber->get_saberType().value__;
  if (!ValidHand(h) || slots[h].owner != Owner::Companion || slots[1 - h].owner == Owner::Companion) return false;
  for (auto seen : bombSeen)
    if (seen == bomb) return true;
  bombSeen[bombNext] = bomb, bombNext = (bombNext + 1) % 4;
  if (bombTotal++ < 3) ((void)0);
  return true;
}

void PassSongEvent(Song::Event e) {
  bool start = e == Song::Event::Started;
  if (!start && e != Song::Event::Finished && e != Song::Event::Failed && e != Song::Event::Quit) return;
  if (!start && passTotal > 0) ((void)0);
  if (!start && bombTotal > 0) ((void)0);
  passTotal = 0, bombTotal = 0;
  for (auto& seen : passSeen) seen = nullptr;
  for (auto& seen : bombSeen) seen = nullptr;
}

void PostUpdate() {
  for (auto& s : slots)
    if (s.blockCut > 0) s.blockCut--;
}
}

bool OneSaber() { return OneSaberMap(); }

const char* ToString(Owner o) {
  switch (o) {
    case Owner::None: return "None";
    case Owner::Player: return "Player";
    case Owner::Companion: return "Companion";
    case Owner::Flying: return "Flying";
    case Owner::OnFloor: return "OnFloor";
    case Owner::Returning: return "Returning";
  }
  return "?";
}

Settings& Config() { return settings; }

Owner State(int hand) {
  if (!ValidHand(hand)) return Owner::None;
  Slot& s = slots[hand];
  return Alive(s) ? s.owner : Owner::None;
}

bool Owned(int hand) { return IsOwned(State(hand)); }

const char* WhyNotTake(int hand, bool evenAsleep) {
  Owner owner = State(hand);
  if (owner == Owner::None) return "saber not found";
  if (owner != Owner::Player) return "not in the player's hand";
  const char* why = "an error while checking";
  Guard("SaberControl WhyNotTake", [&] {
    Slot& s = slots[hand];
    auto song = Song::Current();
    auto go = s.saber->get_gameObject();
    why = !song.active                                                  ? "no map running"
          : song.replay                                                 ? "a replay"
          : song.multiplayer                                            ? "multiplayer"
          : song.campaign                                               ? "a campaign mission"
          : !getPluginConfig().DisableSubmissionOnInterference.GetValue() && !ScoreGuard::IsHerRun() ? "\"Disable score submission when it interferes\" is off"
          : !go->get_activeSelf() && OneSaberMap()                      ? "one-saber map without this saber"
          : !go->get_activeSelf() && !evenAsleep                        ? "the game switched this saber off"
          : !evenAsleep && !go->get_activeInHierarchy() ? "the player's controller is inactive"
          : TsBlocksTaking(hand)                                        ? "held by TriickSaber: mid-trick or no API"
          : s.tr->get_parent().unsafePtr() != s.hand.ptr()              ? "not attached to the player's hand"
                                                                        : nullptr;
  });
  return why;
}

bool CanTake(int hand) { return !WhyNotTake(hand); }

bool Take(int hand, bool evenAsleep) {
  if (WhyNotTake(hand, evenAsleep)) return false;
  bool ok = false;
  Guard("SaberControl Take", [&] {
    Slot& s = slots[hand];
    ScoreGuard::Interfere();
    TsSuppress(s, hand, true);
    s.tr->SetParent(nullptr, true);
    if (auto go = s.saber->get_gameObject(); !go->get_activeSelf()) {
      go->SetActive(true);
    }
    StartCompanion(s, hand);
    ok = true;
  });
  if (!ok) Guard("SaberControl Take undo", [&] { SnapToHand(slots[hand], hand); });
  return ok;
}

bool CatchTriickThrow([[maybe_unused]] int hand) {
#if PALSABER_TRIICK_INTEROP
  namespace TS = PalSaber::Interop::TriickSaber;
  if (State(hand) != Owner::Player || !TS::Available()) return false;
  bool ok = false;
  Guard("SaberControl CatchTriickThrow", [&] {
    if (!TS::ClaimThrown((TS::Hand)hand)) return;
    Slot& s = slots[hand];
    s.tsSuppressed = true;
    s.owner = Owner::Companion;
    ScoreGuard::Interfere();
    if (s.tr->get_parent()) s.tr->SetParent(nullptr, true);
    s.owner = Owner::Player;
    StartCompanion(s, hand);
    ok = true;
  });
  return ok;
#else
  return false;
#endif
}

void SetPose(int hand, UnityEngine::Vector3 pos, UnityEngine::Quaternion rot) {
  if (State(hand) != Owner::Companion) return;
  Guard("SaberControl SetPose", [&] {
    Slot& s = slots[hand];
    if (s.hasLastPose && len(sub(pos, s.lastPos)) > settings.teleportDistance) s.blockCut = kBlockFramesAfterTeleport;
    s.lastPos = pos;
    s.hasLastPose = true;
    s.sincePose = 0;
    s.tr->SetPositionAndRotation(pos, rot);
  });
}

bool Throw(int hand, UnityEngine::Vector3 from, UnityEngine::Vector3 velocity, UnityEngine::Vector3 angularVelocity) {
  if (State(hand) != Owner::Companion) return false;
  bool ok = false;
  Guard("SaberControl Throw", [&] {
    Slot& s = slots[hand];
    if (s.hasLastPose && len(sub(from, s.lastPos)) > settings.teleportDistance) s.blockCut = kBlockFramesAfterTeleport;
    s.tr->set_position(from);
    s.vel = velocity;
    s.angVel = angularVelocity;
    SetOwner(s, hand, Owner::Flying);
    ok = true;
  });
  return ok;
}

void Release(int hand, bool instant) {
  if (!Owned(hand)) return;
  Guard("SaberControl Release", [&] {
    Slot& s = slots[hand];
    if (instant) SnapToHand(s, hand);
    else if (s.owner != Owner::Returning) BeginReturn(s, hand);
  });
}

void ReturnPaused(int hand, UnityEngine::Transform* yourHand, float realDt) {
  if (State(hand) != Owner::Returning) return;
  Guard("SaberControl ReturnPaused", [&] {
    Slot& s = slots[hand];
    s.retT += realDt / std::max(0.01f, settings.returnDuration);
    if (s.retT >= 1) return Arrive(s, hand);
    float k = Smooth(s.retT);
    s.tr->SetPositionAndRotation(lerp(s.retPos, yourHand ? V3(yourHand->get_position()) : HandTargetPos(s), k),
                                 slerp(s.retRot, yourHand ? Q(yourHand->get_rotation()) : HandTargetRot(s), k));
  });
}

void ReleaseAll() {
  for (int h = 0; h < 2; h++) {
    Guard("SaberControl ReleaseAll", [&] {
      Slot& s = slots[h];
      if (Alive(s)) {
        if (IsOwned(s.owner)) SnapToHand(s, h);
        TsSuppress(s, h, false);
      } else {
        Unbind(s, h);
      }
    });
  }
}

bool SaberPose(int hand, UnityEngine::Vector3* pos, UnityEngine::Quaternion* rot) {
  if (State(hand) == Owner::None) return false;
  bool ok = false;
  Guard("SaberControl SaberPose", [&] {
    Slot& s = slots[hand];
    if (pos) *pos = s.tr->get_position();
    if (rot) *rot = s.tr->get_rotation();
    ok = true;
  });
  return ok;
}

bool PlayerHandPose(int hand, UnityEngine::Vector3* pos, UnityEngine::Quaternion* rot) {
  if (State(hand) == Owner::None) return false;
  bool ok = false;
  Guard("SaberControl PlayerHandPose", [&] {
    Slot& s = slots[hand];
    if (pos) *pos = HandTargetPos(s);
    if (rot) *rot = HandTargetRot(s);
    ok = true;
  });
  return ok;
}

float BladeLength(int hand) {
  if (!ValidHand(hand)) return 1.0f;
  Slot& s = slots[hand];
  float l = len(sub(s.tipLocal, s.baseLocal));
  return l > 0.05f ? l : 1.0f;
}

int HeldInHand(int hand) {
  if (State(hand) == Owner::None) return -1;
  return slots[hand].controller == OVRInput::Controller::LTouch ? 0 : 1;
}

UnityEngine::Vector3 BallisticVelocity(UnityEngine::Vector3 from, UnityEngine::Vector3 to, float flightTime) {
  float t = std::max(0.05f, flightTime);
  V3 v = mul(sub(to, from), 1.0f / t);
  v.y += 0.5f * settings.gravity * t;
  return v;
}
}

namespace SC = PalSaber::SaberControl;

MAKE_HOOK_MATCH(PalSaber_SaberManagerUpdate, &SaberManager::Update, void, SaberManager* self) {
  bool skip = false;
  PalSaber::Guard("SaberControl TriickSaber guard", [&] { skip = SC::TsCutHazard(self); });
  if (skip) return;
  PalSaber::Guard("SaberControl update", [&] { SC::PreUpdate(self); });
  if (SC::tsHazard) {
    try {
      PalSaber_SaberManagerUpdate(self);
    } catch (Il2CppExceptionWrapper const&) {
      throw;
    } catch (...) {
      static int caught = 0;
      if (caught++ % 600 == 0) ERROR("SaberControl: exception in the cut check of an unsupported TriickSaber ({}x)", caught);
    }
  } else {
    PalSaber_SaberManagerUpdate(self);
  }
  SC::PostUpdate();
}

MAKE_HOOK_MATCH(PalSaber_NoteCutterCut, &NoteCutter::Cut, void, NoteCutter* self, Saber* saber) {
  if (saber) {
    for (auto& s : SC::slots) {
      if (s.owner != SC::Owner::None && SC::BlocksCutting(s) && s.saber && s.saber.ptr() == saber) return;
    }
  }
  PalSaber_NoteCutterCut(self, saber);
}

MAKE_HOOK_MATCH(PalSaber_NoteHandleCut, &GameNoteController::HandleCut, void, GameNoteController* self, Saber* saber,
                UnityEngine::Vector3 cutPoint, UnityEngine::Quaternion orientation, UnityEngine::Vector3 cutDirVec,
                bool allowBadCut) {
  bool pass = false;
  PalSaber::Guard("SaberControl note pass-through", [&] { pass = SC::PassesThrough(saber, self, allowBadCut); });
  if (!pass) PalSaber_NoteHandleCut(self, saber, cutPoint, orientation, cutDirVec, allowBadCut);
}
MAKE_HOOK_MATCH(PalSaber_LinkHandleCut, &BurstSliderGameNoteController::HandleCut, void, BurstSliderGameNoteController* self,
                Saber* saber, UnityEngine::Vector3 cutPoint, UnityEngine::Quaternion orientation,
                UnityEngine::Vector3 cutDirVec, bool allowBadCut) {
  bool pass = false;
  PalSaber::Guard("SaberControl link pass-through", [&] { pass = SC::PassesThrough(saber, self, allowBadCut); });
  if (!pass) PalSaber_LinkHandleCut(self, saber, cutPoint, orientation, cutDirVec, allowBadCut);
}

MAKE_HOOK_MATCH(PalSaber_BombHandleCut, &BombNoteController::HandleWasCutBySaber, void, BombNoteController* self, Saber* saber,
                UnityEngine::Vector3 cutPoint, UnityEngine::Quaternion orientation, UnityEngine::Vector3 cutDirVec) {
  bool pass = false;
  PalSaber::Guard("SaberControl bomb pass-through", [&] { pass = SC::BombPassesThrough(saber, self); });
  if (!pass) PalSaber_BombHandleCut(self, saber, cutPoint, orientation, cutDirVec);
}

MAKE_HOOK_MATCH(PalSaber_PlayHapticFeedback, &HapticFeedbackManager::PlayHapticFeedback, void, HapticFeedbackManager* self,
                UnityEngine::XR::XRNode node, Libraries::HM::HMLib::VR::HapticPresetSO* preset) {
  int hand = node == UnityEngine::XR::XRNode::LeftHand ? 0 : node == UnityEngine::XR::XRNode::RightHand ? 1 : -1;
  if (PalSaber::FreeHand::Free(hand) && !PalSaber::Song::Current().paused) return;
  PalSaber_PlayHapticFeedback(self, node, preset);
}

MAKE_HOOK_MATCH(PalSaber_SaberModelControllerInit, &SaberModelController::Init, void, SaberModelController* self,
                Transform* parent, Saber* saber, UnityEngine::Color trailTintColor) {
  PalSaber_SaberModelControllerInit(self, parent, saber, trailTintColor);
  PalSaber::Guard("SaberControl model init", [&] {
    if (!saber || !saber->get_transform()) return;
    int h = (int)saber->get_saberType().value__;
    if (h == 0 || h == 1) SC::modelInit[h] = saber;
  });
}

void PalSaber::SaberControl::InstallHooks() {
  PALSABER_INSTALL_HOOK(Logger, PalSaber_SaberManagerUpdate);
  PALSABER_INSTALL_HOOK(Logger, PalSaber_NoteCutterCut);
  PALSABER_INSTALL_HOOK(Logger, PalSaber_SaberModelControllerInit);
  PALSABER_INSTALL_HOOK(Logger, PalSaber_NoteHandleCut);
  PALSABER_INSTALL_HOOK(Logger, PalSaber_LinkHandleCut);
  PALSABER_INSTALL_HOOK(Logger, PalSaber_BombHandleCut);
  PALSABER_INSTALL_HOOK(Logger, PalSaber_PlayHapticFeedback);
  PalSaber::Song::Subscribe([](PalSaber::Song::Event e, int) { SC::PassSongEvent(e); });
}
