#include <algorithm>
#include <cctype>

#include "Core/PrivateLog.hpp"
#include "Core/LevelPicker.hpp"
#include "Core/LevelPickerInternal.hpp"
#include "GlobalNamespace/BeatmapCharacteristicSO.hpp"
#include "GlobalNamespace/BeatmapCharacteristicSegmentedControlController.hpp"
#include "GlobalNamespace/BeatmapDifficulty.hpp"
#include "GlobalNamespace/BeatmapDifficultySegmentedControlController.hpp"
#include "GlobalNamespace/BeatmapKey.hpp"
#include "GlobalNamespace/BeatmapLevel.hpp"
#include "GlobalNamespace/BeatmapLevelPack.hpp"
#include "GlobalNamespace/BeatmapLevelsModel.hpp"
#include "GlobalNamespace/BeatmapLevelsRepository.hpp"
#include "GlobalNamespace/LevelCollectionNavigationController.hpp"
#include "GlobalNamespace/LevelCollectionTableView.hpp"
#include "GlobalNamespace/LevelCollectionViewController.hpp"
#include "GlobalNamespace/LevelFilteringNavigationController.hpp"
#include "GlobalNamespace/LevelSelectionFlowCoordinator.hpp"
#include "GlobalNamespace/LevelSelectionNavigationController.hpp"
#include "GlobalNamespace/MainFlowCoordinator.hpp"
#include "GlobalNamespace/MainMenuViewController.hpp"
#include "GlobalNamespace/ResultsViewController.hpp"
#include "GlobalNamespace/SelectLevelCategoryViewController.hpp"
#include "GlobalNamespace/SoloFreePlayFlowCoordinator.hpp"
#include "GlobalNamespace/StandardLevelDetailView.hpp"
#include "GlobalNamespace/StandardLevelDetailViewController.hpp"
#include "GlobalNamespace/LoadingControl.hpp"
#include "HMUI/IconSegmentedControl.hpp"
#include "HMUI/SegmentedControl.hpp"
#include "HMUI/TableCell.hpp"
#include "HMUI/TableView.hpp"
#include "HMUI/SegmentedControlCell.hpp"
#include "UnityEngine/Component.hpp"
#include "UnityEngine/Transform.hpp"
#include "HMUI/TextSegmentedControl.hpp"
#include "HMUI/ViewController.hpp"
#include "System/Collections/Generic/IReadOnlyCollection_1.hpp"
#include "System/Collections/Generic/IReadOnlyList_1.hpp"
#include "System/Collections/Generic/List_1.hpp"
#include "System/Collections/Generic/Dictionary_2.hpp"
#include "System/Nullable_1.hpp"
#include "System/ValueTuple_2.hpp"
#include "UnityEngine/Events/UnityEvent.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/UI/Button.hpp"
#include "Utils/Rng.hpp"
#include "bsml/shared/BSML/SharedCoroutineStarter.hpp"
#include "custom-types/shared/coroutine.hpp"
#include "logging.hpp"

namespace PalSaber::LevelPicker {
using namespace detail;
using namespace GlobalNamespace;

namespace {
struct Ui {
  SoloFreePlayFlowCoordinator* solo = nullptr;
  LevelSelectionNavigationController* nav = nullptr;
  LevelCollectionTableView* table = nullptr;
  HMUI::TableView* tv = nullptr;
  StandardLevelDetailViewController* detailVC = nullptr;
  StandardLevelDetailView* detail = nullptr;
};

SoloFreePlayFlowCoordinator* Solo() {
  auto mf = MainFlow();
  if (!mf) return nullptr;
  auto solo = mf->_soloFreePlayFlowCoordinator;
  return solo ? solo.ptr() : nullptr;
}

bool SoloOpenRaw() {
  auto solo = Solo();
  if (!solo || !solo->get_isActivated() || solo->get_childFlowCoordinator()) return false;
  auto nav = solo->levelSelectionNavigationController;
  if (!nav || !nav->get_isActiveAndEnabled()) return false;
  auto top = solo->get_topViewController();
  return top && top.ptr() == static_cast<HMUI::ViewController*>(nav.ptr());
}

bool ResultsOpenRaw() {
  auto solo = Solo();
  if (!solo || !solo->get_isActivated() || solo->get_childFlowCoordinator()) return false;
  auto res = solo->_resultsViewController;
  if (!res || !res->get_isActiveAndEnabled()) return false;
  auto top = solo->get_topViewController();
  return top && top.ptr() == static_cast<HMUI::ViewController*>(res.ptr());
}

bool SoloSettledRaw() {
  if (!SoloOpenRaw()) return false;
  auto mf = MainFlow();
  return !Solo()->get_isInTransition() && !(mf && mf->get_isInTransition());
}

bool GetUi(Ui& ui) {
  if (!SoloOpenRaw()) return false;
  ui.solo = Solo();
  ui.nav = ui.solo->levelSelectionNavigationController.ptr();
  auto coll = ui.nav->_levelCollectionNavigationController;
  if (!coll) return false;
  auto collVC = coll->_levelCollectionViewController;
  auto detailVC = coll->_levelDetailViewController;
  if (!collVC || !detailVC) return false;
  auto table = collVC->_levelCollectionTableView;
  if (!table || !table->_tableView) return false;
  ui.table = table.ptr();
  ui.tv = table->_tableView.ptr();
  ui.detailVC = detailVC.ptr();
  auto detail = detailVC->_standardLevelDetailView;
  ui.detail = detail ? detail.ptr() : nullptr;
  return true;
}

template <typename F>
int FindListed(LevelCollectionTableView* table, F&& match) {
  auto list = table->_beatmapLevels;
  if (!list) return -1;
  auto obj = reinterpret_cast<Il2CppObject*>(list);
  auto klass = il2cpp_functions::object_get_class(obj);
  if (klass && klass->rank == 1) {
    ArrayW<BeatmapLevel*> arr(reinterpret_cast<Array<BeatmapLevel*>*>(obj));
    for (int i = 0; i < (int)arr.size(); i++)
      if (match(arr[i])) return i;
  } else if (klass && std::string_view(klass->name) == "List`1") {
    auto l = reinterpret_cast<System::Collections::Generic::List_1<BeatmapLevel*>*>(obj);
    auto items = l->_items;
    int n = std::min<int>(l->_size, items ? (int)items.size() : 0);
    for (int i = 0; i < n; i++)
      if (match(items[i])) return i;
  } else {
    int n = static_cast<System::Collections::Generic::IReadOnlyCollection_1<BeatmapLevel*>*>(*list)->get_Count();
    for (int i = 0; i < n; i++)
      if (match(list->get_Item(i))) return i;
  }
  return -1;
}

int RowOfLevel(BeatmapLevel* target) {
  if (!target) return -1;
  return Safe("RowOfLevel", -1, [&] {
    Ui ui;
    if (!GetUi(ui)) return -1;
    int i = FindListed(ui.table, [&](BeatmapLevel* l) { return l == target; });
    return i < 0 ? -1 : i + (ui.table->_showLevelPackHeader ? 1 : 0);
  });
}

BeatmapCharacteristicSO* FindCharacteristic(BeatmapLevel* level, std::string const& name) {
  if (!level || !level->_beatmapBasicDatas) return nullptr;
  auto dict = level->_beatmapBasicDatas;
  auto entries = dict->_entries;
  if (!entries) return nullptr;
  int count = std::min<int>(dict->_count, (int)entries.size());
  for (int i = 0; i < count; i++) {
    auto& e = entries[i];
    if (e.hashCode >= 0 && e.value && CharName(e.key.Item1.unsafePtr()) == name) return e.key.Item1.unsafePtr();
  }
  return nullptr;
}

struct Shown {
  std::string levelId, ch;
  int diff = -1;
  bool ready = false;
};
Shown ShownNow(Ui const& ui) {
  Shown s;
  if (!ui.detail) return s;
  auto key = ui.detail->get_beatmapKey();
  if (!key.levelId) return s;
  s.levelId = static_cast<std::string>(key.levelId);
  s.ch = CharName(key.beatmapCharacteristic.unsafePtr());
  s.diff = (int)key.difficulty.value__;
  s.ready = ui.detailVC->_contentIsOwnedAndReady;
  return s;
}

float Now() { return UnityEngine::Time::get_realtimeSinceStartup(); }

constexpr float kSessionIdleSeconds = 120;
constexpr float kStallSeconds = 15;

struct Session {
  bool active = false;
  bool openedSolo = false;
  Pick previous;
  float touchedAt = 0;
} session;

enum class Mode { Select, Restore, CloseSolo };
bool stayInList = false;
bool restoreScroll = true;
int generation = 0;
bool running = false;
Mode runningMode = Mode::Select;
float routineTick = 0;
int routineFrame = 0;
Done pendingDone;

enum class FocusKind { None, SoloButton, CategoryAll, Row, Difficulty, Play };
FocusKind focusKind = FocusKind::None;
int focusRow = -1;
Pick focusPick;
int cancelCount = 0;
int levelStarts = 0;
void SetFocus(FocusKind kind, int row = -1) {
  focusKind = kind;
  focusRow = row;
}

void EnsureSession() {
  if (running && runningMode != Mode::Select) return;
  if (!session.active || Now() - session.touchedAt > kSessionIdleSeconds) Begin();
  session.touchedAt = Now();
}

Done StopDriver() {
  generation++;
  running = false;
  auto done = std::move(pendingDone);
  pendingDone = nullptr;
  return done;
}

void CallDone(Done& done, bool ok, std::string const& why) {
  if (done) Safe("done callback", 0, [&] { return done(ok, why), 0; });
}

void Finish(int gen, bool ok, std::string const& why) {
  if (gen != generation) return;
  bool select = runningMode == Mode::Select;
  if (!ok) SetFocus(FocusKind::None);
  auto done = StopDriver();
  CallDone(done, ok, why);
}

bool DriverBusy() {
  if (running && Now() - routineTick > kStallSeconds && UnityEngine::Time::get_frameCount() - routineFrame > 30) {
    WARN("LevelPicker: select driver stalled: cancelled");
    auto done = StopDriver();
    CallDone(done, false, "driver stalled");
  }
  return running;
}
}

bool InMainMenu() {
  return Safe("InMainMenu", false, [] {
    auto mf = MainFlow();
    if (!mf || !mf->get_isActivated() || mf->get_childFlowCoordinator()) return false;
    auto menu = mf->_mainMenuViewController;
    if (!menu || !menu->get_isActiveAndEnabled()) return false;
    auto top = mf->get_topViewController();
    return top && top.ptr() == static_cast<HMUI::ViewController*>(menu.ptr());
  });
}

bool SoloOpen() {
  return Safe("SoloOpen", false, [] { return SoloOpenRaw(); });
}
bool SoloSettled() {
  return Safe("SoloSettled", false, [] { return SoloSettledRaw(); });
}
bool ResultsOpen() {
  return Safe("ResultsOpen", false, [] { return ResultsOpenRaw(); });
}
bool PressResultsContinue() {
  return Safe("PressResultsContinue", false, [] {
    if (!ResultsOpenRaw()) return false;
    auto mf = MainFlow();
    if (Solo()->get_isInTransition() || (mf && mf->get_isInTransition())) return false;
    Solo()->_resultsViewController->ContinueButtonPressed();
    return true;
  });
}

void Begin() {
  session = Session{};
  session.active = true;
  session.touchedAt = Now();
  Safe("Begin", 0, [] {
    Ui ui;
    if (!GetUi(ui)) return 0;
    auto shown = ShownNow(ui);
    session.previous.levelId = shown.levelId;
    session.previous.characteristic = shown.ch;
    session.previous.difficulty = shown.diff;
    return 0;
  });
}

void End() {
  session = Session{};
  SetFocus(FocusKind::None);
}

bool OpenSolo() {
  return Safe("OpenSolo", false, [] {
    if (SoloOpenRaw()) return true;
    if (!InMainMenu()) {
      WARN("LevelPicker: OpenSolo: not in the main menu");
      return false;
    }
    auto button = MainFlow()->_mainMenuViewController->_soloButton;
    if (!button || !button->IsInteractable()) {
      WARN("LevelPicker: OpenSolo: Solo button missing or disabled");
      return false;
    }
    EnsureSession();
    session.openedSolo = true;
    button->get_onClick()->Invoke();
    return true;
  });
}

bool OpenSoloWith(Pick const& pick) {
  return Safe("OpenSoloWith", false, [&] {
    if (SoloOpenRaw()) return SelectInList(pick);
    if (!InMainMenu()) {
      WARN("LevelPicker: OpenSoloWith: not in the main menu");
      return false;
    }
    auto level = FindLevel(pick.levelId);
    auto model = LevelsModel();
    auto solo = Solo();
    if (!level || !model || !solo || !model->_allLoadedBeatmapLevelsRepository) {
      WARN("LevelPicker: OpenSoloWith: level {} not found", PrivateLog::Song(pick.levelId));
      return false;
    }
    auto pack = model->_allLoadedBeatmapLevelsRepository->GetBeatmapLevelPackByBeatmapLevelId(StringW(pick.levelId));
    auto ch = FindCharacteristic(level, pick.characteristic);
    if (!pack || !ch) {
      WARN("LevelPicker: OpenSoloWith: no pack/characteristic for {}", pick.Describe());
      return false;
    }
    BeatmapKey key(ch, BeatmapDifficulty(pick.difficulty), StringW(pick.levelId));
    System::Nullable_1<SelectLevelCategoryViewController_LevelCategory> category(
        true, SelectLevelCategoryViewController_LevelCategory::All);
    solo->Setup(LevelSelectionFlowCoordinator_State::New_ctor(category, pack, byref(key), level));
    return OpenSolo();
  });
}

bool ShowAllSongs() {
  return Safe("ShowAllSongs", false, [] {
    Ui ui;
    if (!GetUi(ui)) {
      WARN("LevelPicker: ShowAllSongs: Solo not open");
      return false;
    }
    auto filtering = ui.nav->_levelFilteringNavigationController;
    auto cat = filtering ? filtering->_selectLevelCategoryViewController : nullptr;
    if (!cat) return false;
    if (cat->get_selectedLevelCategory() == SelectLevelCategoryViewController_LevelCategory::All) return true;
    auto infos = cat->_levelCategoryInfos;
    auto seg = cat->_levelFilterCategoryIconSegmentedControl;
    if (!infos || !seg) return false;
    for (int i = 0; i < (int)infos.size(); i++) {
      if (!infos[i] || infos[i]->levelCategory != SelectLevelCategoryViewController_LevelCategory::All) continue;
      EnsureSession();
      seg->SelectCellWithNumber(i);
      cat->LevelFilterCategoryIconSegmentedControlDidSelectCell(seg.ptr(), i);
      return true;
    }
    WARN("LevelPicker: ShowAllSongs: no All songs tab");
    return false;
  });
}

int RowCount() {
  return Safe("RowCount", -1, [] {
    Ui ui;
    return GetUi(ui) ? ui.tv->get_numberOfCells() : -1;
  });
}

int RowOf(Pick const& pick) {
  return Safe("RowOf", -1, [&] {
    Ui ui;
    if (!GetUi(ui)) return -1;
    int header = ui.table->_showLevelPackHeader ? 1 : 0;
    if (auto target = FindLevel(pick.levelId)) {
      int i = FindListed(ui.table, [&](BeatmapLevel* l) { return l == target; });
      if (i >= 0) return i + header;
    }
    StringW id(pick.levelId);
    int i = FindListed(ui.table, [&](BeatmapLevel* l) { return l && l->levelID == id; });
    return i < 0 ? -1 : i + header;
  });
}

int VisibleRow() {
  return Safe("VisibleRow", -1, [] {
    Ui ui;
    if (!GetUi(ui)) return -1;
    return (ui.tv->GetMinVisibleIdx() + ui.tv->GetMaxVisibleIdx()) / 2;
  });
}

bool ScrollToRow(int row, bool animated) {
  return Safe("ScrollToRow", false, [&] {
    Ui ui;
    if (!GetUi(ui)) {
      WARN("LevelPicker: ScrollToRow: Solo not open");
      return false;
    }
    int n = ui.tv->get_numberOfCells();
    if (n <= 0) return false;
    ui.tv->ScrollToCellWithIdx(std::clamp(row, 0, n - 1), HMUI::TableView_ScrollPositionType::Center, animated);
    return true;
  });
}

namespace {
bool SelectRow(Pick const& pick, bool scroll);
}
bool SelectInList(Pick const& pick) { return SelectRow(pick, true); }

int TopRow() {
  return Safe("TopRow", -1, [] {
    Ui ui;
    if (!GetUi(ui)) return -1;
    return (int)ui.tv->GetMinVisibleIdx();
  });
}

bool ScrollTopTo(int row, bool animated) {
  return Safe("ScrollTopTo", false, [&] {
    Ui ui;
    if (!GetUi(ui) || row < 0) return false;
    int n = ui.tv->get_numberOfCells();
    if (n <= 0) return false;
    ui.tv->ScrollToCellWithIdx(std::clamp(row, 0, n - 1), HMUI::TableView_ScrollPositionType::Beginning, animated);
    return true;
  });
}

namespace {
bool SelectRow(Pick const& pick, bool scroll) {
  return Safe("SelectInList", false, [&] {
    Ui ui;
    if (!GetUi(ui)) {
      WARN("LevelPicker: SelectInList: Solo not open");
      return false;
    }
    int row = RowOf(pick);
    if (row < 0) {
      WARN("LevelPicker: SelectInList: {} not in the list", pick.Describe());
      return false;
    }
    EnsureSession();
    if (scroll) ui.tv->ScrollToCellWithIdx(row, HMUI::TableView_ScrollPositionType::Center, true);
    ui.tv->SelectCellWithIdx(row, true);
    return true;
  });
}
}

bool SelectDifficulty(Pick const& pick) {
  return Safe("SelectDifficulty", false, [&] {
    Ui ui;
    if (!GetUi(ui) || !ui.detail) {
      WARN("LevelPicker: SelectDifficulty: Solo not open");
      return false;
    }
    if (ShownNow(ui).levelId != pick.levelId) return false;
    EnsureSession();
    auto charCtl = ui.detail->_beatmapCharacteristicSegmentedControlController;
    if (charCtl && CharName(charCtl->get_selectedBeatmapCharacteristic().unsafePtr()) != pick.characteristic) {
      auto list = charCtl->_currentlyAvailableBeatmapCharacteristics;
      auto seg = charCtl->_segmentedControl;
      int idx = -1;
      if (list && list->_items)
        for (int i = 0; i < std::min<int>(list->_size, (int)list->_items.size()); i++)
          if (CharName(list->_items[i].unsafePtr()) == pick.characteristic) idx = i;
      if (idx < 0 || !seg) {
        WARN("LevelPicker: SelectDifficulty: no {} tab for {}", pick.characteristic, pick.Describe());
        return false;
      }
      seg->SelectCellWithNumber(idx);
      charCtl->HandleBeatmapCharacteristicSegmentedControlDidSelectCell(seg.ptr(), idx);
    }
    auto diffCtl = ui.detail->_beatmapDifficultySegmentedControlController;
    if (!diffCtl) return false;
    if ((int)diffCtl->get_selectedDifficulty().value__ != pick.difficulty) {
      auto list = diffCtl->_difficulties;
      auto seg = diffCtl->_difficultySegmentedControl;
      int idx = -1;
      if (list && list->_items)
        for (int i = 0; i < std::min<int>(list->_size, (int)list->_items.size()); i++)
          if ((int)list->_items[i].value__ == pick.difficulty) idx = i;
      if (idx < 0 || !seg) {
        WARN("LevelPicker: SelectDifficulty: no {} for {}", pick.DifficultyName(), pick.Describe());
        return false;
      }
      seg->SelectCellWithNumber(idx);
      diffCtl->HandleDifficultySegmentedControlDidSelectCell(seg.ptr(), idx);
    }
    return true;
  });
}

bool Selected(Pick const& pick) {
  return Safe("Selected", false, [&] {
    Ui ui;
    if (!GetUi(ui)) return false;
    auto s = ShownNow(ui);
    return s.ready && s.levelId == pick.levelId && s.ch == pick.characteristic && s.diff == pick.difficulty;
  });
}

bool OpenNow(Pick& pick) {
  return Safe("OpenNow", false, [&] {
    Ui ui;
    if (!GetUi(ui)) return false;
    auto s = ShownNow(ui);
    if (!s.ready || s.levelId.empty()) return false;
    Pick p;
    if (!PickFor(s.levelId, p)) p.songName = "this one";
    p.levelId = s.levelId, p.characteristic = s.ch, p.difficulty = s.diff, p.reason = "you had it open", p.line = "pick.this.open";
    pick = p;
    return true;
  });
}
bool CanStart(Pick const& pick) {
  return Safe("CanStart", false, [&] {
    if (!Selected(pick) || !SoloSettledRaw()) return false;
    Ui ui;
    if (!GetUi(ui) || !ui.detail) return false;
    auto button = ui.detail->get_actionButton();
    return button && button->get_gameObject()->get_activeInHierarchy() && button->IsInteractable();
  });
}

bool StartSelected(Pick const& pick, bool forHerself, bool herPick) {
  return Safe("StartSelected", false, [&] {
    if (!CanStart(pick)) {
      WARN("LevelPicker: StartSelected: {} not selected or Play disabled", pick.Describe());
      return false;
    }
    Ui ui;
    if (!GetUi(ui)) return false;
    NoteCompanionStart(herPick ? pick.levelId : std::string(), forHerself);
    ui.detail->get_actionButton()->get_onClick()->Invoke();
    End();
    return true;
  });
}

namespace {
M::V3 PositionOf(UnityEngine::Component* c) { return c ? c->get_transform()->get_position() : M::v3(0, 0, 0); }

bool SegmentCell(HMUI::SegmentedControl* seg, int idx, M::V3& out) {
  if (!seg || idx < 0) return false;
  auto cells = seg->_cells;
  if (!cells || !cells->_items || idx >= std::min<int>(cells->_size, (int)cells->_items.size())) return false;
  auto cell = cells->_items[idx];
  if (!cell) return false;
  out = PositionOf(cell.ptr());
  return true;
}
}

StandardLevelDetailView* detail::DetailPage() {
  return Safe("DetailPage", (StandardLevelDetailView*)nullptr, []() -> StandardLevelDetailView* {
    Ui ui;
    return GetUi(ui) && ui.detail && ui.detail->get_isActiveAndEnabled() ? ui.detail : nullptr;
  });
}

std::string detail::DetailState() {
  return Safe("DetailState", std::string(), []() -> std::string {
    Ui ui;
    if (!GetUi(ui)) return "";
    auto lc = ui.detailVC->_loadingControl;
    bool spinner = lc && lc->_loadingContainer && lc->_loadingContainer->get_activeInHierarchy();
    if (spinner) return "loading (spinner on)";
    return ui.detailVC->_contentIsOwnedAndReady ? "ready" : "not ready";
  });
}

bool NextSongSpot(M::V3& world, char const** what) {
  return Safe("NextSongSpot", false, [&] {
    auto named = [&](char const* name) {
      if (what) *what = name;
      return true;
    };
    if (InMainMenu()) {
      auto button = MainFlow()->_mainMenuViewController->_soloButton;
      if (!button) return false;
      world = PositionOf(button.ptr());
      return named("the Solo button");
    }
    Ui ui;
    if (!GetUi(ui)) return false;
    auto play = ui.detail && ui.detail->get_isActiveAndEnabled() ? ui.detail->get_actionButton() : nullptr;
    if (play && play->get_isActiveAndEnabled() && play->IsInteractable()) {
      world = PositionOf(play.ptr());
      return named("Play");
    }
    int row = VisibleRow();
    auto cells = ui.tv->_visibleCells;
    if (cells && cells->_items)
      for (int i = 0; i < std::min<int>(cells->_size, (int)cells->_items.size()); i++) {
        auto cell = cells->_items[i];
        if (!cell || cell->get_idx() != row) continue;
        world = PositionOf(cell.ptr());
        return named("the song list");
      }
    world = PositionOf(ui.tv);
    return named("the song list (no row visible)");
  });
}

bool Focus(M::V3& world) {
  return Safe("Focus", false, [&] {
    switch (focusKind) {
      case FocusKind::None:
        return false;
      case FocusKind::SoloButton: {
        auto mf = MainFlow();
        auto menu = mf ? mf->_mainMenuViewController : nullptr;
        auto button = menu ? menu->_soloButton : nullptr;
        if (!button || !menu->get_isActiveAndEnabled()) return false;
        world = PositionOf(button.ptr());
        return true;
      }
      default:
        break;
    }
    Ui ui;
    if (!GetUi(ui)) return false;
    switch (focusKind) {
      case FocusKind::CategoryAll: {
        auto filtering = ui.nav->_levelFilteringNavigationController;
        auto cat = filtering ? filtering->_selectLevelCategoryViewController : nullptr;
        if (!cat || !cat->_levelCategoryInfos) return false;
        auto infos = cat->_levelCategoryInfos;
        for (int i = 0; i < (int)infos.size(); i++)
          if (infos[i] && infos[i]->levelCategory == SelectLevelCategoryViewController_LevelCategory::All)
            return SegmentCell(cat->_levelFilterCategoryIconSegmentedControl.ptr(), i, world);
        return false;
      }
      case FocusKind::Row: {
        auto cells = ui.tv->_visibleCells;
        if (cells && cells->_items)
          for (int i = 0; i < std::min<int>(cells->_size, (int)cells->_items.size()); i++) {
            auto cell = cells->_items[i];
            if (cell && cell->get_idx() == focusRow) {
              world = PositionOf(cell.ptr());
              return true;
            }
          }
        auto t = ui.tv->get_transform();
        float side = focusRow < ui.tv->GetMinVisibleIdx() ? 1.0f : -1.0f;
        world = M::add(t->get_position(), M::mul(t->get_up(), 0.3f * side));
        return true;
      }
      case FocusKind::Difficulty: {
        if (!ui.detail) return false;
        auto charCtl = ui.detail->_beatmapCharacteristicSegmentedControlController;
        if (charCtl && CharName(charCtl->get_selectedBeatmapCharacteristic().unsafePtr()) != focusPick.characteristic) {
          auto list = charCtl->_currentlyAvailableBeatmapCharacteristics;
          if (list && list->_items)
            for (int i = 0; i < std::min<int>(list->_size, (int)list->_items.size()); i++)
              if (CharName(list->_items[i].unsafePtr()) == focusPick.characteristic)
                return SegmentCell(charCtl->_segmentedControl.ptr(), i, world);
        }
        auto diffCtl = ui.detail->_beatmapDifficultySegmentedControlController;
        if (!diffCtl) return false;
        auto list = diffCtl->_difficulties;
        if (list && list->_items)
          for (int i = 0; i < std::min<int>(list->_size, (int)list->_items.size()); i++)
            if ((int)list->_items[i].value__ == focusPick.difficulty)
              return SegmentCell(diffCtl->_difficultySegmentedControl.ptr(), i, world);
        return false;
      }
      case FocusKind::Play: {
        auto button = ui.detail ? ui.detail->get_actionButton() : nullptr;
        if (!button) return false;
        world = PositionOf(button.ptr());
        return true;
      }
      default:
        return false;
    }
  });
}

namespace {
#define LP_NEXT_FRAME                 \
  co_yield nullptr;                   \
  if (gen != generation) co_return;   \
  routineTick = Now();                \
  routineFrame = UnityEngine::Time::get_frameCount();
#define LP_WAIT_SECONDS(s) \
  for (float _until = Now() + (s); Now() < _until;) { LP_NEXT_FRAME }
#define LP_WAIT_UNTIL(cond, s) \
  for (float _until = Now() + (s); !(cond) && Now() < _until;) { LP_NEXT_FRAME }

bool ShowsLevel(Pick const& pick) {
  return Safe("ShowsLevel", false, [&] {
    Ui ui;
    return GetUi(ui) && ShownNow(ui).levelId == pick.levelId;
  });
}

bool OnlyPlayDisabled() {
  return Safe("OnlyPlayDisabled", false, [] {
    Ui ui;
    if (!GetUi(ui) || !ui.detail) return false;
    auto practice = ui.detail->get_practiceButton();
    return practice && practice->get_gameObject()->get_activeInHierarchy() && practice->IsInteractable();
  });
}

bool PressSoloBack() {
  return Safe("PressSoloBack", false, [] {
    auto solo = Solo();
    if (!solo || !SoloOpenRaw()) return false;
    if (!SoloSettledRaw() || !solo->CanPressBackButton()) {
      return false;
    }
    solo->BackButtonWasPressed(solo->get_topViewController());
    return true;
  });
}

custom_types::Helpers::Coroutine DriverRoutine(Pick pick, int gen, bool browse, Mode mode) {
  bool restore = mode != Mode::Select;
  LP_NEXT_FRAME
  if (mode == Mode::CloseSolo) {
    LP_WAIT_UNTIL(SoloSettled(), 5.0f);
    if (SoloSettled()) PressSoloBack();
    Finish(gen, SoloOpen() == false, "closed Solo");
    co_return;
  }
  auto dwell = [&] { return browse && !restore ? Rng::Range(0.35f, 0.65f) : 0.0f; };
  BeatmapLevel* level = FindLevel(pick.levelId);
  auto listed = [&] { return level ? RowOfLevel(level) >= 0 : RowOf(pick) >= 0; };
  if (!SoloOpen()) {
    if (restore) {
      Finish(gen, false, "Solo is not open");
      co_return;
    }
    SetFocus(FocusKind::SoloButton);
    LP_WAIT_SECONDS(dwell());
    if (!OpenSolo()) {
      Finish(gen, false, "not in the main menu or Solo");
      co_return;
    }
    LP_WAIT_UNTIL(SoloOpen(), 4.0f);
    if (!SoloOpen()) {
      Finish(gen, false, "Solo did not open");
      co_return;
    }
    LP_WAIT_UNTIL(SoloSettled(), 3.0f);
    LP_WAIT_SECONDS(0.2f);
  }
#define LP_SETTLED_OR_FAIL                                \
  LP_WAIT_UNTIL(SoloSettled(), 3.0f);                     \
  if (!SoloSettled()) {                                   \
    Finish(gen, false, "Solo is mid-transition");         \
    co_return;                                            \
  }
  if (RowOf(pick) < 0 && (restore || stayInList)) {
    Finish(gen, false, "not in the list on screen");
    co_return;
  }
  if (RowOf(pick) < 0) {
    SetFocus(FocusKind::CategoryAll);
    LP_WAIT_SECONDS(dwell());
    ShowAllSongs();
    LP_WAIT_UNTIL(listed(), 4.0f);
    if (RowOf(pick) < 0) {
      Finish(gen, false, "not in the song list (possible search filter)");
      co_return;
    }
    LP_WAIT_SECONDS(0.3f);
  }
  if (browse) {
    int target = RowOf(pick), rows = RowCount();
    for (int k = Rng::RangeInt(1, 3); k > 0 && rows > 0; k--) {
      int row = std::clamp(target + Rng::RangeInt(-25, 25), 0, rows - 1);
      SetFocus(FocusKind::Row, row);
      LP_SETTLED_OR_FAIL
      ScrollToRow(row);
      LP_WAIT_SECONDS(Rng::Range(0.5f, 1.1f));
    }
    SetFocus(FocusKind::Row, target);
    ScrollToRow(target);
    LP_WAIT_SECONDS(Rng::Range(0.4f, 0.8f));
  }
  SetFocus(FocusKind::Row, RowOf(pick));
  LP_WAIT_SECONDS(dwell());
  LP_SETTLED_OR_FAIL
  if (!SelectRow(pick, !restore || restoreScroll)) {
    Finish(gen, false, "row selection failed");
    co_return;
  }
  LP_WAIT_UNTIL(ShowsLevel(pick), 3.0f);
  if (!ShowsLevel(pick)) {
    if (!restore) Exclude(pick.levelId);
    Finish(gen, false, "level did not open in the detail panel");
    co_return;
  }
  focusPick = pick;
  SetFocus(FocusKind::Difficulty);
  LP_WAIT_SECONDS(dwell());
  float lastClick = -10;
  for (float until = Now() + 5.0f; !Selected(pick) && Now() < until;) {
    if (Now() - lastClick > 0.5f && SoloSettled()) {
      lastClick = Now();
      SelectDifficulty(pick);
    }
    LP_NEXT_FRAME
  }
  if (!Selected(pick)) {
    if (!restore) Exclude(pick.levelId);
    Finish(gen, false, "difficulty not selectable or content not ready (possibly not owned)");
    co_return;
  }
  if (restore) {
    Finish(gen, true, "restored");
    co_return;
  }
  LP_WAIT_UNTIL(CanStart(pick), 1.0f);
  if (!CanStart(pick)) {
    if (!SoloSettled()) {
      Finish(gen, false, "Solo is still mid-transition");
      co_return;
    }
    bool levelsFault = OnlyPlayDisabled();
    if (levelsFault) Exclude(pick.levelId);
    Finish(gen, false, levelsFault ? "Play is disabled for this level (possibly a missing requirement)"
                                   : "Play and Practice are disabled (songs refreshing / a mod blocks Play)");
    co_return;
  }
  SetFocus(FocusKind::Play);
  Finish(gen, true, "selected");
}
#undef LP_SETTLED_OR_FAIL
#undef LP_NEXT_FRAME
#undef LP_WAIT_SECONDS
#undef LP_WAIT_UNTIL

bool StartDriver(Pick const& pick, Done done, bool browse, Mode mode) {
  generation++;
  running = true;
  runningMode = mode;
  stayInList = false;
  restoreScroll = true;
  routineTick = Now();
  routineFrame = UnityEngine::Time::get_frameCount();
  pendingDone = std::move(done);
  int gen = generation;
  bool started = Safe("StartDriver", false, [&] {
    return BSML::SharedCoroutineStarter::StartCoroutine(DriverRoutine(pick, gen, browse, mode)) != nullptr;
  });
  if (!started && gen == generation) {
    WARN("LevelPicker: driver coroutine not started");
    StopDriver();
  }
  return started;
}
}

bool Busy() { return DriverBusy() && runningMode == Mode::Select; }
bool ShowsLevelOf(Pick const& pick) { return ShowsLevel(pick); }

bool RunSelect(Pick const& pick, Done done, bool browse, bool stay) {
  if (DriverBusy()) {
    if (runningMode == Mode::Select) {
      WARN("LevelPicker: RunSelect: already running");
      return false;
    }
    StopDriver();
  }
  if (pick.levelId.empty()) return false;
  EnsureSession();
  bool ok = StartDriver(pick, std::move(done), browse, Mode::Select);
  if (ok) stayInList = stay;
  return ok;
}

int CancelCount() { return cancelCount; }

namespace detail {
void OnLevelStart() {
  levelStarts++;
  if (!running) return;
  bool select = runningMode == Mode::Select;
  auto done = StopDriver();
  End();
  CallDone(done, false, "a level started");
}
}

bool StopSelect() {
  if (!DriverBusy() || runningMode != Mode::Select) return false;
  SetFocus(FocusKind::None);
  auto done = StopDriver();
  CallDone(done, false, "stopped");
  return true;
}

void StopUndo() {
  if (running && runningMode != Mode::Select) {
    StopDriver();
  } else if (running && stayInList) {
    SetFocus(FocusKind::None);
    auto done = StopDriver();
    CallDone(done, false, "stopped");
  }
}

bool Reselect(Pick const& pick, bool scroll) {
  if (pick.levelId.empty() || DriverBusy() || !SoloSettled()) return false;
  bool ok = StartDriver(pick, nullptr, false, Mode::Restore);
  if (ok) restoreScroll = scroll;
  return ok;
}

bool UndoRunning() { return DriverBusy() && runningMode != Mode::Select; }
int UndoToken() { return UndoRunning() ? generation : 0; }
void StopUndo(int token) {
  if (token != 0 && UndoToken() == token) {
    StopDriver();
  }
}
bool SessionActive() { return session.active && Now() - session.touchedAt <= kSessionIdleSeconds; }
int LevelStarts() { return levelStarts; }

bool CancelPending() {
  cancelCount++;
  SetFocus(FocusKind::None);
  Done done;
  bool undone = Safe("CancelPending", false, [&] {
    bool undone = false;
    if (DriverBusy() && runningMode == Mode::Select) {
      done = StopDriver();
      undone = true;
    }
    if (!session.active || Now() - session.touchedAt > kSessionIdleSeconds) {
      End();
      return undone;
    }
    Session s = session;
    End();
    if (s.openedSolo) {
      if (SoloOpenRaw()) {
        if (!PressSoloBack()) StartDriver(Pick{}, nullptr, false, Mode::CloseSolo);
        return true;
      }
      if (!InMainMenu()) {
        StartDriver(Pick{}, nullptr, false, Mode::CloseSolo);
        return true;
      }
      return undone;
    }
    if (!s.previous.levelId.empty() && SoloOpenRaw() && !Selected(s.previous)) {
      StartDriver(s.previous, nullptr, false, Mode::Restore);
      return true;
    }
    return undone;
  });
  CallDone(done, false, "cancelled");
  return undone;
}

namespace {
custom_types::Helpers::Coroutine PressPlayRoutine(Pick pick) {
  int starts = levelStarts, cancels = cancelCount;
  auto stop = [&] { return levelStarts != starts || cancelCount != cancels; };
  for (int attempt = 1; attempt <= 3; attempt++) {
    for (float until = Now() + 0.5f; Now() < until && !stop();) co_yield nullptr;
    if (stop()) co_return;
    if (!StartSelected(pick, false, false)) {
      co_return;
    }
    for (float until = Now() + 1.0f; Now() < until && !stop();) co_yield nullptr;
    if (stop()) co_return;
    WARN("LevelPicker: no level started within 1 s of attempt {}{}", attempt, attempt < 3 ? ": pressing again" : ": no further attempts");
  }
}
void PressPlay(Pick const& pick) {
  Safe("PressPlay", 0, [&] { return BSML::SharedCoroutineStarter::StartCoroutine(PressPlayRoutine(pick)), 0; });
}
}

namespace {
std::string StandardDifficulties(std::string const& levelId) {
  std::string out;
  Safe("StandardDifficulties", 0, [&] {
    auto level = FindLevel(levelId);
    auto dict = level ? level->_beatmapBasicDatas : nullptr;
    if (!dict || !dict->_entries) return 0;
    auto entries = dict->_entries;
    for (int i = 0; i < std::min<int>(dict->_count, (int)entries.size()); i++) {
      auto& e = entries[i];
      if (e.hashCode >= 0 && e.value && CharName(e.key.Item1.unsafePtr()) == "Standard") out += (char)('0' + (int)e.key.Item2.value__);
    }
    return 0;
  });
  std::sort(out.begin(), out.end());
  return out;
}

}

}
