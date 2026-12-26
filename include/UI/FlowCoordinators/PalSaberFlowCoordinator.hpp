#pragma once
#include "HMUI/FlowCoordinator.hpp"
#include "HMUI/ViewController.hpp"
#include "UI/ViewControllers/ReleasesViewController.hpp"
#include "UI/ViewControllers/SettingsViewController.hpp"
#include "custom-types/shared/macros.hpp"

DECLARE_CLASS_CODEGEN(PalSaber::UI::FlowCoordinators, PalSaberFlowCoordinator, HMUI::FlowCoordinator) {
  DECLARE_OVERRIDE_METHOD_MATCH(void, DidActivate, &HMUI::FlowCoordinator::DidActivate, bool firstActivation,
                                bool addedToHierarchy, bool screenSystemEnabling);
  DECLARE_OVERRIDE_METHOD_MATCH(void, BackButtonWasPressed, &HMUI::FlowCoordinator::BackButtonWasPressed,
                                HMUI::ViewController* topViewController);

  DECLARE_INSTANCE_FIELD(PalSaber::UI::ViewControllers::SettingsViewController*, settingsViewController);
  DECLARE_INSTANCE_FIELD(PalSaber::UI::ViewControllers::ReleasesViewController*, releasesViewController);
};
