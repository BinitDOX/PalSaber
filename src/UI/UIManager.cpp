#include "UI/UIManager.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>

#include "UnityEngine/GameObject.hpp"
#include "Utils/Guard.hpp"
#include "bsml/shared/BSML.hpp"
#include "bsml/shared/BSML/Components/Settings/ListSetting.hpp"
#include "bsml/shared/BSML/Components/Settings/SliderSetting.hpp"
#include "bsml/shared/BSML/Components/Settings/ToggleSetting.hpp"
#include "bsml/shared/Helpers/creation.hpp"
#include "bsml/shared/Helpers/getters.hpp"

namespace PalSaber::UI {
namespace {
std::string Lower(std::string s) {
  while (!s.empty() && std::isspace((unsigned char)s.back())) s.pop_back();
  s.erase(0, std::min(s.find_first_not_of(" \t"), s.size()));
  for (auto& c : s) c = (char)std::tolower((unsigned char)c);
  return s;
}
}

UIManager& UIManager::Instance() {
  static UIManager instance;
  return instance;
}

void UIManager::Init() {
  BSML::Register::RegisterMenuButton("PalSaber", "Your companion", [this]() { Guard("UIManager::Show", [this] { Show(); }); });
}

void UIManager::Show() {
  if (!flow) flow = BSML::Helpers::CreateFlowCoordinator<FlowCoordinators::PalSaberFlowCoordinator*>();
  auto parent = BSML::Helpers::GetMainFlowCoordinator()->YoungestChildFlowCoordinatorOrSelf();
  parent->PresentFlowCoordinator(flow.ptr(), nullptr, HMUI::ViewController::AnimationDirection::Horizontal, false,
                                 false);
}

void UIManager::Close() {
  if (!flow || !flow->get_isActivated()) return;
  if (auto parent = flow->_parentFlowCoordinator) {
    parent->DismissFlowCoordinator(flow.ptr(), HMUI::ViewController::AnimationDirection::Horizontal, nullptr, false);
  }
}

}
