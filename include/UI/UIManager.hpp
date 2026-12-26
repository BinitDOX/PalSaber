#pragma once
#include <string>

#include "UI/FlowCoordinators/PalSaberFlowCoordinator.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"

namespace PalSaber::UI {
class UIManager {
 public:
  static UIManager& Instance();
  void Init();
  void Show();
  void Close();

 private:
  UIManager() = default;
  SafePtrUnity<FlowCoordinators::PalSaberFlowCoordinator> flow;
};
}
