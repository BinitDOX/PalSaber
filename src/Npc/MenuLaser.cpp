#include "Core/PrivateLog.hpp"
#include "Npc/MenuLaser.hpp"
#include "Npc/PlayerInput.hpp"
#include "Npc/PressOwner.hpp"

#include <vector>

#include "Core/Context.hpp"
#include "Core/LevelPicker.hpp"
#include "Npc/MenuHandles.hpp"
#include "GlobalNamespace/OVRInput.hpp"
#include "GlobalNamespace/VRController.hpp"
#include "HMUI/CurvedTextMeshPro.hpp"
#include "HMUI/ModalView.hpp"
#include "System/Action_1.hpp"
#include "TMPro/FontStyles.hpp"
#include "TMPro/TextAlignmentOptions.hpp"
#include "UnityEngine/Camera.hpp"
#include "UnityEngine/Collider.hpp"
#include "UnityEngine/Color.hpp"
#include "UnityEngine/EventSystems/EventSystem.hpp"
#include "UnityEngine/EventSystems/PointerEventData.hpp"
#include "UnityEngine/EventSystems/RaycastResult.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Material.hpp"
#include "UnityEngine/MeshFilter.hpp"
#include "UnityEngine/Mesh.hpp"
#include "UnityEngine/Bounds.hpp"
#include "UnityEngine/MaterialPropertyBlock.hpp"
#include "UnityEngine/MeshRenderer.hpp"
#include "UnityEngine/PrimitiveType.hpp"
#include "UnityEngine/Renderer.hpp"
#include "UnityEngine/Resources.hpp"
#include "UnityEngine/Shader.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/Transform.hpp"
#include "UnityEngine/Vector2.hpp"
#include "Utils/SafeHook.hpp"
#include "VRUIControls/MouseButtonEventData.hpp"
#include "VRUIControls/VRInputModule.hpp"
#include "UnityEngine/XR/XRNode.hpp"
#include "VRUIControls/VRLaserPointer.hpp"
#include "VRUIControls/VRPointer.hpp"
#include "VRUIControls/VRGraphicRaycaster.hpp"
#include "beatsaber-hook/shared/utils/il2cpp-utils-exceptions.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "beatsaber-hook/shared/utils/typedefs.h"
#include "bsml/shared/BSML-Lite.hpp"
#include "bsml/shared/BSML/FloatingScreen/FloatingScreen.hpp"
#include "bsml/shared/BSML/SharedCoroutineStarter.hpp"
#include "custom-types/shared/coroutine.hpp"
#include "custom-types/shared/delegate.hpp"
#include "logging.hpp"

namespace PalSaber::MenuLaser {
using namespace M;
using GlobalNamespace::OVRInput;

namespace {
constexpr float kPointerLease = 2.5f;
constexpr float kTextLease = 1.0f;
constexpr float kDrawLease = 0.25f;

float Now() { return UnityEngine::Time::get_realtimeSinceStartup(); }

template <typename F>
void Try(char const* where, F&& fn) {
  static int logged = 0;
  try {
    fn();
  } catch (Il2CppExceptionWrapper const& e) {
    if (logged++ < 5) ERROR("MenuLaser {} failed: {}", where, PrivateLog::Scrub(il2cpp_utils::ExceptionToString(e.ex)));
  } catch (std::exception const& e) {
    if (logged++ < 5) ERROR("MenuLaser {} failed: {}", where, PrivateLog::Scrub(e.what()));
  } catch (...) {
    if (logged++ < 5) ERROR("MenuLaser {} failed", where);
  }
}

struct Held {
  SafePtrUnity<VRUIControls::VRInputModule> module;
  SafePtrUnity<VRUIControls::VRPointer> pointer;
  SafePtrUnity<UnityEngine::EventSystems::EventSystem> events;
  bool moduleWasEnabled = false, pointerWasEnabled = false, eventsWereEnabled = false;
};
std::vector<Held> held;
bool taken = false;
float pointerLease = 0;
float blockUntil[2] = {-1, -1};
int swallowed = 0;
bool pressHook = false;

std::vector<VRUIControls::VRInputModule*> ActiveModules() {
  std::vector<VRUIControls::VRInputModule*> out;
  for (auto m : UnityEngine::Resources::FindObjectsOfTypeAll<VRUIControls::VRInputModule*>())
    if (m && m->get_isActiveAndEnabled()) out.push_back(m);
  return out;
}

SafePtrUnity<VRUIControls::VRInputModule> clickHooked;
float lastActivity = -1e9f;
float lastHookTry = -100;

void NoteActivity() {
  lastActivity = Now();
  LevelPicker::StopUndo();
}

void EnsureClickHook() {
  if (clickHooked || Now() - lastHookTry < 2) return;
  lastHookTry = Now();
  Try("click hook", [] {
    auto modules = ActiveModules();
    if (modules.empty()) return;
    auto m = modules.front();
    std::function<void(UnityEngine::EventSystems::PointerEventData*)> onClick =
        [](UnityEngine::EventSystems::PointerEventData*) { Try("click", [] { NoteActivity(); }); };
    m->add_pointerDidClickEvent(
        custom_types::MakeDelegate<System::Action_1<UnityEngine::EventSystems::PointerEventData*>*>(onClick));
    clickHooked = m;
    if (lastActivity < -1e8f) lastActivity = Now();
  });
}

SafePtrUnity<UnityEngine::GameObject> beam, cursor;
SafePtrUnity<UnityEngine::Material> material;
bool laserOn = false;
float lastDraw = -100;
bool hasOrigin = false;
V3 lastOrigin{0, 1.3f, 0.5f};

UnityEngine::Material* LaserMaterial() {
  if (material) return material.ptr();
  for (auto name : {"Standard", "Legacy Shaders/Diffuse"}) {
    auto s = UnityEngine::Shader::Find(name);
    if (!s) continue;
    auto mat = UnityEngine::Material::New_ctor(s);
    mat->set_color(UnityEngine::Color(0.35f, 0.95f, 0.9f, 0.8f));
    UnityEngine::Object::DontDestroyOnLoad(mat);
    material = mat;
    return mat;
  }
  return nullptr;
}

UnityEngine::GameObject* Prim(UnityEngine::PrimitiveType type, char const* name) {
  auto go = UnityEngine::GameObject::CreatePrimitive(type);
  go->set_name(name);
  if (auto col = go->GetComponent<UnityEngine::Collider*>()) UnityEngine::Object::DestroyImmediate(col);
  if (auto mat = LaserMaterial()) go->GetComponent<UnityEngine::Renderer*>()->set_sharedMaterial(mat);
  UnityEngine::Object::DontDestroyOnLoad(go);
  go->SetActive(false);
  return go;
}

bool laserVisible = false;

SafePtrUnity<UnityEngine::MeshRenderer> yourLaser[2];
SafePtrUnity<UnityEngine::GameObject> yourBeam;
SafePtrUnity<UnityEngine::Material> dotMaterial;
float meshFrom = 0, meshLong = 1, beamWide = 0.01f;
int lookOf = -2;
bool drawRight = true;
bool yours = false;

void ReadYourLasers(VRUIControls::VRPointer* p) {
  Try("read lasers", [&] {
    UnityW<VRUIControls::VRLaserPointer> l[2] = {p->_leftLaserPointer, p->_rightLaserPointer};
    for (int i : {0, 1})
      if (l[i] && l[i]->_renderer) yourLaser[i] = l[i]->_renderer.ptr();
  });
}

bool MakeYourBeam(int hand) {
  auto from = yourLaser[hand].ptr();
  auto mf = from->GetComponent<UnityEngine::MeshFilter*>();
  if (!mf || !mf->get_sharedMesh()) return false;
  auto box = mf->get_sharedMesh()->get_bounds();
  V3 mid = box.get_center(), half = box.get_extents(), scale = from->get_transform()->get_lossyScale();
  auto mat = from->get_sharedMaterial();
  bool coloured = mat->HasProperty("_Color");
  UnityEngine::Color c = coloured ? mat->get_color() : UnityEngine::Color(0.35f, 0.95f, 0.9f, 0.8f);
  if (!(half.z > 0.01f && half.z < 100)) return false;
  if (!yourBeam) {
    auto go = UnityEngine::GameObject::New_ctor("PalSaberYourLaser");
    go->AddComponent<UnityEngine::MeshFilter*>();
    go->AddComponent<UnityEngine::MeshRenderer*>();
    UnityEngine::Object::DontDestroyOnLoad(go);
    go->SetActive(false);
    yourBeam = go;
  }
  yourBeam->GetComponent<UnityEngine::MeshFilter*>()->set_sharedMesh(mf->get_sharedMesh());
  auto r = yourBeam->GetComponent<UnityEngine::MeshRenderer*>();
  r->set_sharedMaterial(mat);
  auto block = UnityEngine::MaterialPropertyBlock::New_ctor();
  from->GetPropertyBlock(block);
  r->SetPropertyBlock(block);
  yourBeam->set_layer(from->get_gameObject()->get_layer());
  meshFrom = mid.z - half.z, meshLong = 2 * half.z;
  beamWide = scale.x > 1e-4f && scale.x < 0.1f ? scale.x : 0.01f;
  if (!dotMaterial) {
    auto plain = LaserMaterial();
    if (!plain) return true;
    auto m = UnityEngine::Material::New_ctor(plain);
    UnityEngine::Object::DontDestroyOnLoad(m);
    dotMaterial = m;
  }
  dotMaterial->set_color(UnityEngine::Color(c.r, c.g, c.b, 0.8f));
  return true;
}

void ApplyLook() {
  int hand = MenuHandles::InHerHandOn(drawRight);
  if (hand >= 0 && (!yourLaser[hand] || !yourLaser[hand]->get_sharedMaterial())) hand = -1;
  if (hand == lookOf) return;
  Try("laser look", [&] {
    int wanted = hand;
    lookOf = wanted;
    if (yourBeam) yourBeam->SetActive(false);
    yours = hand >= 0 && MakeYourBeam(hand);
    if (!yours) hand = -1;
    if (yours && beam) beam->SetActive(false);
    auto mat = yours && dotMaterial ? dotMaterial.ptr() : LaserMaterial();
    if (auto r = cursor ? cursor->GetComponent<UnityEngine::Renderer*>() : nullptr; r && mat) r->set_sharedMaterial(mat);
  });
}

void HideLaser() {
  if (!laserVisible) return;
  laserVisible = false;
  if (beam) beam->SetActive(false);
  if (yourBeam) yourBeam->SetActive(false);
  if (cursor) cursor->SetActive(false);
}

SafePtrUnity<UnityEngine::GameObject> textScreen;
SafePtrUnity<UnityEngine::Component> textLabel;
std::string textShown;
float textLease = 0;

bool TextVisible() { return textScreen && textScreen->get_activeSelf(); }

void PlaceText() {
  if (!textScreen) return;
  V3 eye;
  if (!PlayerInput::Head(eye)) return;
  V3 anchor = hasOrigin ? add(lastOrigin, v3(0, 0.3f, 0)) : v3(0, 1.9f, 2.6f);
  auto t = textScreen->get_transform();
  t->set_position(anchor);
  V3 away = flat(sub(anchor, eye));
  if (len(away) > 0.01f) t->set_rotation(look(away));
}

int cancelEvents = 0, cancelSeen = 0;
bool cancelWas = false;
float lastButton = -1e9f;

SafePtrUnity<VRUIControls::VRPointer> dark;
float darkSince = 0;
bool darkRight = true;
constexpr float kDarkAtMost = 5;

void WatchDark() {
  if (!dark || Context::Current() != GameContext::Menu) return;
  char const* why = lastButton > darkSince             ? "button pressed"
                    : !MenuHandles::Hers(darkRight)     ? "controller returned"
                    : Now() - darkSince > kDarkAtMost   ? "no map"
                                                        : nullptr;
  if (!why) return;
  auto p = dark.ptr();
  dark = nullptr;
  p->EnabledLastSelectedPointer();
}

void SampleInput() {
  bool b = PlayerInput::Down(0, PlayerInput::Button::B) ||
           PlayerInput::Down(1, PlayerInput::Button::B);
  if (b && !cancelWas) cancelEvents++;
  cancelWas = b;
  for (int c : {0, 1}) {
    if (b || PlayerInput::Down(c, PlayerInput::Button::A) || PlayerInput::Grip(c) ||
        PlayerInput::Trigger(c) || PlayerInput::StickSq(c) > 0.25f)
      lastButton = Now();
  }
  if (taken) return;
  bool active = false;
  for (int c : {0, 1}) {
    if (PlayerInput::Trigger(c)) active = true;
    if (PlayerInput::StickSq(c) > 0.25f) active = true;
  }
  if (active) NoteActivity();
}

int monitorFrame = -100;
int monitorGen = 0;

int Frame() { return UnityEngine::Time::get_frameCount(); }
bool MonitorAlive() { return Frame() - monitorFrame <= 2; }

custom_types::Helpers::Coroutine Monitor(int gen) {
  while (true) {
    co_yield nullptr;
    if (gen != monitorGen) co_return;
    monitorFrame = Frame();
    Try("monitor", [] {
      MenuHandles::Watch();
      bool leased = taken || laserOn || TextVisible();
      if (!leased && Context::Current() != GameContext::Menu) {
        cancelWas = false;
        return;
      }
      SampleInput();
      WatchDark();
      float now = Now();
      if (taken && now > pointerLease) {
        WARN("MenuLaser: pointer lease expired: pointers restored");
        GiveBackPointers();
      }
      if (laserOn && now - lastDraw > kDrawLease) HideLaser();
      if (TextVisible() && now > textLease) HideText();
    });
  }
}

void EnsureMonitor() {
  if (MonitorAlive()) return;
  Try("start monitor", [] {
    if (lastActivity < -1e8f) lastActivity = Now();
    int gen = ++monitorGen;
    if (BSML::SharedCoroutineStarter::StartCoroutine(Monitor(gen))) monitorFrame = Frame();
    else ERROR("MenuLaser: monitor coroutine not started");
  });
}
}

namespace {
PressOwner owner;
struct TestPress {
  bool on = false, left = false, right = false;
  int pointer = -1;
} testPress;

bool Swallow(VRUIControls::VRInputModule* self, VRUIControls::MouseButtonEventData* data) {
  if (testPress.on) owner.See(testPress.left, testPress.right);
  else owner.See(PlayerInput::Trigger(0), PlayerInput::Trigger(1));
  float now = Now();
  if ((now > blockUntil[0] && now > blockUntil[1]) || !data || !data->PressedThisFrame()) return false;
  int pointer = testPress.pointer;
  if (!testPress.on)
    if (auto p = self->get_vrPointer())
      if (auto c = p->get_lastSelectedVrController()) pointer = c->get_node() == UnityEngine::XR::XRNode::LeftHand ? 0 : 1;
  int hand = owner.Of(pointer);
  if (hand < 0) hand = pointer;
  if (hand >= 0 && now > blockUntil[hand]) return false;
  swallowed++;
  return true;
}
}
bool KeepsPress(VRUIControls::VRInputModule* self, VRUIControls::MouseButtonEventData* data) {
  bool keep = false;
  Try("a press", [&] { keep = Swallow(self, data); });
  return keep;
}
void BlockClicks(int hand) {
  if (hand >= 0 && hand < 2) blockUntil[hand] = Now() + 0.1f;
}

void Tick() {
  MenuHandles::Watch();
  if (!taken && !laserOn && !TextVisible()) return;
  EnsureMonitor();
  Try("Tick", [] {
    if (taken && Now() > pointerLease) {
      WARN("MenuLaser: pointer lease expired: pointers restored");
      GiveBackPointers();
    }
  });
}

void TakePointers() {
  pointerLease = Now() + kPointerLease;
  MenuHandles::Keep();
  EnsureMonitor();
  EnsureClickHook();
  if (taken) return;
  MenuHandles::TakeNear();
  dark = nullptr;
  taken = true;
  Try("TakePointers", [] {
    for (auto m : ActiveModules()) {
      Held& h = held.emplace_back();
      h.module = m;
      if (auto es = m->get_gameObject()->GetComponent<UnityEngine::EventSystems::EventSystem*>()) {
        h.events = es;
        h.eventsWereEnabled = es->get_enabled();
        es->set_enabled(false);
      }
      h.moduleWasEnabled = m->get_enabled();
      m->set_enabled(false);
      if (auto p = m->get_vrPointer()) {
        ReadYourLasers(p.ptr());
        h.pointer = p.ptr();
        h.pointerWasEnabled = p->get_enabled();
        p->HideLaserPointersAndCursors();
        p->set_enabled(false);
      }
    }
  });
}

static void GiveBack(bool forMap) {
  if (!taken && held.empty()) return;
  taken = false;
  for (auto& h : held) {
    Try("give back events", [&] {
      if (h.events && h.eventsWereEnabled) h.events->set_enabled(true);
    });
    Try("give back module", [&] {
      if (h.module && h.moduleWasEnabled) h.module->set_enabled(true);
    });
    Try("give back pointer", [&] {
      if (h.pointer && h.pointerWasEnabled) {
        h.pointer->set_enabled(true);
        h.pointer->EnabledLastSelectedPointer();
        bool right = h.pointer->_lastSelectedControllerWasRight;
        if (forMap && MenuHandles::Hers(right)) {
          h.pointer->HideLaserPointersAndCursors();
          dark = h.pointer.ptr(), darkSince = Now(), darkRight = right;
        }
      }
    });
  }
  MenuHandles::GiveBackAll();
  held.clear();
}
void GiveBackPointers() { GiveBack(false); }

bool PointersTaken() { return taken; }

bool PlayerController(bool right, V3& out, V3* forward) {
  static SafePtrUnity<VRUIControls::VRPointer> pointer;
  static float lastScan = -100;
  bool found = false;
  Try("PlayerController", [&] {
    if ((!pointer || !pointer->get_gameObject()->get_activeInHierarchy()) && Now() - lastScan > 1) {
      lastScan = Now();
      pointer = nullptr;
      for (auto m : UnityEngine::Resources::FindObjectsOfTypeAll<VRUIControls::VRInputModule*>()) {
        if (!m || !m->get_gameObject()->get_activeInHierarchy()) continue;
        if (auto p = m->get_vrPointer()) {
          pointer = p.ptr();
          break;
        }
      }
    }
    if (!pointer) return;
    auto c = right ? pointer->_rightVRController : pointer->_leftVRController;
    if (!c) return;
    out = c->get_transform()->get_position();
    if (forward) *forward = c->get_transform()->get_forward();
    found = true;
  });
  return found;
}

float SincePlayerInput() {
  EnsureMonitor();
  EnsureClickHook();
  return Now() - lastActivity;
}

void PlayerActed() { NoteActivity(); }

float SinceButtons() {
  EnsureMonitor();
  return std::min(Now() - lastButton, SincePlayerInput());
}

bool OnMenu(int hand, float within) {
  bool on = false;
  Try("on menu", [&] {
    static SafePtrUnity<VRUIControls::VRInputModule> module;
    static float looked = -10;
    if (!module || !module->get_isActiveAndEnabled()) {
      if (Now() - looked < 1) return;
      looked = Now();
      auto all = ActiveModules();
      module = all.empty() ? nullptr : all.front();
      if (!module) return;
    }
    auto p = module->get_vrPointer();
    auto c = p ? p->get_lastSelectedVrController() : nullptr;
    on = c && c->get_node() == (hand == 1 ? UnityEngine::XR::XRNode::RightHand : UnityEngine::XR::XRNode::LeftHand) && module->IsPointerOverGameObject(-1);
    if (on)
      if (auto data = p->__cordl_internal_get__currentPointerData()) on = data->get_pointerCurrentRaycast().distance < within;
  });
  return on;
}
bool ModalOpen() {
  static bool open = false;
  static float scanned = -100;
  if (Now() - scanned < 1) return open;
  scanned = Now();
  open = false;
  Try("ModalOpen", [&] {
    for (auto m : UnityEngine::Resources::FindObjectsOfTypeAll<HMUI::ModalView*>())
      if (m && m->get_isShown() && m->get_gameObject()->get_activeInHierarchy()) {
        open = true;
        return;
      }
  });
  return open;
}

bool CancelPressed() {
  EnsureMonitor();
  if (!MonitorAlive()) Try("CancelPressed", [] { SampleInput(); });
  bool pressed = cancelEvents != cancelSeen;
  cancelSeen = cancelEvents;
  return pressed;
}

void SetLaser(bool on) {
  laserOn = on;
  if (!on) HideLaser();
  else EnsureMonitor();
}

void Draw(bool hasOriginNow, V3 origin, V3 target, float weight, float gap, bool right) {
  drawRight = right;
  if (hasOriginNow) {
    hasOrigin = true;
    lastOrigin = origin;
  }
  if (!laserOn || !hasOriginNow || weight < 0.05f) return HideLaser();
  Try("Draw", [&] {
    V3 dir = sub(target, origin);
    float length = len(dir);
    if (length < 0.05f) return HideLaser();
    dir = mul(dir, 1 / length);
    V3 from = add(origin, mul(dir, gap));
    V3 to = sub(target, mul(dir, 0.01f));
    float beamLen = std::max(0.01f, len(sub(to, from)));
    lastDraw = Now();
    if (!beam) beam = Prim(UnityEngine::PrimitiveType::Cylinder, "PalSaberLaser");
    if (!cursor) cursor = Prim(UnityEngine::PrimitiveType::Sphere, "PalSaberLaserCursor"), lookOf = -2;
    ApplyLook();
    float thick = 0.005f * std::min(1.0f, weight * 1.5f);
    bool asYours = yours && yourBeam;
    auto shown = asYours ? yourBeam.ptr() : beam.ptr();
    auto bt = shown->get_transform();
    if (asYours) {
      float k = beamLen / meshLong, wide = beamWide * std::min(1.0f, weight * 1.5f);
      bt->set_position(sub(from, mul(dir, meshFrom * k)));
      bt->set_rotation(look(dir));
      bt->set_localScale(v3(wide, wide, k));
    } else {
      bt->set_position(lerp(from, to, 0.5f));
      bt->set_rotation(qmul(look(dir), euler(90, 0, 0)));
      bt->set_localScale(v3(thick, beamLen / 2, thick));
    }
    if (!laserVisible || !shown->get_activeSelf()) shown->SetActive(true);
    auto ct = cursor->get_transform();
    ct->set_position(to);
    float dot = 0.018f * weight;
    ct->set_localScale(v3(dot, dot, dot));
    if (!laserVisible || !cursor->get_activeSelf()) cursor->SetActive(true);
    laserVisible = true;
    if (TextVisible()) PlaceText();
  });
}

void ShowText(std::string const& text) {
  textLease = Now() + kTextLease;
  EnsureMonitor();
  Try("ShowText", [&] {
    if (!textScreen) {
      auto fs = BSML::Lite::CreateFloatingScreen({40, 16}, lastOrigin, v3(0, 0, 0), 0, false, false);
      UnityEngine::Object::DontDestroyOnLoad(fs->get_gameObject());
      if (auto ray = fs->get_gameObject()->GetComponent<VRUIControls::VRGraphicRaycaster*>()) ray->set_enabled(false);
      textScreen = fs->get_gameObject();
      auto t = BSML::Lite::CreateText(fs->get_transform(), "", TMPro::FontStyles::Bold, 9.0f, {0, 0}, {40, 16});
      t->set_alignment(TMPro::TextAlignmentOptions::Center);
      t->set_richText(true);
      textLabel = t;
      textShown.clear();
    }
    textScreen->SetActive(true);
    PlaceText();
    if (text != textShown && textLabel) {
      textShown = text;
      reinterpret_cast<HMUI::CurvedTextMeshPro*>(textLabel.ptr())->set_text(text);
    }
  });
}

void HideText() {
  Try("HideText", [] {
    if (textScreen) textScreen->SetActive(false);
  });
}

void Reset() {
  GiveBackPointers();
  SetLaser(false);
  HideText();
}
void ResetForMap() {
  GiveBack(true);
  Reset();
}
}

MAKE_HOOK_MATCH(PalSaber_MenuPress, &VRUIControls::VRInputModule::ProcessMousePress, void, VRUIControls::VRInputModule* self,
                VRUIControls::MouseButtonEventData* data) {
  if (!PalSaber::MenuLaser::KeepsPress(self, data)) PalSaber_MenuPress(self, data);
}
void PalSaber::MenuLaser::InstallHooks() {
  int before = HookSafety::skipped;
  PALSABER_INSTALL_HOOK(Logger, PalSaber_MenuPress);
  pressHook = HookSafety::skipped == before;
}
