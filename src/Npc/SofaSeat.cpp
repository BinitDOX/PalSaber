#include "Npc/SofaSeat.hpp"

#include <algorithm>
#include <vector>

#include "Config.hpp"
#include "Core/Context.hpp"
#include "Core/Journal.hpp"
#include "Core/Song.hpp"
#include "GlobalNamespace/GameScenesManager.hpp"
#include "GlobalNamespace/VRCenterAdjust.hpp"
#include "GlobalNamespace/VRController.hpp"
#include "HMUI/FlowCoordinator.hpp"
#include "HMUI/ViewController.hpp"
#include "Npc/ChristmasTree.hpp"
#include "Npc/HandHaptics.hpp"
#include "Npc/MenuLaser.hpp"
#include "Npc/Photos.hpp"
#include "Npc/PlayerHands.hpp"
#include "System/Action.hpp"
#include "System/Action_1.hpp"
#include "UnityEngine/Camera.hpp"
#include "UnityEngine/Collider.hpp"
#include "UnityEngine/Color.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/HideFlags.hpp"
#include "UnityEngine/Material.hpp"
#include "UnityEngine/Mesh.hpp"
#include "UnityEngine/MeshFilter.hpp"
#include "UnityEngine/MeshRenderer.hpp"
#include "UnityEngine/MonoBehaviour.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/PrimitiveType.hpp"
#include "UnityEngine/Renderer.hpp"
#include "UnityEngine/Rendering/ShadowCastingMode.hpp"
#include "UnityEngine/Shader.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/Transform.hpp"
#include "UnityEngine/Vector3.hpp"
#include "Utils/Guard.hpp"
#include "beatsaber-hook/shared/utils/hooking.hpp"
#include "beatsaber-hook/shared/utils/il2cpp-functions.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "custom-types/shared/macros.hpp"
#include "logging.hpp"
#include "Utils/SafeHook.hpp"

DECLARE_CLASS_CODEGEN(PalSaber, SofaSeatKeeper, UnityEngine::MonoBehaviour) {
  DECLARE_INSTANCE_METHOD(void, Update);
  DECLARE_INSTANCE_METHOD(void, OnApplicationPause, bool paused);
};
DEFINE_TYPE(PalSaber, SofaSeatKeeper);

namespace PalSaber::SofaSeat {
using namespace M;
using UnityEngine::GameObject;
namespace {
constexpr float kBlinkOut = 0.12f, kBlinkIn = 0.2f;
constexpr float kTrigger = 0.75f, kRelease = 0.35f;

SafePtrUnity<GameObject> keeperGo, sofa, marker, blinkGo;
SafePtrUnity<GlobalNamespace::VRCenterAdjust> rig;
SafePtrUnity<UnityEngine::Material> blinkMat;
struct Lit {
  SafePtrUnity<UnityEngine::Material> mat;
  UnityEngine::Color base{1, 1, 1, 1};
};
std::vector<Lit> lit;
float glow = 0;
bool active = false;
bool selfRestore = false;
V3 base{0, 0, 0};
float floorY = 0;
V3 seat{0, 0, 0};
bool triggerWas[2] = {true, true};
float cooldown = 0, findTimer = 0;
int blink = 0;
float blinkT = 0;
bool blinkToSofa = false;

float Dt() { return std::min(UnityEngine::Time::get_unscaledDeltaTime(), 0.1f); }

GlobalNamespace::VRCenterAdjust* FindRig() {
  auto cam = UnityEngine::Camera::get_main();
  if (!cam) return nullptr;
  for (auto t = cam->get_transform(); t; t = t->get_parent())
    if (auto r = t->GetComponent<GlobalNamespace::VRCenterAdjust*>()) return r;
  return nullptr;
}
float YawOf(V3 forward) { return std::atan2(forward.x, forward.z) * RAD; }

void SetGlow(float w) {
  if (std::fabs(w - glow) < 0.004f && (w == 0) == (glow == 0)) return;
  glow = w;
  for (auto& l : lit) {
    if (!l.mat) continue;
    float k = 1 + 0.28f * w;
    l.mat->set_color({std::min(1.0f, l.base.r * k + 0.04f * w), std::min(1.0f, l.base.g * k + 0.04f * w), std::min(1.0f, l.base.b * k + 0.05f * w), l.base.a});
  }
}
void FindSofa() {
  if (sofa) return;
  if ((findTimer -= Dt()) > 0) return;
  findTimer = 2;
  auto s = GameObject::Find("PalSaberSofa");
  if (!s) return;
  sofa = s;
  lit.clear();
  for (auto r : s->GetComponentsInChildren<UnityEngine::Renderer*>(true)) {
    auto m = r->get_material();
    if (!m || !m->HasProperty("_Color")) continue;
    Lit l;
    l.mat = m, l.base = m->get_color();
    lit.push_back(l);
  }
  glow = 0;
}

UnityEngine::Material* Plain(UnityEngine::Color c, char const* const* names, int n) {
  for (int i = 0; i < n; i++) {
    auto s = UnityEngine::Shader::Find(names[i]);
    if (!s) continue;
    auto m = UnityEngine::Material::New_ctor(s);
    m->set_color(c);
    UnityEngine::Object::DontDestroyOnLoad(m);
    return m;
  }
  return nullptr;
}
GameObject* Piece(UnityEngine::PrimitiveType type, char const* name, UnityEngine::Transform* parent, UnityEngine::Material* mat) {
  auto go = GameObject::CreatePrimitive(type);
  if (auto c = go->GetComponent<UnityEngine::Collider*>()) UnityEngine::Object::DestroyImmediate(c);
  go->set_name(name);
  if (parent) go->get_transform()->SetParent(parent, false);
  if (mat) go->GetComponent<UnityEngine::Renderer*>()->set_sharedMaterial(mat);
  return go;
}
SafePtrUnity<UnityEngine::Material> ringMat, glowMat;
constexpr float kGlowHigh = 0.28f, kGlowAlpha = 0.34f;
float ringGlow = 0;
constexpr float kRingR = 0.35f, kRingG = 0.95f, kRingB = 0.9f;
void AddGlow(UnityEngine::Transform* parent, float radius) {
  static char const* const kSoft[] = {"Sprites/Default"};
  auto mat = Plain({1, 1, 1, 1}, kSoft, 1);
  if (!mat) return WARN("Sofa seat: marker glow shader unavailable: ring only");
  constexpr int kRound = 48, kRows = 6;
  ArrayW<UnityEngine::Vector3> at((kRound + 1) * kRows);
  ArrayW<UnityEngine::Color> colour((kRound + 1) * kRows);
  ArrayW<int> tri(kRound * (kRows - 1) * 6);
  int k = 0;
  for (int y = 0; y < kRows; y++)
    for (int i = 0; i <= kRound; i++) {
      float up = (float)y / (kRows - 1), a = i * 2 * PI / kRound;
      int v = y * (kRound + 1) + i;
      at[v] = v3(std::sin(a) * radius, 0.009f + up * kGlowHigh, std::cos(a) * radius);
      colour[v] = {kRingR, kRingG, kRingB, kGlowAlpha * (1 - up) * (1 - up)};
      if (y + 1 == kRows || i == kRound) continue;
      for (int c : {v, v + kRound + 1, v + 1, v + 1, v + kRound + 1, v + kRound + 2}) tri[k++] = c;
    }
  auto mesh = UnityEngine::Mesh::New_ctor();
  mesh->set_hideFlags(UnityEngine::HideFlags::DontUnloadUnusedAsset);
  mesh->set_vertices(at);
  mesh->set_colors(colour);
  mesh->SetTriangles(tri, 0);
  mesh->RecalculateBounds();
  auto go = GameObject::New_ctor("Glow");
  go->get_transform()->SetParent(parent, false);
  go->AddComponent<UnityEngine::MeshFilter*>()->set_sharedMesh(mesh);
  auto r = go->AddComponent<UnityEngine::MeshRenderer*>();
  r->set_sharedMaterial(mat);
  r->set_shadowCastingMode(UnityEngine::Rendering::ShadowCastingMode::Off);
  r->set_receiveShadows(false);
  glowMat = mat;
}
void ShowMarker(bool on) {
  if (on && !marker) {
    static char const* const kNames[] = {"Standard", "Legacy Shaders/Diffuse"};
    auto ring = Plain({kRingR, kRingG, kRingB, 0}, kNames, 2);
    auto go = GameObject::New_ctor("PalSaberBaseMarker");
    UnityEngine::Object::DontDestroyOnLoad(go);
    constexpr int kParts = 32;
    constexpr float kR = 0.4f;
    for (int i = 0; i < kParts; i++) {
      float a = i * 2 * PI / kParts;
      auto t = Piece(UnityEngine::PrimitiveType::Cube, "Ring", go->get_transform(), ring)->get_transform();
      t->set_localPosition(v3(std::sin(a) * kR, 0.007f, std::cos(a) * kR));
      t->set_localRotation(euler(0, a * RAD, 0));
      t->set_localScale(v3(2 * PI * kR / kParts * 1.08f, 0.004f, 0.03f));
    }
    AddGlow(go->get_transform(), kR);
    ringMat = ring, ringGlow = 0;
    marker = go;
  }
  if (!marker) return;
  if (on) marker->get_transform()->set_position(v3(base.x, floorY, base.z));
  if (marker->get_activeSelf() != on) marker->SetActive(on);
}
void RingGlow(float w) {
  if (!ringMat || (std::fabs(w - ringGlow) < 0.004f && (w == 0) == (ringGlow == 0))) return;
  ringGlow = w;
  float k = 1 + 0.35f * w;
  if (glowMat) glowMat->set_color({1, 1, 1, 1 + 0.6f * w});
  ringMat->set_color({std::min(1.0f, kRingR * k + 0.12f * w), std::min(1.0f, kRingG * k + 0.05f * w), std::min(1.0f, kRingB * k + 0.05f * w), 0});
}

void SetDark(float a) {
  if (a <= 0.001f) {
    if (blinkGo && blinkGo->get_activeSelf()) blinkGo->SetActive(false);
    return;
  }
  auto cam = UnityEngine::Camera::get_main();
  if (!cam) return;
  if (!blinkMat) {
    static char const* const kNames[] = {"Sprites/Default", "Legacy Shaders/Particles/Alpha Blended"};
    blinkMat = Plain({0, 0, 0, 1}, kNames, 2);
    if (blinkMat) blinkMat->set_renderQueue(4000);
  }
  if (!blinkMat) return;
  if (!blinkGo || blinkGo->get_transform()->get_parent() != cam->get_transform()) {
    if (blinkGo) UnityEngine::Object::Destroy(blinkGo.ptr());
    auto q = Piece(UnityEngine::PrimitiveType::Quad, "PalSaberBlink", cam->get_transform(), blinkMat.ptr());
    float at = std::max(0.06f, cam->get_nearClipPlane() + 0.02f);
    q->get_transform()->set_localPosition(v3(0, 0, at));
    q->get_transform()->set_localScale(v3(at * 9, at * 9, 1));
    blinkGo = q;
  }
  blinkMat->set_color({0, 0, 0, std::clamp(a, 0.0f, 1.0f)});
  if (!blinkGo->get_activeSelf()) blinkGo->SetActive(true);
}

bool GoToSofa() {
  if (Context::Current() != GameContext::Menu || Song::Current().active || !getPluginConfig().Enabled.GetValue()) return false;
  if (!sofa || !sofa->get_activeInHierarchy()) return false;
  auto r = FindRig();
  if (!r || !sofa) return false;
  V3 head, fwd;
  Photos::YourHead(head, fwd);
  auto t = r->get_transform();
  V3 rigPos = t->get_position();
  Q rigRot = t->get_rotation();
  V3 sp = sofa->get_transform()->get_position();
  float syaw = sofa->get_transform()->get_eulerAngles().y;
  V3 target = FromSofa(sp, syaw, kSeatX, 0, kSeatZ);
  Pose2 now{rigPos.x, rigPos.z, 0};
  Pose2 moved = MoveRig(now, head.x, head.z, YawOf(fwd), target.x, target.z, syaw);
  floorY = 0, seat = flat(target);
  t->set_position(v3(moved.x, rigPos.y, moved.z));
  t->set_rotation(qmul(Q::AngleAxis(moved.yaw, v3(0, 1, 0)), rigRot));
  rig = r, active = true;
  ShowMarker(true);
  Journal::Event("teleport", {Journal::F("to", "sofa"), Journal::F("from_x", head.x), Journal::F("from_z", head.z)});
  return true;
}

void Back(char const* why, bool journal) {
  if (!active) return;
  active = false;
  ShowMarker(false);
  if (rig) {
    selfRestore = true;
    Guard("Sofa seat restore", [&] { rig->SetRoomTransformOffset(); });
    selfRestore = false;
  }
  rig = nullptr;
  if (journal) Journal::Event("teleport", {Journal::F("to", "base"), Journal::F("why", why)});
}

bool Ray(int h, V3& o, V3& d, float& trigger) {
  auto k = PlayerHands::Get(h);
  if (!k) return false;
  if (Photos::Holder() == h) return false;
  auto view = k->__cordl_internal_get__viewAnchorTransform();
  o = view ? V3(view->get_position()) : V3(k->get_position());
  d = norm(view ? V3(view->get_forward()) : V3(k->get_forward()));
  trigger = k->get_triggerValue();
  return true;
}

void Step() {
  float dt = Dt();
  cooldown = std::max(0.0f, cooldown - dt);
  bool menu = Context::Current() == GameContext::Menu && !Song::Current().active;
  if (active) {
    if (!menu) return Back("not in the menu", true);
    if (!getPluginConfig().Enabled.GetValue()) return Back("switched off", true);
    if (!rig || !rig->get_isActiveAndEnabled()) return Back("room object missing", true);
    V3 head, fwd;
    Photos::YourHead(head, fwd);
    if (len(sub(flat(head), seat)) > 2.5f) return Back("player far from the seat", true);
  }
  if (blink) {
    blinkT += dt;
    if (blinkT > 1.0f) {
      blink = 0, SetDark(0);
      return;
    }
    if (blink == 1) {
      SetDark(blinkT / kBlinkOut);
      if (blinkT >= kBlinkOut) {
        blink = 2, blinkT = 0;
        if (blinkToSofa) {
          if (!active && !GoToSofa()) ((void)0);
        } else {
          Back("player pointed at the play position", true);
        }
      }
    } else {
      SetDark(1 - blinkT / kBlinkIn);
      if (blinkT >= kBlinkIn) blink = 0, SetDark(0);
    }
    return;
  }
  FindSofa();
  bool free = menu && getPluginConfig().Enabled.GetValue() && !MenuLaser::PointersTaken() && cooldown <= 0;
  float want = 0, wantRing = 0;
  if (free) {
    PlayerHands::Update();
    for (int h : {0, 1}) {
      V3 o, d;
      float trig;
      if (!Ray(h, o, d, trig)) {
        triggerWas[h] = true;
        continue;
      }
      bool pressed = trig > kTrigger && !triggerWas[h];
      if (trig > kTrigger) triggerWas[h] = true;
      else if (trig < kRelease) triggerWas[h] = false;
      float hit = -1;
      if (!active && sofa && sofa->get_activeInHierarchy())
        hit = RaySofa(o, d, sofa->get_transform()->get_position(), sofa->get_transform()->get_eulerAngles().y);
      else if (active)
        hit = RayBase(o, d, base, floorY, 0.48f);
      if (hit < 0 || hit > 8) continue;
      if (!active && ChristmasTree::PointedAt(o, d)) continue;
      if (!active) want = 1;
      else wantRing = 1;
      if (pressed && MenuLaser::ModalOpen()) continue;
      if (pressed) {
        blink = 1, blinkT = 0, blinkToSofa = !active, cooldown = 1.2f;
        HandHaptics::Tap(h, true);
        break;
      }
    }
  } else {
    triggerWas[0] = triggerWas[1] = true;
  }
  auto ease = [&](float v, float to) { v += (to - v) * std::min(1.0f, dt * 10); return std::fabs(to - v) < 0.01f ? to : v; };
  SetGlow(ease(glow, want));
  RingGlow(ease(ringGlow, wantRing));
}
}

bool Active() { return active; }
bool Busy() { return !selfRestore && (active || blink != 0); }
void Restore(char const* why) {
  if (blink) blink = 0, SetDark(0);
  Back(why, true);
}

}

namespace SS = PalSaber::SofaSeat;
MAKE_HOOK_MATCH(PalSaber_SofaPush, &GlobalNamespace::GameScenesManager::PushScenes, void, GlobalNamespace::GameScenesManager* self,
                GlobalNamespace::ScenesTransitionSetupDataSO* data, float minDuration, System::Action* after, System::Action_1<Zenject::DiContainer*>* finish) {
  if (SS::Busy()) PalSaber::Guard("Sofa seat push", [] { SS::Restore("a scene change"); });
  PalSaber_SofaPush(self, data, minDuration, after, finish);
}
MAKE_HOOK_MATCH(PalSaber_SofaReplace, &GlobalNamespace::GameScenesManager::ReplaceScenes, void, GlobalNamespace::GameScenesManager* self,
                GlobalNamespace::ScenesTransitionSetupDataSO* data, ArrayW<System::Collections::IEnumerator*, Array<System::Collections::IEnumerator*>*> before,
                float minDuration, System::Action* after, System::Action_1<Zenject::DiContainer*>* finish) {
  if (SS::Busy()) PalSaber::Guard("Sofa seat replace", [] { SS::Restore("a scene change"); });
  PalSaber_SofaReplace(self, data, before, minDuration, after, finish);
}
MAKE_HOOK_MATCH(PalSaber_SofaClear, &GlobalNamespace::GameScenesManager::ClearAndOpenScenes, void, GlobalNamespace::GameScenesManager* self,
                GlobalNamespace::ScenesTransitionSetupDataSO* data, float minDuration, System::Action* after, System::Action_1<Zenject::DiContainer*>* finish,
                bool unloadAll) {
  if (SS::Busy()) PalSaber::Guard("Sofa seat clear", [] { SS::Restore("a scene change"); });
  PalSaber_SofaClear(self, data, minDuration, after, finish, unloadAll);
}
MAKE_HOOK_MATCH(PalSaber_SofaPresent, &HMUI::FlowCoordinator::PresentFlowCoordinator, void, HMUI::FlowCoordinator* self, HMUI::FlowCoordinator* child,
                System::Action* finished, HMUI::ViewController::AnimationDirection direction, bool immediately, bool replaceTop) {
  if (SS::Busy() && child)
    PalSaber::Guard("Sofa seat settings", [&] {
      char const* name = il2cpp_functions::class_get_name(il2cpp_functions::object_get_class(reinterpret_cast<Il2CppObject*>(child)));
      std::string n = name ? name : "";
      if (n.find("Settings") != std::string::npos || n.find("PalSaber") != std::string::npos) SS::Restore("a settings screen");
    });
  PalSaber_SofaPresent(self, child, finished, direction, immediately, replaceTop);
}
MAKE_HOOK_MATCH(PalSaber_SofaRoomOffset, &GlobalNamespace::VRCenterAdjust::SetRoomTransformOffset, void, GlobalNamespace::VRCenterAdjust* self) {
  PalSaber_SofaRoomOffset(self);
  if (SS::Busy()) PalSaber::Guard("Sofa seat room", [] { SS::Restore("room offset set by the game"); });
}

namespace PalSaber::SofaSeat {
void Install() {
  PALSABER_INSTALL_HOOK(Logger, PalSaber_SofaPush);
  PALSABER_INSTALL_HOOK(Logger, PalSaber_SofaReplace);
  PALSABER_INSTALL_HOOK(Logger, PalSaber_SofaClear);
  PALSABER_INSTALL_HOOK(Logger, PalSaber_SofaPresent);
  PALSABER_INSTALL_HOOK(Logger, PalSaber_SofaRoomOffset);
  Context::Subscribe([](GameContext, GameContext now) {
    Guard("Sofa seat context", [&] {
      if (now != GameContext::Menu) Restore("left the menu");
      if (now == GameContext::Menu && !keeperGo) {
        auto go = GameObject::New_ctor("PalSaberSofaSeatKeeper");
        UnityEngine::Object::DontDestroyOnLoad(go);
        go->AddComponent<SofaSeatKeeper*>();
        keeperGo = go;
      }
    });
  });
}
}

void PalSaber::SofaSeatKeeper::Update() {
  Guard("Sofa seat", [] { SS::Step(); });
}
void PalSaber::SofaSeatKeeper::OnApplicationPause(bool paused) {
  if (paused) Guard("Sofa seat pause", [] { SS::Restore("the app was paused"); });
}
