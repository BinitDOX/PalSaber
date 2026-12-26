#include "Core/ScoreGuard.hpp"

#include "Config.hpp"
#include "Core/Song.hpp"
#include "GlobalNamespace/BeatmapDifficulty.hpp"
#include "GlobalNamespace/ColorType.hpp"
#include "GlobalNamespace/GameEnergyCounter.hpp"
#include "GlobalNamespace/RankModel.hpp"
#include "GlobalNamespace/LevelCompletionResults.hpp"
#include "GlobalNamespace/IMissionNode.hpp"
#include "GlobalNamespace/LocalLeaderboardsModel.hpp"
#include "GlobalNamespace/MissionCompletionResults.hpp"
#include "GlobalNamespace/NoteController.hpp"
#include "GlobalNamespace/NoteCutInfo.hpp"
#include "GlobalNamespace/NoteData.hpp"
#include "GlobalNamespace/PlayerAllOverallStatsData.hpp"
#include "GlobalNamespace/PlayerData.hpp"
#include "GlobalNamespace/PlayerDataModel.hpp"
#include "GlobalNamespace/PlayerHeadAndObstacleInteraction.hpp"
#include "GlobalNamespace/PlayerLevelStatsData.hpp"
#include "GlobalNamespace/SoloFreePlayFlowCoordinator.hpp"
#include "GlobalNamespace/BeatmapKey.hpp"
#include "GlobalNamespace/BeatmapLevel.hpp"
#include "GlobalNamespace/GameplayModifiers.hpp"
#include "GlobalNamespace/IReadonlyBeatmapData.hpp"
#include "GlobalNamespace/SaberType.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/Vector3.hpp"
#include "Utils/Guard.hpp"
#include "logging.hpp"
#include "main.hpp"
#include "metacore/shared/events.hpp"
#include "metacore/shared/game.hpp"
#include "Utils/SafeHook.hpp"

using namespace GlobalNamespace;

namespace PalSaber::ScoreGuard {
namespace {
bool inRun = false;
bool runInterfered = false;
bool nextRunInterfered = false;
bool herRun = false, nextHerRun = false;
bool submissionDisabled = false;
bool playing[2] = {false, false};
struct Stretch {
  bool open = false;
  float from = 0, until = -1;
  bool Covers(float t) const { return t >= from && (open || t < until); }
};
Stretch settling[2];
constexpr float kSettleGrace = 1.5f;
int skippedLogs = 0;

bool ValidColor(int c) { return c == 0 || c == 1; }

void LogSkip(char const* what) {
  if (skippedLogs++ < 20) ((void)0);
}

void SetSubmission(bool enable) {
  if (submissionDisabled == !enable) return;
  submissionDisabled = !enable;
  Guard("ScoreGuard submission", [&] { MetaCore::Game::SetScoreSubmission(MOD_ID, enable); });
}

void OnRunStarted() {
  inRun = true;
  herRun = nextHerRun;
  runInterfered = nextRunInterfered || herRun;
  nextRunInterfered = nextHerRun = false;
  skippedLogs = 0;
  if (!runInterfered) SetSubmission(true);
  for (int c = 0; c < 2; c++) {
    playing[c] = false;
    settling[c] = Stretch{};
  }
}

void OnRunEnded() { inRun = false; }

bool EnergyNeutral(int color, float noteTime) {
  return ValidColor(color) && inRun && runInterfered && submissionDisabled && settling[color].Covers(noteTime);
}
}

void Interfere() {
  bool enabled = getPluginConfig().DisableSubmissionOnInterference.GetValue();
  bool& mark = inRun ? runInterfered : nextRunInterfered;
  if (!enabled && !(inRun ? herRun : nextHerRun)) {
    static bool logged = false;
    if (!logged) ((void)0);
    logged = true;
    return;
  }
  if (!mark) ((void)0);
  mark = true;
  SetSubmission(false);
}

void HerRun(bool hers) {
  bool& mark = inRun ? herRun : nextHerRun;
  if (mark == hers) return;
  if (!hers) {
    if (inRun) return;
    nextHerRun = false;
    if (!nextRunInterfered) SetSubmission(true);
    return;
  }
  mark = true;
  if (inRun) runInterfered = true;
  SetSubmission(false);
}
bool IsHerRun() { return herRun; }

bool RunInterfered() { return inRun ? runInterfered : nextRunInterfered || nextHerRun; }

void SetCompanionPlaying(int color, bool on) {
  if (!ValidColor(color)) return;
  if (on && !playing[color]) Interfere();
  playing[color] = on;
  if (!on) SetSettling(color, false);
}

void SetSettling(int color, bool on) {
  if (!ValidColor(color)) return;
  float now = Song::Current().time;
  if (!on && !playing[color] && !settling[color].open && settling[color].until > now) {
    settling[color].until = now;
  }
  if (settling[color].open == on) return;
  auto& s = settling[color];
  s.open = on;
  float grace = !on && playing[color] ? kSettleGrace : 0;
  (on ? s.from : s.until) = on ? now - 0.15f : now + grace;
}

bool Settling(int color, float noteTime) { return ValidColor(color) && settling[color].Covers(noteTime); }

bool CompanionPlaying(int color) { return ValidColor(color) && playing[color]; }

}

namespace SG = PalSaber::ScoreGuard;

MAKE_HOOK_MATCH(PalSaber_EnergyNoteMissed, &GameEnergyCounter::HandleNoteWasMissed, void, GameEnergyCounter* self,
                NoteController* noteController) {
  bool skip = false;
  PalSaber::Guard("ScoreGuard miss", [&] {
    NoteData* data = noteController ? noteController->get_noteData() : nullptr;
    if (data) skip = SG::EnergyNeutral(data->get_colorType().value__, data->get_time());
  });
  if (!skip) PalSaber_EnergyNoteMissed(self, noteController);
}

MAKE_HOOK_MATCH(PalSaber_EnergyNoteCut, &GameEnergyCounter::HandleNoteWasCut, void, GameEnergyCounter* self,
                NoteController* noteController, ByRef<NoteCutInfo> info) {
  bool skip = false;
  PalSaber::Guard("ScoreGuard cut", [&] {
    NoteData* data = info->noteData;
    if (!data) return;
    bool bomb = data->get_gameplayType() == NoteData_GameplayType::Bomb;
    float t = data->get_time();
    if (!SG::EnergyNeutral(info->saberType.value__, t) && (bomb || !SG::EnergyNeutral(data->get_colorType().value__, t))) return;
    skip = bomb || !info->get_allIsOK();
  });
  if (!skip) PalSaber_EnergyNoteCut(self, noteController, info);
}

MAKE_HOOK_MATCH(PalSaber_HeadInWalls, &PlayerHeadAndObstacleInteraction::RefreshIntersectingObstacles, void,
                PlayerHeadAndObstacleInteraction* self, UnityEngine::Vector3 worldPos) {
  if (SG::herRun && SG::inRun && SG::playing[0] && SG::playing[1]) worldPos = {0, 1000, 0};
  PalSaber_HeadInWalls(self, worldPos);
}

MAKE_HOOK_MATCH(PalSaber_StatsUpdateScore, &PlayerLevelStatsData::UpdateScoreData, void, PlayerLevelStatsData* self,
                int score, int maxCombo, bool fullCombo, RankModel_Rank rank) {
  if (SG::runInterfered) return SG::LogSkip("high score");
  PalSaber_StatsUpdateScore(self, score, maxCombo, fullCombo, rank);
}

MAKE_HOOK_MATCH(PalSaber_StatsSoloProcess, &SoloFreePlayFlowCoordinator::ProcessLevelCompletionResultsAfterLevelDidFinish,
                void, SoloFreePlayFlowCoordinator* self, LevelCompletionResults* results,
                IReadonlyBeatmapData* transformedBeatmapData, BeatmapKey beatmapKey, BeatmapLevel* beatmapLevel,
                GameplayModifiers* modifiers, bool practice) {
  PlayerLevelStatsData* stats = nullptr;
  int playCount = 0;
  if (SG::runInterfered) {
    PalSaber::Guard("ScoreGuard play count (before)", [&] {
      auto model = self->playerDataModel;
      PlayerData* data = model ? model->get_playerData() : nullptr;
      stats = data ? data->GetOrCreatePlayerLevelStatsData(byref(beatmapKey)) : nullptr;
      if (stats) playCount = stats->_playCount;
    });
  }
  PalSaber_StatsSoloProcess(self, results, transformedBeatmapData, beatmapKey, beatmapLevel, modifiers, practice);
  if (stats) {
    PalSaber::Guard("ScoreGuard play count (after)", [&] {
      if (stats->_playCount == playCount) return;
      stats->_playCount = playCount;
      SG::LogSkip("play count");
      if (auto model = self->playerDataModel) model->Save();
    });
  }
}

MAKE_HOOK_MATCH(PalSaber_StatsSoloOverall, &PlayerAllOverallStatsData::UpdateSoloFreePlayOverallStatsData, void,
                PlayerAllOverallStatsData* self, LevelCompletionResults* results, BeatmapDifficulty difficulty) {
  if (SG::runInterfered) return SG::LogSkip("solo overall stats");
  PalSaber_StatsSoloOverall(self, results, difficulty);
}

MAKE_HOOK_MATCH(PalSaber_StatsCampaignOverall, &PlayerAllOverallStatsData::UpdateCampaignOverallStatsData, void,
                PlayerAllOverallStatsData* self, MissionCompletionResults* results, IMissionNode* missionNode) {
  if (SG::runInterfered) return SG::LogSkip("campaign overall stats");
  PalSaber_StatsCampaignOverall(self, results, missionNode);
}

MAKE_HOOK_MATCH(PalSaber_StatsPartyOverall, &PlayerAllOverallStatsData::UpdatePartyFreePlayOverallStatsData, void,
                PlayerAllOverallStatsData* self, LevelCompletionResults* results, BeatmapDifficulty difficulty) {
  if (SG::runInterfered) return SG::LogSkip("party overall stats");
  PalSaber_StatsPartyOverall(self, results, difficulty);
}

MAKE_HOOK_MATCH(PalSaber_StatsLocalLeaderboard,
                static_cast<void (LocalLeaderboardsModel::*)(StringW, LocalLeaderboardsModel_LeaderboardType, StringW,
                                                             int, bool)>(&LocalLeaderboardsModel::AddScore),
                void, LocalLeaderboardsModel* self, StringW leaderboardId, LocalLeaderboardsModel_LeaderboardType type,
                StringW playerName, int score, bool fullCombo) {
  if (SG::runInterfered) return SG::LogSkip("local leaderboard entry");
  PalSaber_StatsLocalLeaderboard(self, leaderboardId, type, playerName, score, fullCombo);
}

void PalSaber::ScoreGuard::InstallHooks() {
  MetaCore::Events::AddCallback(MetaCore::Events::GameplaySceneStarted, [] { OnRunStarted(); });
  MetaCore::Events::AddCallback(MetaCore::Events::GameplaySceneEnded, [] { OnRunEnded(); });
  PALSABER_INSTALL_HOOK(Logger, PalSaber_EnergyNoteMissed);
  PALSABER_INSTALL_HOOK(Logger, PalSaber_EnergyNoteCut);
  PALSABER_INSTALL_HOOK(Logger, PalSaber_HeadInWalls);
  PALSABER_INSTALL_HOOK(Logger, PalSaber_StatsUpdateScore);
  PALSABER_INSTALL_HOOK(Logger, PalSaber_StatsSoloProcess);
  PALSABER_INSTALL_HOOK(Logger, PalSaber_StatsSoloOverall);
  PALSABER_INSTALL_HOOK(Logger, PalSaber_StatsPartyOverall);
  PALSABER_INSTALL_HOOK(Logger, PalSaber_StatsCampaignOverall);
  PALSABER_INSTALL_HOOK(Logger, PalSaber_StatsLocalLeaderboard);
}
