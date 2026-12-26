#include "UI/ViewControllers/ReleasesViewController.hpp"

#include <sstream>

#include "Config.hpp"
#include "HMUI/Touchable.hpp"
#include "Updates/Source.hpp"
#include "UnityEngine/Application.hpp"
#include "UnityEngine/Color.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Time.hpp"
#include "Utils/Guard.hpp"
#include "assets.hpp"
#include "bsml/shared/BSML.hpp"
#include "bsml/shared/Helpers/extension.hpp"

DEFINE_TYPE(PalSaber::UI::ViewControllers, ReleaseCell);
DEFINE_TYPE(PalSaber::UI::ViewControllers, ReleasesViewController);

namespace PalSaber::UI::ViewControllers {
namespace {
using Updates::Screen;

Updates::Pane pane;
Screen shown;
bool sampleShown = false;
float nextLook = 0;

double Now() { return UnityEngine::Time::get_realtimeSinceStartup(); }
UnityEngine::Color Grey(float v, float a = 1) { return {v, v, v, a}; }

void SetActive(auto component, bool on) {
  if (component) component->get_gameObject()->SetActive(on);
}
void SetText(UnityW<TMPro::TextMeshProUGUI> t, std::string const& s) {
  if (t) t->set_text(s);
}

void Ask() {
  Updates::AskReleases([](Updates::Answer const& a) { pane.Answered(a, Now()); });
}

void SetUp() {
  pane.ask = Ask;
  pane.begin = Updates::BeginInstall;
  pane.autoUpdate = [] { return getPluginConfig().AutoUpdate.GetValue(); };
  pane.setAutoUpdate = [](bool on) { getPluginConfig().AutoUpdate.SetValue(on); };
  pane.canInstall = Updates::CanInstall(), pane.needsFile = true, pane.SetProgress(Updates::GetProgress());
  pane.remark = [](Updates::Version const& v) { return Updates::HadTrouble(v) ? "This version had a problem here before." : ""; };
  pane.Versions(VERSION, static_cast<std::string>(UnityEngine::Application::get_version()));
}
}

ReleaseCell* ReleaseCell::Get(HMUI::TableView* tableView) {
  constexpr char const* kId = "PalSaberReleaseCell";
  if (auto old = tableView->DequeueReusableCellForIdentifier(kId)) return old.cast<ReleaseCell>().ptr();
  auto cell = UnityEngine::GameObject::New_ctor(kId)->AddComponent<ReleaseCell*>();
  cell->set_interactable(true);
  cell->set_reuseIdentifier(kId);
  BSML::parse_and_construct(std::string_view(Assets::ReleaseCell_bsml), cell->get_transform(), cell);
  cell->get_gameObject()->AddComponent<HMUI::Touchable*>();
  return cell;
}

void ReleaseCell::Set(Updates::Row const& row) {
  bool fits = row.needs.empty();
  if (versionText) {
    versionText->set_text(row.version);
    versionText->set_color(Grey(fits ? 1.0f : 0.6f));
  }
  if (tagText) {
    tagText->set_text(row.tag);
    tagText->set_color(row.tag == "Latest" ? UnityEngine::Color(0.35f, 0.95f, 0.9f, 1)
                       : row.tag == "After restart" ? UnityEngine::Color(1.0f, 0.83f, 0.47f, 1)
                                                    : Grey(1));
  }
  if (dateText) {
    dateText->set_text(row.date);
    dateText->set_color(Grey(fits ? 0.75f : 0.6f));
  }
  if (needsText) {
    needsText->set_text(row.needs);
    needsText->set_color(Grey(0.7f));
  }
  RefreshBg();
}

void ReleaseCell::RefreshBg() {
  if (!bgContainer) return;
  bgContainer->set_color(get_selected()      ? UnityEngine::Color(0.0f, 0.4f, 0.8f, 0.85f)
                         : get_highlighted() ? UnityEngine::Color(1, 1, 1, 0.25f)
                                             : UnityEngine::Color(0, 0, 0, 0.45f));
}
void ReleaseCell::SelectionDidChange(HMUI::SelectableCell_TransitionType) { RefreshBg(); }
void ReleaseCell::HighlightDidChange(HMUI::SelectableCell_TransitionType) { RefreshBg(); }

void ReleasesViewController::DidActivate(bool firstActivation, bool, bool) {
  Guard("ReleasesViewController::DidActivate", [&] {
    if (firstActivation) {
      BSML::parse_and_construct(std::string_view(Assets::Releases_bsml), get_transform(), this);
      if (releaseList && releaseList->tableView)
        releaseList->tableView->SetDataSource(reinterpret_cast<HMUI::TableView::IDataSource*>(this), false);
      SetActive(autoRow, Updates::CanInstall()), SetActive(autoLater, !Updates::CanInstall());
      if (notesPage && notesPage->_text) {
        notesPage->_text->set_richText(false);
        notesPage->_text->set_fontSize(3.6f);
      }
    }
    SetUp();
    pane.Open(Now());
    Draw(true);
  });
}

void ReleasesViewController::Update() {
  float now = UnityEngine::Time::get_realtimeSinceStartup();
  if (now < nextLook) return;
  nextLook = now + 0.25f;
  Guard("ReleasesViewController::Update", [&] {
    pane.SetProgress(Updates::GetProgress());
    pane.Tick(Now());
    Draw(false);
  });
}

void ReleasesViewController::Draw(bool all) {
  Screen old = std::exchange(shown, pane.Show(Now()));
  Screen const& s = shown;
  bool list = s.kind == Screen::Kind::List, loading = s.kind == Screen::Kind::Loading;
  if (all || old.kind != s.kind) {
    SetActive(listState, list);
    SetActive(messageState, !list);
    SetActive(loadingRow, loading);
    all = true;
  }
  constexpr bool isSample = false;
  if (all || sampleShown != isSample) {
    sampleShown = isSample;
    SetText(installedText, isSample ? "SAMPLE LIST, not real" : std::string("You have PalSaber ") + VERSION);
  }
  if (!list) {
    if (all || old.text.empty() != s.text.empty()) SetActive(messageText, !s.text.empty());
    if (all || old.retry.empty() != s.retry.empty()) SetActive(retryRow, !s.retry.empty());
    if (all || old.title != s.title) SetText(messageTitle, s.title);
    if (all || old.text != s.text) SetText(messageText, s.text);
    if (retryButton && (all || old.retry != s.retry || old.canRetry != s.canRetry)) {
      BSML::Helpers::SetButtonText(retryButton, s.retry);
      retryButton->set_interactable(s.canRetry);
    }
    return;
  }
  if (auto table = releaseList ? releaseList->tableView : nullptr) {
    bool rows = all || old.rows.size() != s.rows.size();
    for (size_t i = 0; !rows && i < s.rows.size(); i++)
      rows = old.rows[i].version != s.rows[i].version || old.rows[i].date != s.rows[i].date ||
             old.rows[i].tag != s.rows[i].tag || old.rows[i].needs != s.rows[i].needs;
    if (rows) table->ReloadData();
    if (rows || old.selected != s.selected) {
      table->ClearSelection();
      if (s.selected >= 0) {
        table->SelectCellWithIdx(s.selected, false);
        if (rows) table->ScrollToCellWithIdx(s.selected, HMUI::TableView::ScrollPositionType::Center, false);
      }
    }
  }
  if (all || old.head != s.head) SetText(headText, s.head);
  if (all || old.headTag != s.headTag) SetText(headTag, s.headTag);
  if (notesPage && (all || old.notes != s.notes || old.head != s.head)) {
    notesPage->SetText(s.notes);
    notesPage->ScrollTo(0, false);
  }
  if (all || old.caption != s.caption) SetText(captionText, s.caption);
  if (all || old.back != s.back) SetActive(backButton, !s.back.empty());
  if (installButton && (all || old.button != s.button || old.canPress != s.canPress)) {
    BSML::Helpers::SetButtonText(installButton, s.button);
    installButton->set_interactable(s.canPress);
  }
}

void ReleasesViewController::OnSelect(HMUI::TableView*, int idx) {
  Guard("ReleasesViewController::OnSelect", [&] {
    pane.Select(idx);
    Draw(false);
  });
}
void ReleasesViewController::OnRetry() {
  Guard("ReleasesViewController::OnRetry", [&] {
    pane.Retry(Now());
    Draw(false);
  });
}
void ReleasesViewController::OnInstall() {
  Guard("ReleasesViewController::OnInstall", [&] {
    pane.Press();
    if (autoToggle) autoToggle->set_Value(get_autoUpdate());
    Draw(false);
  });
}
void ReleasesViewController::OnBack() {
  Guard("ReleasesViewController::OnBack", [&] {
    pane.Back();
    Draw(false);
  });
}

float ReleasesViewController::CellSize() { return 10.5f; }
int ReleasesViewController::NumberOfCells() { return static_cast<int>(shown.rows.size()); }
HMUI::TableCell* ReleasesViewController::CellForIdx(HMUI::TableView* tableView, int idx) {
  auto cell = ReleaseCell::Get(tableView);
  if (idx >= 0 && idx < static_cast<int>(shown.rows.size())) cell->Set(shown.rows[idx]);
  return cell;
}

bool ReleasesViewController::get_autoUpdate() { return Updates::CanInstall() && getPluginConfig().AutoUpdate.GetValue(); }
void ReleasesViewController::set_autoUpdate(bool value) {
  if (!Updates::CanInstall()) return;
  getPluginConfig().AutoUpdate.SetValue(value);
  Guard("ReleasesViewController::set_autoUpdate", [&] { Draw(false); });
}
}
