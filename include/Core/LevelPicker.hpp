#pragma once
#include <functional>
#include <string>
#include <vector>

#include "Utils/Math.hpp"

namespace PalSaber::LevelPicker {

struct Pick {
  std::string levelId;
  std::string songName, author;
  std::string characteristic = "Standard";
  int difficulty = 0;
  std::string reason;
  char const* line = "pick.this";
  bool wildcard = false;
  int plays = 0;
  float weight = 0;

  std::string DifficultyName() const;
  std::string Describe() const;
};

void InstallHooks();
int HistoryCount();

std::vector<Pick> Candidates(int max);
bool PickFor(std::string const& levelId, Pick& out);
bool WatchOnly(Pick const& p);
bool CantJoin(Pick const& p);
void Exclude(std::string const& levelId);
void Invalidate();

bool InMainMenu();
bool SoloOpen();
bool SoloSettled();
bool ResultsOpen();
bool PressResultsContinue();

void Begin();
bool OpenSolo();
bool OpenSoloWith(Pick const& pick);
bool ShowAllSongs();

int RowCount();
int RowOf(Pick const& pick);
int VisibleRow();
bool ScrollToRow(int row, bool animated = true);
bool SelectInList(Pick const& pick);
bool SelectDifficulty(Pick const& pick);
bool Selected(Pick const& pick);
bool OpenNow(Pick& pick);
bool CanStart(Pick const& pick);
bool StartSelected(Pick const& pick, bool forHerself = false, bool herPick = true);
bool StartedInPractice();
bool CancelPending();
void End();
bool StopSelect();
bool Reselect(Pick const& pick, bool scroll = true);
bool UndoRunning();
int UndoToken();
void StopUndo(int token);
bool SessionActive();
int LevelStarts();
int TopRow();
bool ScrollTopTo(int row, bool animated = true);
bool ShowsLevelOf(Pick const& pick);
int BackPresses();

using Done = std::function<void(bool ok, std::string const& why)>;
bool RunSelect(Pick const& pick, Done done, bool browse = true, bool stayInList = false);
bool Busy();
bool Focus(M::V3& world);
bool NextSongSpot(M::V3& world, char const** what = nullptr);
int CancelCount();
void StopUndo();

}
