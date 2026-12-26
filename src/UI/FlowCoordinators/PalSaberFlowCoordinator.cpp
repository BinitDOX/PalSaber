#include "UI/FlowCoordinators/PalSaberFlowCoordinator.hpp"

#include "UI/UIManager.hpp"
#include "Utils/Guard.hpp"
#include "bsml/shared/Helpers/creation.hpp"

DEFINE_TYPE(PalSaber::UI::FlowCoordinators, PalSaberFlowCoordinator);

namespace PalSaber::UI::FlowCoordinators {
void PalSaberFlowCoordinator::DidActivate(bool firstActivation, bool, bool) {
  Guard("PalSaberFlowCoordinator::DidActivate", [&] {
    if (!firstActivation) return;
    SetTitle("PalSaber", HMUI::ViewController::AnimationType::In);
    showBackButton = true;
    settingsViewController = BSML::Helpers::CreateViewController<ViewControllers::SettingsViewController*>();
    releasesViewController = BSML::Helpers::CreateViewController<ViewControllers::ReleasesViewController*>();
    ProvideInitialViewControllers(settingsViewController, nullptr, releasesViewController, nullptr, nullptr);
  });
}

void PalSaberFlowCoordinator::BackButtonWasPressed(HMUI::ViewController*) {
  Guard("PalSaberFlowCoordinator::BackButtonWasPressed", [] { UIManager::Instance().Close(); });
}
}
