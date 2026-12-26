#include "UI/ViewControllers/SettingsViewController.hpp"

#include <algorithm>

#include "Config.hpp"
#include "Npc/Companion.hpp"
#include "Npc/Content.hpp"
#include "Npc/Tips.hpp"
#include "Utils/Guard.hpp"
#include "assets.hpp"
#include "bsml/shared/BSML.hpp"
#include "bsml/shared/BSML/Parsing/BSMLParserParams.hpp"
#include "UnityEngine/GameObject.hpp"
#if __has_include("Core/Seal.hpp")
#include "Core/Seal.hpp"
#include "Core/SealedFiles.hpp"
#define PALSABER_HAS_SEAL 1
#endif

DEFINE_TYPE(PalSaber::UI::ViewControllers, SettingsViewController);

namespace PalSaber::UI::ViewControllers {
namespace {
void RefreshCompanion() {
  if (auto c = Companion::Instance()) c->Refresh();
}
SafePtrUnity<UnityEngine::GameObject> diaryRow;
bool DiaryOffered() {
#ifdef PALSABER_HAS_SEAL
  return Seal::OfferNewDiary();
#else
  return false;
#endif
}
void Leave(std::string& bsml, std::string_view tag, bool keep) {
  if (keep) return;
  auto at = bsml.find(fmt::format("tags='{}'", tag));
  if (at == std::string::npos) return;
  auto from = bsml.rfind('<', at), to = at;
  for (int open = 1; open > 0;) {
    auto in = bsml.find("<horizontal", to + 1), out = bsml.find("</horizontal>", to + 1);
    if (out == std::string::npos) return;
    open += in < out ? 1 : -1, to = std::min(in, out);
  }
  if (from != std::string::npos) bsml.erase(from, to + 13 - from);
}
void ShowDiaryRow() {
  if (diaryRow && !DiaryOffered()) diaryRow->SetActive(false);
}
}

void SettingsViewController::DidActivate(bool firstActivation, bool, bool) {
  if (!firstActivation) return Guard("SettingsViewController diary", [] { ShowDiaryRow(); });
  Guard("SettingsViewController::DidActivate",
        [&] {
          std::string bsml{std::string_view(Assets::Settings_bsml)};
          bool diary = DiaryOffered();
          Leave(bsml, "diary", diary);
          auto parsed = BSML::parse_and_construct(bsml, get_transform(), this);
          if (parsed && parsed->parserParams)
            for (auto go : parsed->parserParams->GetObjectsWithTag("diary")) diaryRow = go;
          ShowDiaryRow();
        });
}

bool SettingsViewController::get_companionEnabled() { return getPluginConfig().Enabled.GetValue(); }
void SettingsViewController::set_companionEnabled(bool value) {
  getPluginConfig().Enabled.SetValue(value);
  RefreshCompanion();
}

ListW<System::Object*> SettingsViewController::get_characterOptions() {
  auto list = ListW<System::Object*>::New();
  auto names = Content::Characters();
  if (names.empty()) names.push_back(getPluginConfig().Character.GetValue());
  for (auto& n : names) list->Add(reinterpret_cast<System::Object*>(StringW(Content::DisplayName(n)).convert()));
  return list;
}
StringW SettingsViewController::get_character() { return Content::DisplayName(getPluginConfig().Character.GetValue()); }
void SettingsViewController::set_character(StringW value) {
  getPluginConfig().Character.SetValue(Content::NameForDisplay(static_cast<std::string>(value)));
  RefreshCompanion();
}

bool SettingsViewController::get_noSubmit() { return getPluginConfig().DisableSubmissionOnInterference.GetValue(); }
void SettingsViewController::set_noSubmit(bool value) { getPluginConfig().DisableSubmissionOnInterference.SetValue(value); }

bool SettingsViewController::get_inSong() { return getPluginConfig().InSong.GetValue(); }
void SettingsViewController::set_inSong(bool value) {
  getPluginConfig().InSong.SetValue(value);
  RefreshCompanion();
}

bool SettingsViewController::get_takesPhotos() { return getPluginConfig().TakesPhotos.GetValue(); }
void SettingsViewController::set_takesPhotos(bool value) { getPluginConfig().TakesPhotos.SetValue(value); }

bool SettingsViewController::get_voiceSounds() { return getPluginConfig().VoiceSounds.GetValue(); }
void SettingsViewController::set_voiceSounds(bool value) { getPluginConfig().VoiceSounds.SetValue(value); }
float SettingsViewController::get_voiceVolume() { return getPluginConfig().VoiceVolume.GetValue(); }
void SettingsViewController::set_voiceVolume(float value) { getPluginConfig().VoiceVolume.SetValue(value); }
bool SettingsViewController::get_festiveOutfits() { return getPluginConfig().FestiveOutfits.GetValue(); }
void SettingsViewController::set_festiveOutfits(bool value) {
  getPluginConfig().FestiveOutfits.SetValue(value);
  RefreshCompanion();
}
bool SettingsViewController::get_showTips() { return getPluginConfig().ShowTips.GetValue(); }
void SettingsViewController::set_showTips(bool value) { getPluginConfig().ShowTips.SetValue(value); }
void SettingsViewController::tipsAgain() {
  Guard("SettingsViewController::tipsAgain", [] { Tips::ShowAgain(); });
}
void SettingsViewController::startDiary() {
  Guard("SettingsViewController::startDiary", [] {
#ifdef PALSABER_HAS_SEAL
    Seal::StartNewDiary();
#endif
    ShowDiaryRow();
  });
}
}
