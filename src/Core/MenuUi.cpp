#include "Core/PrivateLog.hpp"
#include "Core/MenuUi.hpp"

#include <cxxabi.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <exception>
#include <string_view>
#include <typeinfo>

#include "Core/Context.hpp"
#include "HMUI/CurvedCanvasSettings.hpp"
#include "HMUI/Screen.hpp"
#include "HMUI/ScreenSystem.hpp"
#include "HMUI/TableCell.hpp"
#include "HMUI/TableView.hpp"
#include "HMUI/ViewController.hpp"
#include "System/Collections/Generic/List_1.hpp"
#include "UnityEngine/Camera.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/RectTransform.hpp"
#include "UnityEngine/Resources.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/Transform.hpp"
#include "UnityEngine/UI/Selectable.hpp"
#include "Utils/Guard.hpp"
#include "Utils/Rng.hpp"
#include "beatsaber-hook/shared/utils/hooking.hpp"
#include "beatsaber-hook/shared/utils/il2cpp-functions.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "logging.hpp"
#include "Utils/SafeHook.hpp"

namespace PalSaber::MenuUi {
using namespace M;

char const* Name(Screen s) {
  switch (s) {
    case Screen::Left: return "left";
    case Screen::Main: return "main";
    case Screen::Right: return "right";
    case Screen::Top: return "top";
    case Screen::Bottom: return "bottom";
    default: return "?";
  }
}

namespace {
constexpr float kBodyHalfWidth = 0.32f;
constexpr float kFreshSeconds = 15;

float Now() { return UnityEngine::Time::get_realtimeSinceStartup(); }
float YawOf(V3 from, V3 to) { return std::atan2(to.x - from.x, to.z - from.z) * RAD; }
float FlatDist(V3 a, V3 b) { return len(flat(sub(b, a))); }

template <typename T, typename F>
T Safe(char const* where, T fallback, F&& fn) {
  T out = fallback;
  Guard(std::string("MenuUi ") + where, [&] { out = fn(); });
  return out;
}

SafePtrUnity<HMUI::ScreenSystem> screenSystem;
float screenScanAt = -100;

HMUI::ScreenSystem* GetScreenSystem() {
  if (screenSystem && screenSystem->get_gameObject()->get_activeInHierarchy()) return screenSystem.ptr();
  if (Now() - screenScanAt < 1) return nullptr;
  screenScanAt = Now();
  screenSystem = nullptr;
  for (auto s : UnityEngine::Resources::FindObjectsOfTypeAll<HMUI::ScreenSystem*>())
    if (s && s->get_gameObject()->get_activeInHierarchy()) {
      screenSystem = s;
      break;
    }
  return screenSystem ? screenSystem.ptr() : nullptr;
}

HMUI::Screen* ScreenAt(HMUI::ScreenSystem* ss, Screen which) {
  UnityW<HMUI::Screen> s;
  switch (which) {
    case Screen::Left: s = ss->_leftScreen; break;
    case Screen::Main: s = ss->_mainScreen; break;
    case Screen::Right: s = ss->_rightScreen; break;
    case Screen::Top: s = ss->_topScreen; break;
    case Screen::Bottom: s = ss->_bottomScreen; break;
    default: return nullptr;
  }
  return s ? s.ptr() : nullptr;
}

Screen IndexOf(HMUI::Screen* screen) {
  auto ss = GetScreenSystem();
  if (!ss || !screen) return Screen::Count;
  for (int i = 0; i < (int)Screen::Count; i++)
    if (ScreenAt(ss, (Screen)i) == screen) return (Screen)i;
  return Screen::Count;
}

HMUI::ViewController* RootOf(HMUI::Screen* screen) {
  if (!screen || !screen->get_gameObject()->get_activeInHierarchy()) return nullptr;
  auto root = screen->_rootViewController;
  if (!root || !root->get_isActivated() || !root->get_gameObject()->get_activeInHierarchy()) return nullptr;
  return root.ptr();
}

struct Curve {
  bool on = false;
  V3 center{0, 0, 0}, fwd{0, 0, 1}, right{1, 0, 0};
  float r = 0;
};

Curve CurveOf(UnityEngine::Transform* t) {
  Curve c;
  c.center = t->get_position();
  c.fwd = t->get_forward();
  c.right = t->get_right();
  auto settings = t->get_gameObject()->GetComponentInParent<HMUI::CurvedCanvasSettings*>();
  if (!settings) return c;
  auto st = settings->get_transform();
  c.center = st->get_position();
  c.fwd = st->get_forward();
  c.right = st->get_right();
  float r = settings->get_radius();
  if (r > 20) r *= st->get_lossyScale().x;
  if (r > 0.3f && r < 50) {
    c.on = true;
    c.r = r;
  }
  return c;
}

V3 Bend(Curve const& c, V3 p) {
  if (!c.on) return p;
  V3 d = sub(p, c.center);
  float x = dot(d, c.right), depth = dot(d, c.fwd);
  V3 rest = sub(d, add(mul(c.right, x), mul(c.fwd, depth)));
  float th = x / c.r, r = c.r + depth;
  V3 axis = sub(c.center, mul(c.fwd, c.r));
  return add(add(axis, rest), add(mul(c.fwd, r * std::cos(th)), mul(c.right, r * std::sin(th))));
}

bool Corners(UnityEngine::RectTransform* rt, V3 out[4]) {
  if (!rt) return false;
  ArrayW<UnityEngine::Vector3> c(il2cpp_array_size_t(4));
  rt->GetWorldCorners(c);
  for (int i = 0; i < 4; i++) out[i] = c[i];
  return true;
}

V3 CenterOf(UnityEngine::Transform* t) {
  V3 c[4];
  if (auto rt = il2cpp_utils::try_cast<UnityEngine::RectTransform>(t).value_or(nullptr); rt && Corners(rt, c))
    return mul(add(add(c[0], c[1]), add(c[2], c[3])), 0.25f);
  return t->get_position();
}

bool Geometry(HMUI::Screen* screen, HMUI::ViewController* root, V3 head, ScreenView& out) {
  V3 c[4];
  if (!Corners(root->get_rectTransform().ptr(), c)) return false;
  Curve curve = CurveOf(screen->get_transform());
  V3 left = Bend(curve, lerp(c[0], c[1], 0.5f)), right = Bend(curve, lerp(c[3], c[2], 0.5f));
  V3 mid = Bend(curve, mul(add(add(c[0], c[1]), add(c[2], c[3])), 0.25f));
  float a = YawOf(head, left), b = YawOf(head, right);
  out.yawMin = std::min(a, b);
  out.yawMax = std::max(a, b);
  out.center = mid;
  out.distance = FlatDist(head, mid);
  return out.distance > 0.3f;
}

bool GameNamespace(std::string_view ns) {
  for (std::string_view game : {"BeatSaber", "BGLib", "HMUI", "UnityEngine", "TMPro", "Zenject", "VRUIControls"})
    if (ns == game || (ns.size() > game.size() && ns.rfind(game, 0) == 0 && ns[game.size()] == '.')) return true;
  return ns.empty();
}

std::string Describe(HMUI::ViewController* root) {
  static constexpr std::pair<std::string_view, char const*> kKnown[] = {
      {"PlatformLeaderboardViewController", "the leaderboard"},
      {"ResultsViewController", "the results"},
      {"StandardLevelDetailViewController", "the song details"},
      {"LevelCollectionViewController", "the song list"},
      {"LevelPackDetailViewController", "the song pack"},
      {"GameplaySetupViewController", "the player settings"},
      {"MainSettingsMenuViewController", "the settings"},
      {"SettingsNavigationController", "the settings"},
      {"MissionSelectionMapViewController", "the campaign map"},
      {"MultiplayerModeSelectionViewController", "online play"},
      {"MainMenuViewController", "the main menu"},
  };
  int best = (int)std::size(kKnown);
  bool mod = false;
  auto vcs = root->get_gameObject()->GetComponentsInChildren<HMUI::ViewController*>(false);
  for (auto vc : vcs) {
    if (!vc || !vc->get_isActivated()) continue;
    auto klass = il2cpp_functions::object_get_class(reinterpret_cast<Il2CppObject*>(vc));
    if (!klass) continue;
    std::string_view name = klass->name ? klass->name : "", ns = klass->namespaze ? klass->namespaze : "";
    for (int i = 0; i < best; i++)
      if (name == kKnown[i].first) best = i;
    if (!GameNamespace(ns)) mod = true;
  }
  if (best < (int)std::size(kKnown)) return kKnown[best].second;
  return mod ? "a mod's menu" : "that screen";
}

std::vector<V3> ListRows(UnityEngine::Transform* within, Curve const& curve) {
  std::vector<V3> rows;
  HMUI::TableView* best = nullptr;
  int bestCount = 0;
  for (auto tv : within->get_gameObject()->GetComponentsInChildren<HMUI::TableView*>(false)) {
    if (!tv || !tv->get_isActiveAndEnabled() || !tv->_visibleCells) continue;
    int n = tv->_visibleCells->_size;
    if (n > bestCount) best = tv, bestCount = n;
  }
  if (!best || bestCount < 3) return rows;
  auto cells = best->_visibleCells;
  int n = std::min<int>(cells->_size, cells->_items ? (int)cells->_items.size() : 0);
  for (int i = 0; i < n; i++) {
    auto cell = cells->_items[i];
    if (cell && cell->get_gameObject()->get_activeInHierarchy()) rows.push_back(Bend(curve, CenterOf(cell->get_transform().ptr())));
  }
  std::sort(rows.begin(), rows.end(), [](V3 a, V3 b) { return a.y > b.y; });
  return rows;
}

std::vector<V3> Elements(UnityEngine::Transform* within, Curve const& curve, V3 right) {
  std::vector<V3> out;
  for (auto s : within->get_gameObject()->GetComponentsInChildren<UnityEngine::UI::Selectable*>(false)) {
    if (!s || !s->IsInteractable() || !s->get_isActiveAndEnabled()) continue;
    out.push_back(Bend(curve, CenterOf(s->get_transform().ptr())));
  }
  std::sort(out.begin(), out.end(), [&](V3 a, V3 b) {
    int ra = (int)std::floor(-a.y / 0.08f), rb = (int)std::floor(-b.y / 0.08f);
    return ra != rb ? ra < rb : dot(a, right) < dot(b, right);
  });
  if (out.size() > 8) {
    std::vector<V3> few;
    for (int i = 0; i < 8; i++) few.push_back(out[i * out.size() / 8]);
    out.swap(few);
  }
  return out;
}

SafePtrUnity<HMUI::ViewController> newest;
float newestAt = -1e9f, menuSince = -1e9f;
bool newestFirst = false;
int newCount = 0, burstSize = 0;

void OnActivate(HMUI::ViewController* vc, bool firstTime, bool screenSystemEnabling) {
  if (screenSystemEnabling || Context::Current() != GameContext::Menu) return;
  if (Now() - menuSince < 2) return;
  auto screen = vc->get_screen();
  if (!screen || IndexOf(screen.ptr()) == Screen::Count) return;
  float now = Now();
  if (now - newestAt > 0.4f) {
    newCount++;
    burstSize = 0;
  }
  burstSize++;
  if (burstSize == 1 || Rng::Chance(1.0f / burstSize)) {
    newest = vc;
    newestFirst = firstTime;
  }
  newestAt = now;
}

std::string DescribeCurrentException() {
  auto type = abi::__cxa_current_exception_type();
  if (!type) return "unknown exception";
  if (std::string_view(type->name()) != typeid(Il2CppExceptionWrapper).name()) return std::string("C++ exception ") + type->name();
  std::exception_ptr current = std::current_exception();
  static_assert(sizeof(current) == sizeof(void*));
  auto wrapper = *reinterpret_cast<Il2CppExceptionWrapper* const*>(&current);
  return wrapper && wrapper->ex ? il2cpp_utils::ExceptionToString(wrapper->ex) : "managed exception";
}

MAKE_HOOK_MATCH_NO_CATCH(PalSaber_MenuUiActivate, &HMUI::ViewController::__Activate, void, HMUI::ViewController* self,
                         bool addedToHierarchy, bool screenSystemEnabling) {
  bool first = false;
  Guard("MenuUi activate hook (before)", [&] { first = !self->get_wasActivatedBefore(); });
  try {
    PalSaber_MenuUiActivate(self, addedToHierarchy, screenSystemEnabling);
  } catch (...) {
    Guard("MenuUi activate hook (log)", [&] {
      auto klass = il2cpp_functions::object_get_class(reinterpret_cast<Il2CppObject*>(self));
      ERROR("MenuUi: exception while opening {}: {}", klass && klass->name ? klass->name : "a view",
            PrivateLog::Scrub(DescribeCurrentException()));
    });
    return;
  }
  Guard("MenuUi activate hook", [&] { OnActivate(self, first, screenSystemEnabling); });
}

bool Build(HMUI::Screen* screen, HMUI::ViewController* view, V3 head, Target& out) {
  auto root = RootOf(screen);
  if (!root || !view || !view->get_isActivated()) return false;
  out.screen = IndexOf(screen);
  out.view.screen = out.screen;
  if (!Geometry(screen, root, head, out.view)) return false;
  out.what = Describe(view);
  out.view.what = out.what;
  auto t = view->get_transform();
  Curve curve = CurveOf(screen->get_transform());
  out.center = Bend(curve, CenterOf(t.ptr()));
  out.glances = ListRows(t.ptr(), curve);
  out.list = !out.glances.empty() && Rng::Chance(0.75f);
  if (!out.list) out.glances = Elements(t.ptr(), curve, screen->get_transform()->get_right());
  if (out.glances.empty()) out.glances.push_back(out.center);
  return true;
}

SafePtrUnity<HMUI::ViewController> targetView;
}

void InstallHooks() {
  PALSABER_INSTALL_HOOK(Logger, PalSaber_MenuUiActivate);
  Context::Subscribe([](GameContext was, GameContext now) {
    if (now == GameContext::Menu && was != GameContext::Menu) menuSince = Now();
  });
}

int NewViewCount() { return newCount; }
float SinceNewView() { return newCount ? Now() - newestAt : 1e9f; }
bool NewViewFirstTime() { return newestFirst; }

bool PlayerView(V3& head, V3& forward) {
  return Safe("PlayerView", false, [&] {
    auto cam = UnityEngine::Camera::get_main();
    if (!cam) return false;
    auto t = cam->get_transform();
    head = t->get_position();
    forward = t->get_forward();
    return true;
  });
}

std::vector<ScreenView> Screens(V3 head) {
  std::vector<ScreenView> out;
  Guard("MenuUi Screens", [&] {
    if (Context::Current() != GameContext::Menu) return;
    auto ss = GetScreenSystem();
    if (!ss) return;
    for (int i = 0; i < (int)Screen::Count; i++) {
      auto screen = ScreenAt(ss, (Screen)i);
      auto root = RootOf(screen);
      if (!root) continue;
      ScreenView v;
      v.screen = (Screen)i;
      if (Geometry(screen, root, head, v)) out.push_back(v);
    }
  });
  return out;
}

bool ScreenInUse(std::vector<ScreenView> const& screens, V3 head, V3 forward, ScreenView& out) {
  if (len(flat(forward)) < 0.2f) return false;
  float look = std::atan2(forward.x, forward.z) * RAD, bestGap = 40;
  bool found = false;
  for (auto& s : screens) {
    float gap = look < s.yawMin ? s.yawMin - look : look > s.yawMax ? look - s.yawMax : 0;
    if (gap < bestGap || (gap == 0 && bestGap == 0 && s.yawMax - s.yawMin > out.yawMax - out.yawMin)) {
      bestGap = gap;
      out = s;
      found = true;
    }
  }
  return found;
}

bool PickTarget(std::string const& want, V3 head, Target& out) {
  return Safe("PickTarget", false, [&] {
    if (Context::Current() != GameContext::Menu) return false;
    auto ss = GetScreenSystem();
    if (!ss) return false;
    bool freshOk = want == "new" || (want.empty() && SinceNewView() < kFreshSeconds);
    if (freshOk && newest && newest->get_isActivated()) {
      auto screen = newest->get_screen();
      if (screen && Build(screen.ptr(), newest.ptr(), head, out)) {
        out.fresh = true;
        out.firstTime = newestFirst;
        targetView = newest.ptr();
        return true;
      }
    }
    if (want == "new") return false;
    std::vector<std::pair<Screen, float>> options;
    for (int i = 0; i < (int)Screen::Count; i++) {
      if (!want.empty() && want != Name((Screen)i)) continue;
      auto root = RootOf(ScreenAt(ss, (Screen)i));
      if (!root) continue;
      ScreenView v;
      if (!Geometry(ScreenAt(ss, (Screen)i), root, head, v)) continue;
      float w = std::max(5.0f, v.yawMax - v.yawMin) * ((Screen)i == Screen::Top || (Screen)i == Screen::Bottom ? 0.3f : 1);
      options.push_back({(Screen)i, w});
    }
    float sum = 0;
    for (auto& o : options) sum += o.second;
    if (sum <= 0) return false;
    float r = Rng::Range(0, sum);
    Screen pick = options.back().first;
    for (auto& o : options)
      if ((r -= o.second) <= 0) {
        pick = o.first;
        break;
      }
    auto screen = ScreenAt(ss, pick);
    auto root = RootOf(screen);
    if (!Build(screen, root, head, out)) return false;
    out.fresh = out.firstTime = false;
    targetView = root;
    return true;
  });
}

bool StillShown(Target const&) {
  return Safe("StillShown", false, [&] {
    return Context::Current() == GameContext::Menu && targetView && targetView->get_isActivated() &&
           targetView->get_gameObject()->get_activeInHierarchy();
  });
}

bool RefreshGlances(Target& t) {
  return Safe("RefreshGlances", false, [&] {
    if (!targetView || !targetView->get_isActivated()) return false;
    auto screen = targetView->get_screen();
    if (!screen) return false;
    auto rows = ListRows(targetView->get_transform().ptr(), CurveOf(screen->get_transform().ptr()));
    if (rows.empty()) return false;
    t.glances = std::move(rows);
    return true;
  });
}

namespace {
bool InFront(ScreenView const& s, V3 pos, V3 head, float extraDeg = 0) {
  float d = FlatDist(head, pos);
  if (d < 0.3f || d > s.distance) return false;
  float yaw = YawOf(head, pos), half = std::atan(kBodyHalfWidth / d) * RAD + extraDeg;
  return yaw + half > s.yawMin && yaw - half < s.yawMax;
}

bool InFrontOfAny(std::vector<ScreenView> const& screens, V3 pos, V3 head, float extraDeg = 0) {
  for (auto& s : screens)
    if (InFront(s, pos, head, extraDeg)) return true;
  return false;
}

float Wrap(float a) {
  while (a > 180) a -= 360;
  while (a < -180) a += 360;
  return a;
}

bool PathClear(V3 from, V3 to, V3 head, std::vector<ScreenView> const& avoid) {
  float a0 = std::atan2(from.x, from.z) * RAD, a1 = std::atan2(to.x, to.z) * RAD;
  float diff = Wrap(a1 - a0), w0 = Wrap(a0), w1 = Wrap(a1);
  if ((w0 < 0) != (w1 < 0) && std::abs(w0) + std::abs(w1) < 180) diff = diff > 0 ? diff - 360 : diff + 360;
  float r0 = len(flat(from)), r1 = std::max(0.5f, len(flat(to)));
  std::vector<bool> leaving(avoid.size());
  for (size_t j = 0; j < avoid.size(); j++) leaving[j] = InFront(avoid[j], from, head);
  for (int i = 1; i <= 32; i++) {
    float k = i / 32.0f, ang = (a0 + diff * k) * DEG, r = r0 + (r1 - r0) * k;
    V3 p = v3(std::sin(ang) * r, 0, std::cos(ang) * r);
    for (size_t j = 0; j < avoid.size(); j++) {
      bool in = InFront(avoid[j], p, head);
      if (in && (!leaving[j] || i == 32)) return false;
      leaving[j] = leaving[j] && in;
    }
  }
  return true;
}

std::vector<ScreenView> Avoid(std::vector<ScreenView> const& screens, V3 head, V3 forward, ScreenView const* also) {
  std::vector<ScreenView> out;
  ScreenView use;
  if (ScreenInUse(screens, head, forward, use)) out.push_back(use);
  if (also && (out.empty() || out[0].screen != also->screen)) out.push_back(*also);
  return out;
}

bool RestSpotIn(std::vector<ScreenView> const& avoid, V3 from, V3 head, V3& pos, float& yawDeg) {
  float own = YawOf(head, from) >= 0 ? 1.0f : -1.0f;
  for (float side : {own, -own})
    for (int i = 0; i < 3; i++) {
      float yaw = side * Rng::Range(68, 105), r = Rng::Range(1.4f, 2.0f);
      V3 p = add(flat(head), v3(std::sin(yaw * DEG) * r, 0, std::cos(yaw * DEG) * r));
      if (InFrontOfAny(avoid, p, head, 3) || !PathClear(from, p, head, avoid)) continue;
      pos = p;
      yawDeg = YawOf(p, head) + Rng::Jitter(20);
      return true;
    }
  return false;
}
}

bool StandSpot(Target const& t, V3 head, V3 forward, V3 from, V3& pos, float& yawDeg) {
  return Safe("StandSpot", false, [&] {
    float r = std::clamp(t.view.distance - 0.85f, 1.3f, 3.0f);
    float half = std::atan(kBodyHalfWidth / r) * RAD + 6;
    auto avoid = Avoid(Screens(head), head, forward, &t.view);
    float aim = YawOf(head, t.center), bestCost = 1e9f;
    bool found = false;
    for (auto& s : avoid)
      for (float yaw : {s.yawMin - half, s.yawMax + half}) {
        float cost = std::abs(yaw - aim);
        if (std::abs(yaw) > 125 || cost > 50 || cost >= bestCost) continue;
        V3 p = add(flat(head), v3(std::sin(yaw * DEG) * r, 0, std::cos(yaw * DEG) * r));
        V3 back;
        float backYaw;
        if (InFrontOfAny(avoid, p, head, 3) || !PathClear(from, p, head, avoid) ||
            !RestSpotIn(avoid, p, head, back, backYaw))
          continue;
        bestCost = cost;
        pos = p;
        found = true;
      }
    if (found) yawDeg = YawOf(pos, t.center);
    return found;
  });
}

bool RestSpot(V3 from, V3 head, V3 forward, Target const* t, V3& pos, float& yawDeg) {
  return Safe("RestSpot", false, [&] {
    return RestSpotIn(Avoid(Screens(head), head, forward, t ? &t->view : nullptr), from, head, pos, yawDeg);
  });
}

bool Blocking(V3 pos, V3 head, V3 forward) {
  return Safe("Blocking", false, [&] {
    ScreenView use;
    return ScreenInUse(Screens(head), head, forward, use) && InFront(use, pos, head);
  });
}

bool Covering(V3 pos, V3 head) {
  return Safe("Covering", false, [&] { return InFrontOfAny(Screens(head), pos, head); });
}

}
