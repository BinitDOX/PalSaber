#pragma once
#include "HMUI/ViewController.hpp"
#include "bsml/shared/macros.hpp"
#include "custom-types/shared/macros.hpp"

DECLARE_CLASS_CODEGEN(PalSaber::UI::ViewControllers, SettingsViewController, HMUI::ViewController) {
  DECLARE_OVERRIDE_METHOD_MATCH(void, DidActivate, &HMUI::ViewController::DidActivate, bool firstActivation,
                                bool addedToHierarchy, bool screenSystemEnabling);

  DECLARE_BSML_PROPERTY(bool, companionEnabled);
  DECLARE_BSML_PROPERTY(StringW, character);
  DECLARE_INSTANCE_METHOD(ListW<System::Object*>, get_characterOptions);
  DECLARE_BSML_PROPERTY(bool, noSubmit);
  DECLARE_BSML_PROPERTY(bool, inSong);
  DECLARE_BSML_PROPERTY(bool, takesPhotos);
  DECLARE_BSML_PROPERTY(bool, voiceSounds);
  DECLARE_BSML_PROPERTY(float, voiceVolume);
  DECLARE_BSML_PROPERTY(bool, festiveOutfits);
  DECLARE_BSML_PROPERTY(bool, showTips);
  DECLARE_INSTANCE_METHOD(void, tipsAgain);
  DECLARE_INSTANCE_METHOD(void, startDiary);
};
