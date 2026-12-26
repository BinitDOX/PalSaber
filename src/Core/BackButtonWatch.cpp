#include <string>
#include <vector>

#include "Core/LevelPickerInternal.hpp"
#include "HMUI/ContainerViewController.hpp"
#include "HMUI/FlowCoordinator.hpp"
#include "HMUI/ViewController.hpp"
#include "Npc/MenuLaser.hpp"
#include "System/Collections/Generic/List_1.hpp"
#include "UnityEngine/Time.hpp"
#include "Utils/Guard.hpp"
#include "beatsaber-hook/shared/utils/hooking.hpp"
#include "logging.hpp"
#include "Utils/SafeHook.hpp"

namespace {
HMUI::FlowCoordinator* stuckFlow = nullptr;
int backPresses = 0;
float stuckSince = 0;
std::vector<HMUI::ViewController*> stuckViews;
float viewsSince = 0;

char const* ClassName(void* obj) {
  if (!obj) return "none";
  auto k = il2cpp_functions::object_get_class(reinterpret_cast<Il2CppObject*>(obj));
  return k && k->name ? k->name : "?";
}

void InTransition(HMUI::ViewController* vc, std::vector<HMUI::ViewController*>& out, int depth = 0) {
  if (!vc || depth > 6) return;
  if (vc->____isInTransition) out.push_back(vc);
  if (auto c = il2cpp_utils::try_cast<HMUI::ContainerViewController>(vc).value_or(nullptr); c && c->____viewControllers) {
    auto list = c->____viewControllers;
    for (int i = 0; i < list->get_Count(); i++) {
      auto child = list->get_Item(i);
      if (child) InTransition(child.ptr(), out, depth + 1);
    }
  }
  if (auto child = vc->____childViewController) InTransition(child.ptr(), out, depth + 1);
}
std::vector<HMUI::ViewController*> ViewsInTransition(HMUI::FlowCoordinator* self) {
  std::vector<HMUI::ViewController*> out;
  auto top = self->get_topViewController();
  InTransition(top ? top.ptr() : nullptr, out);
  for (auto side : {self->____leftScreenViewController, self->____rightScreenViewController,
                    self->____bottomScreenViewController, self->____topScreenViewController})
    if (side && side->____isInTransition) out.push_back(side.ptr());
  return out;
}
std::string Names(std::vector<HMUI::ViewController*> const& views) {
  std::string s;
  for (auto v : views) s += (s.empty() ? "" : ", ") + std::string(ClassName(v));
  return s.empty() ? "none" : s;
}

void Refused(HMUI::FlowCoordinator* self, float now) {
  auto views = ViewsInTransition(self);
  auto page = PalSaber::LevelPicker::detail::DetailState();
  auto top = self->get_topViewController();
  if (views.empty()) return void(stuckViews.clear());
  if (views != stuckViews || now - viewsSince > 8.0f) {
    stuckViews = views, viewsSince = now;
    return;
  }
  if (now - viewsSince < 1.0f) return;
  WARN("Back refused: {} still in transition after {:.1f} s: transition ended", Names(views),
       now - viewsSince);
  for (auto v : views) v->____isInTransition = false;
  self->SetGlobalUserInteraction(true);
  stuckViews.clear();
}

void OnBackPressed(HMUI::FlowCoordinator* self) {
  if (!self || self->get_childFlowCoordinator()) return;
  backPresses++;
  bool can = self->CanPressBackButton(), moving = self->get_isInTransition();
  auto top = self->get_topViewController();
  float now = UnityEngine::Time::get_realtimeSinceStartup();
  if (can || !moving) {
    stuckFlow = nullptr;
    if (can) stuckViews.clear();
    else Refused(self, now);
    return;
  }
  if (stuckFlow != self || now - stuckSince > 8.0f) {
    stuckFlow = self, stuckSince = now;
    return;
  }
  if (now - stuckSince < 2.0f) return;
  WARN("Back pressed: {} in transition for {:.1f} s: transition ended", ClassName(self),
       now - stuckSince);
  self->____isInTransition = false;
  self->SetGlobalUserInteraction(true);
  stuckFlow = nullptr;
}
}

MAKE_HOOK_MATCH(PalSaber_BackButtonWatch, &HMUI::FlowCoordinator::HandleScreenSystemBackButtonWasPressed, void,
                HMUI::FlowCoordinator* self) {
  PalSaber::Guard("Back button watch", [&] { OnBackPressed(self); });
  PalSaber_BackButtonWatch(self);
}

namespace PalSaber::LevelPicker {
int BackPresses() { return backPresses; }
}

namespace PalSaber::LevelPicker::detail {
void InstallBackButtonWatch() { PALSABER_INSTALL_HOOK(Logger, PalSaber_BackButtonWatch); }
}
