#include "Npc/WaterBottle.hpp"
#include "Npc/PlayerInput.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "GlobalNamespace/OVRInput.hpp"
#include "GlobalNamespace/VRController.hpp"
#include "Npc/HandHaptics.hpp"
#include "Npc/PlayerHands.hpp"
#include "Npc/PropPaint.hpp"
#include "Npc/RpsPump.hpp"
#include "UnityEngine/Camera.hpp"
#include "UnityEngine/Collider.hpp"
#include "UnityEngine/Color.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Material.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/PrimitiveType.hpp"
#include "UnityEngine/Renderer.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/Transform.hpp"
#include "Utils/Guard.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "logging.hpp"

namespace PalSaber::WaterBottle {
using namespace M;
namespace {
constexpr float kHalf = 0.10f;
constexpr float kReach = 0.14f;
constexpr float kLying = 5.0f;
SafePtrUnity<UnityEngine::GameObject> bottle;
SafePtrUnity<UnityEngine::Transform> capT;
constexpr int kDrops = 40;
SafePtrUnity<UnityEngine::Transform> drop[kDrops];
V3 dropVel[kDrops]{};
bool dropOn[kDrops] = {};
int dropNext = 0;
float dropOwed = 0, floorAt = 0;
bool capOn = true, opened = false, poured = false, cappedSip = false, pouring = false;
int capHand = -1;
enum class Loose { None, Falling, Lying } capLoose = Loose::None;
V3 capAt{0, 0, 0}, capVel{0, 0, 0};
float capLying = 0, water = 1, cappedFor = 0;
bool pourDone = false;
SafePtrUnity<UnityEngine::Material> bodyMat, capMat, labelMat, waterMat;
bool made = false, shown = false;
float holdUntil = -1, offerUntil = -1;
int holder = -1;
bool nearHand[2] = {false, false}, gripWas[2] = {true, true};
bool taken = false, drank = false, dropped = false;
float drinkFor = 0, drinkCooldown = 0;
enum class Free { None, Falling, Lying } free_ = Free::None;
V3 freeAt{0, 0, 0}, freeVel{0, 0, 0}, handWas{0, 0, 0}, handVel{0, 0, 0};
Q freeTurn{0, 0, 0, 1};
float lyingFor = 0;
V3 at{0, 0, 0};
bool atKnown = false;

float Now() { return UnityEngine::Time::get_realtimeSinceStartup(); }

void Make() {
  if (made) return;
  made = true;
  Guard("WaterBottle make", [] {
    bodyMat = PropPaint::Make({0.55f, 0.80f, 1.0f, 1});
    capMat = PropPaint::Make({0.15f, 0.45f, 0.95f, 1});
    labelMat = PropPaint::Make({0.96f, 0.96f, 0.98f, 1});
    auto root = UnityEngine::GameObject::New_ctor("PalSaberWaterBottle");
    UnityEngine::Object::DontDestroyOnLoad(root);
    auto part = [&](UnityEngine::Material* m, V3 pos, V3 size) -> UnityEngine::Transform* {
      auto go = UnityEngine::GameObject::CreatePrimitive(UnityEngine::PrimitiveType::Cylinder);
      go->set_name("Part");
      if (auto col = go->GetComponent<UnityEngine::Collider*>()) UnityEngine::Object::DestroyImmediate(col);
      if (m) go->GetComponent<UnityEngine::Renderer*>()->set_sharedMaterial(m);
      auto t = go->get_transform();
      t->SetParent(root->get_transform(), false);
      t->set_localPosition(pos);
      t->set_localScale(size);
      return t.ptr();
    };
    part(bodyMat.ptr(), v3(0, -0.015f, 0), v3(0.065f, 0.075f, 0.065f));
    part(labelMat.ptr(), v3(0, -0.02f, 0), v3(0.067f, 0.025f, 0.067f));
    part(bodyMat.ptr(), v3(0, 0.07f, 0), v3(0.035f, 0.012f, 0.035f));
    capT = part(capMat.ptr(), v3(0, 0.09f, 0), v3(0.038f, 0.01f, 0.038f));
    root->SetActive(false);
    bottle = root;
    waterMat = PropPaint::Make({0.62f, 0.85f, 1.0f, 1});
    for (int i = 0; i < kDrops; i++) {
      auto go = UnityEngine::GameObject::CreatePrimitive(UnityEngine::PrimitiveType::Sphere);
      go->set_name("PalSaberWaterDrop");
      if (auto col = go->GetComponent<UnityEngine::Collider*>()) UnityEngine::Object::DestroyImmediate(col);
      go->GetComponent<UnityEngine::Renderer*>()->set_sharedMaterial(waterMat.ptr());
      UnityEngine::Object::DontDestroyOnLoad(go);
      go->get_transform()->set_localScale(v3(0.011f, 0.014f, 0.011f));
      go->SetActive(false);
      drop[i] = go->get_transform();
    }
  });
}

void Show(bool on) {
  if (!bottle) return;
  if (on != shown) bottle->SetActive(on);
  shown = on;
}
void Place(V3 pos, Q turn) {
  auto t = bottle->get_transform();
  t->SetPositionAndRotation(pos, turn);
  at = pos, atKnown = true;
}

void YourHead(V3& head, V3& fwd) {
  head = v3(0, 1.6f, 0), fwd = v3(0, 0, 1);
  if (auto main = UnityEngine::Camera::get_main()) {
    auto t = main->get_transform();
    head = t->get_position(), fwd = t->get_forward();
  }
}

void Refill() {
  for (int i = 0; i < kDrops; i++)
    if (dropOn[i] && drop[i]) drop[i]->get_gameObject()->SetActive(false), dropOn[i] = false;
  water = 1, capOn = true, capHand = -1, capLoose = Loose::None, pouring = false, cappedFor = 0;
  if (capT && bottle) {
    capT->SetParent(bottle->get_transform(), false);
    capT->set_localPosition(v3(0, 0.09f, 0)), capT->set_localRotation(Q(0, 0, 0, 1));
    capT->get_gameObject()->SetActive(true);
  }
}
void CapOff(int hand, V3 vel) {
  if (!capOn || !capT) return;
  capOn = false, opened = true, capHand = hand, capAt = capT->get_position(), capVel = vel, capLying = 0;
  capLoose = hand < 0 ? Loose::Falling : Loose::None;
  capT->SetParent(nullptr, true);
}
void CapLoose(float dt) {
  if (capOn || !capT) return;
  if (capHand >= 0) return;
  if (capLoose == Loose::Falling) {
    capVel.y -= 9.81f * dt;
    capAt = add(capAt, mul(capVel, dt));
    if (capAt.y <= floorAt + 0.01f) capAt.y = floorAt + 0.01f, capLoose = Loose::Lying;
  }
  if (capLoose == Loose::Lying && (capLying += dt) > kLying) capLoose = Loose::None, capT->get_gameObject()->SetActive(false);
  if (capLoose != Loose::None) capT->set_position(capAt);
}
void Drops(V3 from, V3 dir, bool on, float dt) {
  if (on && water > 0) {
    dropOwed += dt * 55;
    water = std::max(0.0f, water - dt * 0.12f);
    for (; dropOwed >= 1; dropOwed -= 1) {
      int i = dropNext;
      dropNext = (dropNext + 1) % kDrops;
      if (!drop[i]) continue;
      float j = 0.04f * (dropOwed - std::floor(dropOwed) - 0.5f);
      dropVel[i] = add(add(mul(dir, 0.55f), mul(handVel, 0.6f)), v3(j, 0, -j));
      drop[i]->set_position(from);
      if (!dropOn[i]) drop[i]->get_gameObject()->SetActive(true), dropOn[i] = true;
    }
  } else {
    dropOwed = 0;
  }
  for (int i = 0; i < kDrops; i++) {
    if (!dropOn[i] || !drop[i]) continue;
    dropVel[i].y -= 9.81f * dt;
    V3 p = add(V3(drop[i]->get_position()), mul(dropVel[i], dt));
    if (p.y < floorAt) {
      drop[i]->get_gameObject()->SetActive(false), dropOn[i] = false;
      continue;
    }
    drop[i]->set_position(p);
  }
}

void LetGo(char const* why) {
  if (holder < 0) return;
  holder = -1;
  if (capHand >= 0 && capT) capHand = -1, capLoose = Loose::Falling, capVel = v3(0, 0, 0), capAt = capT->get_position();
  dropped = true;
  free_ = Free::Falling, freeAt = at, freeVel = handVel, lyingFor = 0;
  if (len(freeVel) > 4) freeVel = mul(norm(freeVel), 4);
}

void Yours(float dt) {
  bool offered = Now() < offerUntil && shown && atKnown;
  nearHand[0] = nearHand[1] = false;
  if (!offered && holder < 0) return;
  PlayerHands::Update();
  for (int h : {0, 1}) {
    auto c = PlayerHands::Get(h);
    if (!c) {
      if (holder == h) LetGo("controller lost");
      continue;
    }
    auto ctrl = h ? GlobalNamespace::OVRInput::Controller::RTouch : GlobalNamespace::OVRInput::Controller::LTouch;
    bool grip = PlayerInput::Grip(h);
    bool gripNew = grip && !gripWas[h];
    gripWas[h] = grip;
    auto t = c->get_transform();
    V3 hand = t->get_position();
    if (holder >= 0 && h != holder) {
      if (capOn && gripNew && capT && len(sub(hand, V3(capT->get_position()))) < 0.09f) {
        CapOff(h, v3(0, 0, 0));
        HandHaptics::Tap(h, false);
      } else if (capHand == h && !grip) {
        capHand = -1, capLoose = Loose::Falling, capVel = v3(0, 0, 0), capAt = capT->get_position();
      } else if (capHand == h && capT) {
        capT->SetPositionAndRotation(add(hand, rot(t->get_rotation(), v3(0, 0, 0.035f))), t->get_rotation());
      }
      continue;
    }
    if (holder < 0) {
      float d = len(sub(hand, at));
      nearHand[h] = d < kReach * 1.6f;
      if (offered && gripNew && d < kReach) {
        holder = h, taken = true, handWas = hand, handVel = v3(0, 0, 0), drinkFor = 0;
        HandHaptics::Tap(h, false);
      }
      continue;
    }
    if (h != holder) continue;
    nearHand[h] = true;
    if (dt > 0) handVel = lerp(handVel, mul(sub(hand, handWas), 1 / dt), std::min(1.0f, dt / 0.05f));
    handWas = hand;
    if (!grip) {
      LetGo("released");
      continue;
    }
    Q turn = t->get_rotation();
    V3 up = norm(rot(turn, v3(0, 0, 1)));
    V3 pos = add(hand, mul(up, 0.05f));
    Place(pos, qmul(turn, Q::AngleAxis(90, v3(1, 0, 0))));
    V3 head, look;
    YourHead(head, look);
    V3 mouth = add(add(head, v3(0, -0.08f, 0)), mul(norm(flat(look)), 0.06f));
    V3 cap = add(pos, mul(up, kHalf));
    bool atMouth = len(sub(cap, mouth)) < 0.12f && up.y < 0.3f;
    if (capOn && GlobalNamespace::OVRInput::GetDown(GlobalNamespace::OVRInput::Button::PrimaryIndexTrigger, ctrl))
      CapOff(-1, add(mul(up, 1.2f), v3(0, 0.8f, 0))), HandHaptics::Tap(holder, false);
    bool sipping = atMouth && !capOn && water > 0;
    drinkCooldown -= dt;
    drinkFor = sipping ? drinkFor + dt : std::max(0.0f, drinkFor - dt);
    if (drinkFor > 0.7f && drinkCooldown <= 0) {
      drank = true, drinkCooldown = 4, drinkFor = 0, water = std::max(0.0f, water - 0.1f);
      HandHaptics::Tap(holder, false);
    }
    cappedFor = atMouth && capOn ? cappedFor + dt : 0;
    if (cappedFor > 0.8f) cappedFor = -9, cappedSip = true, ((void)0);
    bool pour = !capOn && !atMouth && up.y < -0.15f && water > 0;
    if (pour && !pouring) poured = true, ((void)0);
    pouring = pour;
    Drops(add(cap, mul(up, 0.01f)), up, pour, dt);
    pourDone = true;
  }
}

void Loose(float floorY, float dt) {
  if (free_ == Free::None) return;
  if (free_ == Free::Falling) {
    freeVel.y -= 9.81f * dt;
    freeAt = add(freeAt, mul(freeVel, dt));
    if (freeAt.y <= floorY + 0.033f) {
      freeAt.y = floorY + 0.033f;
      free_ = Free::Lying;
      V3 along = len(flat(freeVel)) > 0.05f ? norm(flat(freeVel)) : v3(1, 0, 0);
      freeTurn = Q::FromToRotation(v3(0, 1, 0), along);
    }
  }
  if (free_ == Free::Lying && (lyingFor += dt) > kLying) {
    free_ = Free::None;
    Show(false);
    return;
  }
  Show(true);
  Place(freeAt, free_ == Free::Lying ? freeTurn : Q::FromToRotation(v3(0, 1, 0), norm(add(v3(0, 1, 0), mul(freeVel, 0.1f)))));
}
}

void Hold() {
  holdUntil = Now() + 0.25f;
  Make();
}
bool InHerHand() { return shown && holder < 0 && free_ == Free::None; }
bool Position(V3& out) {
  out = at;
  return shown && atKnown;
}
void Offer() {
  if (Now() >= offerUntil) {
    if (holder < 0) taken = false, Refill();
    drank = dropped = opened = poured = cappedSip = false;
    gripWas[0] = gripWas[1] = true;
  }
  offerUntil = Now() + 0.3f;
}
int Holder() { return holder; }
bool Near(int h) { return h >= 0 && h < 2 && (holder == h || nearHand[h]); }
bool Taken() { return taken; }
bool Drank() { return std::exchange(drank, false); }
bool Dropped() { return std::exchange(dropped, false); }
bool Opened() { return std::exchange(opened, false); }
bool Poured() { return std::exchange(poured, false); }
bool SipWithCapOn() { return std::exchange(cappedSip, false); }
void Clear() {
  bool leftOut = !capOn && capT && capT->get_gameObject()->get_activeSelf();
  for (int i = 0; i < kDrops && !leftOut; i++) leftOut = dropOn[i];
  if (!shown && holder < 0 && free_ == Free::None && holdUntil < 0 && !leftOut) return;
  holder = -1, free_ = Free::None, holdUntil = offerUntil = -1, taken = drank = dropped = opened = poured = cappedSip = false;
  nearHand[0] = nearHand[1] = false;
  Refill();
  Show(false);
}

void LateUpdate(Body& body, float floorY, bool handsBusy, float dt) {
  if (!made) return;
  Guard("WaterBottle", [&] {
    floorAt = floorY, pourDone = false;
    Yours(dt);
    if (!pourDone) Drops(v3(0, 0, 0), v3(0, -1, 0), false, dt);
    CapLoose(dt);
    if (holder >= 0) return Show(true);
    if (free_ != Free::None) return Loose(floorY, dt);
    V3 wrist;
    Q f;
    float palm = 0;
    bool hold = Now() < holdUntil && !handsBusy && body.HandFrame(true, wrist, f, palm);
    if (!hold) {
      atKnown = false;
      return Show(false);
    }
    body.HandShape(true, Rps::Rock, 1);
    V3 up = norm(rot(f, v3(0, 1, 0.25f)));
    V3 grip = add(wrist, rot(f, v3(-0.03f, 0.0f, palm * 0.75f)));
    V3 across = norm(rot(f, v3(1, 0, 0)));
    Place(add(grip, mul(up, 0.03f)), qmul(Q::LookRotation(up, across), Q::AngleAxis(90, v3(1, 0, 0))));
    Show(true);
  });
}
}
