#pragma once
#include "HMUI/ImageView.hpp"
#include "HMUI/SelectableCell.hpp"
#include "HMUI/TableCell.hpp"
#include "HMUI/TableView.hpp"
#include "HMUI/TextPageScrollView.hpp"
#include "HMUI/ViewController.hpp"
#include "TMPro/TextMeshProUGUI.hpp"
#include "UnityEngine/UI/Button.hpp"
#include "UnityEngine/UI/HorizontalOrVerticalLayoutGroup.hpp"
#include "bsml/shared/BSML/Components/CustomListTableData.hpp"
#include "bsml/shared/BSML/Components/Settings/ToggleSetting.hpp"
#include "bsml/shared/macros.hpp"
#include "custom-types/shared/macros.hpp"

namespace PalSaber::Updates {
struct Row;
}

DECLARE_CLASS_CODEGEN(PalSaber::UI::ViewControllers, ReleaseCell, HMUI::TableCell) {
  DECLARE_INSTANCE_FIELD(HMUI::ImageView*, bgContainer);
  DECLARE_INSTANCE_FIELD(TMPro::TextMeshProUGUI*, versionText);
  DECLARE_INSTANCE_FIELD(TMPro::TextMeshProUGUI*, tagText);
  DECLARE_INSTANCE_FIELD(TMPro::TextMeshProUGUI*, dateText);
  DECLARE_INSTANCE_FIELD(TMPro::TextMeshProUGUI*, needsText);

  DECLARE_OVERRIDE_METHOD_MATCH(void, SelectionDidChange, &HMUI::SelectableCell::SelectionDidChange,
                                HMUI::SelectableCell_TransitionType transitionType);
  DECLARE_OVERRIDE_METHOD_MATCH(void, HighlightDidChange, &HMUI::SelectableCell::HighlightDidChange,
                                HMUI::SelectableCell_TransitionType transitionType);

 public:
  static ReleaseCell* Get(HMUI::TableView* tableView);
  void Set(Updates::Row const& row);
  void RefreshBg();
};

DECLARE_CLASS_CODEGEN_INTERFACES(PalSaber::UI::ViewControllers, ReleasesViewController, HMUI::ViewController,
                                 HMUI::TableView::IDataSource*) {
  DECLARE_OVERRIDE_METHOD_MATCH(void, DidActivate, &HMUI::ViewController::DidActivate, bool firstActivation,
                                bool addedToHierarchy, bool screenSystemEnabling);
  DECLARE_INSTANCE_METHOD(void, Update);

  DECLARE_BSML_PROPERTY(bool, autoUpdate);
  DECLARE_INSTANCE_FIELD(UnityW<BSML::ToggleSetting>, autoToggle);
  DECLARE_INSTANCE_FIELD(UnityW<UnityEngine::UI::HorizontalOrVerticalLayoutGroup>, autoRow);
  DECLARE_INSTANCE_FIELD(UnityW<TMPro::TextMeshProUGUI>, autoLater);
  DECLARE_INSTANCE_FIELD(UnityW<TMPro::TextMeshProUGUI>, installedText);
  DECLARE_INSTANCE_FIELD(UnityW<UnityEngine::UI::HorizontalOrVerticalLayoutGroup>, messageState);
  DECLARE_INSTANCE_FIELD(UnityW<UnityEngine::UI::HorizontalOrVerticalLayoutGroup>, loadingRow);
  DECLARE_INSTANCE_FIELD(UnityW<UnityEngine::UI::HorizontalOrVerticalLayoutGroup>, retryRow);
  DECLARE_INSTANCE_FIELD(UnityW<TMPro::TextMeshProUGUI>, messageTitle);
  DECLARE_INSTANCE_FIELD(UnityW<TMPro::TextMeshProUGUI>, messageText);
  DECLARE_INSTANCE_FIELD(UnityW<UnityEngine::UI::Button>, retryButton);
  DECLARE_INSTANCE_FIELD(UnityW<UnityEngine::UI::HorizontalOrVerticalLayoutGroup>, listState);
  DECLARE_INSTANCE_FIELD(UnityW<BSML::CustomListTableData>, releaseList);
  DECLARE_INSTANCE_FIELD(UnityW<TMPro::TextMeshProUGUI>, headText);
  DECLARE_INSTANCE_FIELD(UnityW<TMPro::TextMeshProUGUI>, headTag);
  DECLARE_INSTANCE_FIELD(UnityW<HMUI::TextPageScrollView>, notesPage);
  DECLARE_INSTANCE_FIELD(UnityW<TMPro::TextMeshProUGUI>, captionText);
  DECLARE_INSTANCE_FIELD(UnityW<UnityEngine::UI::Button>, backButton);
  DECLARE_INSTANCE_FIELD(UnityW<UnityEngine::UI::Button>, installButton);

  DECLARE_INSTANCE_METHOD(void, OnSelect, HMUI::TableView* table, int idx);
  DECLARE_INSTANCE_METHOD(void, OnRetry);
  DECLARE_INSTANCE_METHOD(void, OnInstall);
  DECLARE_INSTANCE_METHOD(void, OnBack);

  DECLARE_OVERRIDE_METHOD_MATCH(float, CellSize, &HMUI::TableView::IDataSource::CellSize);
  DECLARE_OVERRIDE_METHOD_MATCH(int, NumberOfCells, &HMUI::TableView::IDataSource::NumberOfCells);
  DECLARE_OVERRIDE_METHOD_MATCH(HMUI::TableCell*, CellForIdx, &HMUI::TableView::IDataSource::CellForIdx,
                                HMUI::TableView* tableView, int idx);

 public:
  void Draw(bool all);
};
