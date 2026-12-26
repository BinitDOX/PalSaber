#include "Npc/RpsHand.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "Core/Context.hpp"
#include "GlobalNamespace/VRController.hpp"
#include "Npc/HandHaptics.hpp"
#include "Npc/MenuHandles.hpp"
#include "Npc/PlayerHands.hpp"
#include "Npc/PropPaint.hpp"
#include "Npc/RpsPump.hpp"
#include "UnityEngine/Collider.hpp"
#include "UnityEngine/Color.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Material.hpp"
#include "UnityEngine/MeshRenderer.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/PrimitiveType.hpp"
#include "UnityEngine/Renderer.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/Transform.hpp"
#include "Utils/Guard.hpp"
#include "Utils/Math.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "bsml/shared/BSML/SharedCoroutineStarter.hpp"
#include "custom-types/shared/coroutine.hpp"
#include "logging.hpp"

namespace PalSaber::RpsHand {
using namespace M;
namespace {
constexpr float kPopIn = 0.12f, kPopOut = 0.16f;
constexpr float kFingerR = 0.0095f;
constexpr float kLen[4][3] = {{0.042f, 0.026f, 0.020f}, {0.046f, 0.028f, 0.021f}, {0.043f, 0.027f, 0.020f}, {0.034f, 0.021f, 0.018f}};
constexpr float kKnuckleX[4] = {0.030f, 0.010f, -0.010f, -0.030f};
constexpr float kThumbLen[2] = {0.036f, 0.030f};

struct Rig {
  SafePtrUnity<UnityEngine::GameObject> root;
  SafePtrUnity<UnityEngine::Transform> model, joints[4][3], thumb[2];
  float thumbSide = 1;
  bool shown = false;
  float t = 0;
  int shape = 0;
  std::vector<SafePtrUnity<UnityEngine::Renderer>> hidden;
} rigs[2];
SafePtrUnity<UnityEngine::Material> skin, cuff[2];
bool made = false;
float watchBeat = -1e9f;
float seen = -1;

float Now() { return UnityEngine::Time::get_realtimeSinceStartup(); }

UnityEngine::Transform* Part(UnityEngine::PrimitiveType type, UnityEngine::Material* m, UnityEngine::Transform* parent, V3 pos, Q turn, V3 size) {
  auto go = UnityEngine::GameObject::CreatePrimitive(type);
  go->set_name("Part");
  if (auto col = go->GetComponent<UnityEngine::Collider*>()) UnityEngine::Object::DestroyImmediate(col);
  if (m) go->GetComponent<UnityEngine::Renderer*>()->set_sharedMaterial(m);
  auto t = go->get_transform();
  t->SetParent(parent, false);
  t->set_localPosition(pos);
  t->set_localRotation(turn);
  t->set_localScale(size);
  return t.ptr();
}
UnityEngine::Transform* Pivot(UnityEngine::Transform* parent, V3 pos) {
  auto t = UnityEngine::GameObject::New_ctor("Joint")->get_transform();
  t->SetParent(parent, false);
  t->set_localPosition(pos);
  return t.ptr();
}
void Bone(UnityEngine::Transform* joint, float length, float r) {
  Part(UnityEngine::PrimitiveType::Capsule, skin.ptr(), joint, v3(0, 0, 0.5f * length), euler(90, 0, 0), v3(2 * r, 0.5f * length + r, 2 * r));
}

void Build(Rig& g, int hand) {
  g.thumbSide = hand == 1 ? -1.0f : 1.0f;
  float s = g.thumbSide;
  auto root = UnityEngine::GameObject::New_ctor(hand ? "PalSaberRpsHandRight" : "PalSaberRpsHandLeft");
  UnityEngine::Object::DontDestroyOnLoad(root);
  g.root = root;
  auto model = Pivot(root->get_transform().ptr(), v3(0, 0, 0));
  g.model = model;
  Part(UnityEngine::PrimitiveType::Cube, skin.ptr(), model, v3(0, 0, 0), euler(0, 0, 0), v3(0.082f, 0.028f, 0.085f));
  Part(UnityEngine::PrimitiveType::Sphere, skin.ptr(), model, v3(0, -0.006f, -0.03f), euler(0, 0, 0), v3(0.07f, 0.03f, 0.05f));
  Part(UnityEngine::PrimitiveType::Cylinder, cuff[hand].ptr(), model, v3(0, 0, -0.058f), euler(90, 0, 0), v3(0.072f, 0.013f, 0.052f));
  for (int f = 0; f < 4; f++) {
    float r = f == 3 ? kFingerR * 0.88f : kFingerR;
    auto j = Pivot(model, v3(s * kKnuckleX[f], 0.002f, 0.04f));
    for (int k = 0; k < 3; k++) {
      g.joints[f][k] = j;
      Bone(j, kLen[f][k], r);
      if (k < 2) j = Pivot(j, v3(0, 0, kLen[f][k]));
    }
  }
  auto t0 = Pivot(model, v3(s * 0.038f, -0.004f, -0.012f));
  g.thumb[0] = t0;
  Bone(t0, kThumbLen[0], 0.011f);
  auto t1 = Pivot(t0, v3(0, 0, kThumbLen[0]));
  g.thumb[1] = t1;
  Bone(t1, kThumbLen[1], 0.0105f);
  root->SetActive(false);
}

void Make() {
  if (made) return;
  made = true;
  Guard("RpsHand make", [] {
    skin = PropPaint::Make({1.0f, 0.84f, 0.74f, 1});
    cuff[0] = PropPaint::Make({0.86f, 0.22f, 0.28f, 1});
    cuff[1] = PropPaint::Make({0.22f, 0.48f, 0.96f, 1});
    for (int h : {0, 1}) Build(rigs[h], h);
  });
}

void Pose(Rig& g, int shape) {
  float s = g.thumbSide;
  constexpr float kFist[3] = {88, 100, 72};
  for (int f = 0; f < 4; f++) {
    bool out = shape == Rps::Paper || (shape == Rps::Scissors && f < 2);
    float spread = shape == Rps::Paper ? (f == 0 ? 7.0f : f == 1 ? 2.0f : f == 2 ? -3.0f : -9.0f) : shape == Rps::Scissors ? (f == 0 ? 11.0f : -9.0f) : 0;
    for (int k = 0; k < 3; k++) {
      if (!g.joints[f][k]) continue;
      float bend = out ? (shape == Rps::Paper ? 2.0f : 4.0f) : kFist[k];
      g.joints[f][k]->set_localRotation(euler(bend, k == 0 ? s * spread : 0, 0));
    }
  }
  bool flat = shape == Rps::Paper;
  if (g.thumb[0]) g.thumb[0]->set_localRotation(euler(flat ? 8.0f : 38.0f, s * (flat ? 42.0f : -55.0f), 0));
  if (g.thumb[1]) g.thumb[1]->set_localRotation(euler(flat ? 4.0f : 25.0f, flat ? 0 : s * -15.0f, 0));
}

UnityEngine::Transform* Controller(int hand) {
  PlayerHands::Update();
  auto c = PlayerHands::Get(hand);
  return c ? c->get_transform().ptr() : nullptr;
}

bool PartOfPointer(UnityEngine::Transform* t, UnityEngine::Transform* top) {
  for (; t && t != top; t = t->get_parent()) {
    std::string n = t->get_gameObject()->get_name();
    if (n.find("Laser") != std::string::npos || n.find("Cursor") != std::string::npos || n.find("Pointer") != std::string::npos) return true;
  }
  return false;
}

void Restore(Rig& g) {
  for (auto& r : g.hidden)
    if (r) r->set_enabled(true);
  g.hidden.clear();
  if (g.root && g.shown) g.root->SetActive(false);
  g.shown = false;
}

custom_types::Helpers::Coroutine Watch() {
  while (true) {
    watchBeat = Now();
    co_yield nullptr;
    if (!rigs[0].shown && !rigs[1].shown) break;
    if (Now() - seen > 0.4f || Context::Current() != GameContext::Menu) {
      WARN("RpsHand: companion update stopped or menu closed: controllers restored");
      Clear();
      break;
    }
  }
  watchBeat = -1e9f;
  co_return;
}
}

void Show(int hand, int shape) {
  if ((hand != 0 && hand != 1) || Context::Current() != GameContext::Menu) return;
  Make();
  Rig& g = rigs[hand];
  if (!g.root) return;
  Guard("RpsHand show", [&] {
    auto c = Controller(hand);
    if (!c) return;
    bool fresh = !g.shown;
    g.shown = true;
    if (fresh && !MenuHandles::Hers(hand)) {
      int layer = -1;
      for (auto r : c->GetComponentsInChildren<UnityEngine::MeshRenderer*>(false)) {
        if (!r || !r->get_enabled() || PartOfPointer(r->get_transform().ptr(), c)) continue;
        if (layer < 0) layer = r->get_gameObject()->get_layer();
        r->set_enabled(false);
        g.hidden.emplace_back(r);
      }
      if (layer >= 0)
        for (auto t : g.root->GetComponentsInChildren<UnityEngine::Transform*>(true)) t->get_gameObject()->set_layer(layer);
    }
    g.shape = std::clamp(shape, 0, 2), g.t = 0;
    Pose(g, g.shape);
    g.model->set_localScale(v3(0.01f, 0.01f, 0.01f));
    g.root->get_transform()->SetPositionAndRotation(c->get_position(), c->get_rotation());
    g.root->SetActive(true);
    seen = Now();
    HandHaptics::Tap(hand, false);
    if (Now() - watchBeat > 0.5f) {
      watchBeat = Now();
      BSML::SharedCoroutineStarter::StartCoroutine(Watch());
    }
  });
}

void LateUpdate(float dt) {
  seen = Now();
  for (int h : {0, 1}) {
    Rig& g = rigs[h];
    if (!g.shown) continue;
    Guard("RpsHand", [&] {
      g.t += dt;
      auto c = Controller(h);
      if (!c || g.t >= kShowFor) return Restore(g);
      float in = std::clamp(g.t / kPopIn, 0.0f, 1.0f), out = std::clamp((kShowFor - g.t) / kPopOut, 0.0f, 1.0f);
      float scale = std::min(smoothstep(in) * (1 + 0.12f * std::sin(PI * in)), smoothstep(out));
      g.model->set_localScale(v3(scale, scale, scale));
      Q turn = c->get_rotation();
      g.root->get_transform()->SetPositionAndRotation(add(V3(c->get_position()), rot(turn, v3(0, -0.01f, -0.02f))), turn);
    });
    if (g.shown && !g.root) Restore(g);
  }
}

void GiveBack(int hand) {
  if (hand != 0 && hand != 1) return;
  Rig& g = rigs[hand];
  if (g.shown || !g.hidden.empty()) Guard("RpsHand give back", [&] { Restore(g); });
}

bool Showing(int hand) { return (hand == 0 || hand == 1) && (rigs[hand].shown || !rigs[hand].hidden.empty()); }

void Clear() {
  for (auto& g : rigs)
    if (g.shown || !g.hidden.empty()) Guard("RpsHand clear", [&] { Restore(g); });
}
}
