#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Core/PrivateLog.hpp"
#include "Core/LevelPicker.hpp"
#include "Core/MapKind.hpp"
#include "beatsaber-hook/shared/utils/typedefs.h"
#include "beatsaber-hook/shared/utils/il2cpp-utils-exceptions.hpp"
#include "logging.hpp"

namespace GlobalNamespace {
class MainFlowCoordinator;
class BeatmapLevelsModel;
class BeatmapLevel;
class BeatmapCharacteristicSO;
class PlayerData;
class StandardLevelDetailView;
}

namespace PalSaber::LevelPicker::detail {
GlobalNamespace::MainFlowCoordinator* MainFlow();
GlobalNamespace::BeatmapLevelsModel* LevelsModel();
GlobalNamespace::PlayerData* Player();
GlobalNamespace::StandardLevelDetailView* DetailPage();
std::string DetailState();
GlobalNamespace::BeatmapLevel* FindLevel(std::string const& levelId);
std::string CharName(GlobalNamespace::BeatmapCharacteristicSO* characteristic);
std::vector<std::pair<std::string, int>> KeysOf(GlobalNamespace::BeatmapLevel* level);

void NoteCompanionStart(std::string const& levelId, bool forHerself);
extern bool lastPractice;
bool IsExcluded(std::string const& levelId);
bool MapFiles(GlobalNamespace::BeatmapLevel* level, std::string const& characteristic, int difficulty,
              std::string& folder, MapKind::Difficulty& info);
void NoteMapKind(std::string const& levelId, std::string const& characteristic, int difficulty, bool customGeometry);
void OnLevelStart();
void InstallBackButtonWatch();

template <typename T, typename F>
T Safe(std::string_view where, T fallback, F&& fn) {
  static int logged = 0;
  try {
    return fn();
  } catch (Il2CppExceptionWrapper const& e) {
    if (logged++ < 5) ERROR("LevelPicker {} failed: {}", where, PrivateLog::Scrub(il2cpp_utils::ExceptionToString(e.ex)));
  } catch (std::exception const& e) {
    if (logged++ < 5) ERROR("LevelPicker {} failed: {}", where, PrivateLog::Scrub(e.what()));
  } catch (...) {
    if (logged++ < 5) ERROR("LevelPicker {} failed: unknown exception", where);
  }
  return fallback;
}
}
