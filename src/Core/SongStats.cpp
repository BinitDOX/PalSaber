#include "Core/Paths.hpp"
#include "Core/SongStats.hpp"

#include "Core/LevelPicker.hpp"
#include "Core/LevelPickerInternal.hpp"
#include "GlobalNamespace/BeatmapKey.hpp"
#include "GlobalNamespace/PlayerData.hpp"
#include "GlobalNamespace/PlayerLevelStatsData.hpp"
#include "GlobalNamespace/RankModel.hpp"
#include "GlobalNamespace/StandardLevelDetailView.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Transform.hpp"
#include "logging.hpp"
#include "metacore/shared/songs.hpp"

namespace PalSaber::SongStats {
namespace D = LevelPicker::detail;

bool Selected(Yours& out) {
  LevelPicker::Pick open;
  if (!LevelPicker::OpenNow(open)) return false;
  return D::Safe("SongStats", false, [&] {
    auto key = MetaCore::Songs::GetSelectedKey(false);
    if (!key.levelId || static_cast<std::string>(key.levelId) != open.levelId) return false;
    out = Yours{};
    out.levelId = open.levelId, out.name = open.songName;
    auto player = D::Player();
    if (!player) return false;
    auto stats = player->TryGetPlayerLevelStatsData(byref(key));
    if (stats && stats->_playCount > 0) {
      out.plays = stats->_playCount, out.highScore = stats->_highScore;
      out.rank = stats->_validScore ? (int)stats->_maxRank.value__ : -1;
      out.fullCombo = stats->_validScore && stats->_fullCombo;
    }
    return true;
  });
}

bool PageSpot(M::V3& world) {
  auto page = D::DetailPage();
  if (!page) return false;
  return D::Safe("PageSpot", false, [&] {
    if (!page->get_isActiveAndEnabled()) return false;
    auto p = page->get_transform()->get_position();
    world = M::v3(p.x, p.y, p.z);
    return true;
  });
}
}
