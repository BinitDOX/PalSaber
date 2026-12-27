#include "Core/Paths.hpp"
#include "Core/PrivateLog.hpp"
#include "Core/LevelPicker.hpp"
#include "Core/CoachMaps.hpp"
#include "Core/MenuUi.hpp"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <atomic>
#include <map>
#include <mutex>
#include <thread>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

#include "Core/LevelPickerInternal.hpp"
#include "GlobalNamespace/BeatmapCharacteristicSO.hpp"
#include "GlobalNamespace/BeatmapDifficulty.hpp"
#include "GlobalNamespace/BeatmapKey.hpp"
#include "GlobalNamespace/BeatmapLevel.hpp"
#include "GlobalNamespace/BeatmapBasicData.hpp"
#include "GlobalNamespace/BeatmapLevelPack.hpp"
#include "GlobalNamespace/BeatmapLevelsEntitlementModel.hpp"
#include "GlobalNamespace/BeatmapLevelsModel.hpp"
#include "GlobalNamespace/BeatmapLevelsRepository.hpp"
#include "GlobalNamespace/EntitlementStatus.hpp"
#include "GlobalNamespace/FileSystemPreviewMediaData.hpp"
#include "GlobalNamespace/IPreviewMediaData.hpp"
#include "GlobalNamespace/MainFlowCoordinator.hpp"
#include "GlobalNamespace/PlayerData.hpp"
#include "GlobalNamespace/PlayerDataModel.hpp"
#include "GlobalNamespace/PlayerLevelStatsData.hpp"
#include "GlobalNamespace/SinglePlayerLevelSelectionFlowCoordinator.hpp"
#include "System/Action.hpp"
#include "System/Collections/Generic/Dictionary_2.hpp"
#include "System/Collections/Generic/HashSet_1.hpp"
#include "System/Threading/CancellationToken.hpp"
#include "System/Threading/Tasks/Task_1.hpp"
#include "System/ValueTuple_2.hpp"
#include "UnityEngine/Time.hpp"
#include "Utils/Guard.hpp"
#include "Utils/Rng.hpp"
#include "beatsaber-hook/shared/rapidjson/include/rapidjson/document.h"
#include "beatsaber-hook/shared/rapidjson/include/rapidjson/stringbuffer.h"
#include "beatsaber-hook/shared/rapidjson/include/rapidjson/writer.h"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "bsml/shared/Helpers/getters.hpp"
#include "Core/Tempo.hpp"
#include "Utils/ReadFile.hpp"
#include "Utils/SafeJson.hpp"
#include "Core/SongName.hpp"
#include "logging.hpp"
#include "Core/SealedFiles.hpp"
#include "main.hpp"
#include "Utils/SafeHook.hpp"

namespace PalSaber::LevelPicker {
using namespace detail;

namespace {
constexpr int kMaxHistory = 1000;
constexpr float kWildcardChance = 0.2f;
constexpr float kStatsRefreshSeconds = 15;
constexpr int64_t kJustPlayedSeconds = 45 * 60;
constexpr double kWhileDays = 30;
constexpr double kHistoryTrustDays = 14;
constexpr float kCompanionPlayWeight = 0.5f;
}

std::string Pick::DifficultyName() const {
  static const char* names[] = {"Easy", "Normal", "Hard", "Expert", "Expert+"};
  return difficulty >= 0 && difficulty <= 4 ? names[difficulty] : "?";
}

std::string Pick::Describe() const {
  std::string s = PrivateLog::Song(songName.empty() ? levelId : songName);
  s += " [" + DifficultyName() + " " + characteristic + "]";
  if (!reason.empty()) s += " (" + reason + ")";
  return s;
}

namespace detail {
GlobalNamespace::MainFlowCoordinator* MainFlow() {
  return Safe("MainFlow", (GlobalNamespace::MainFlowCoordinator*)nullptr, []() -> GlobalNamespace::MainFlowCoordinator* {
    static auto* cached = new SafePtrUnity<GlobalNamespace::MainFlowCoordinator>();
    if (!*cached) *cached = BSML::Helpers::GetMainFlowCoordinator();
    return *cached ? cached->ptr() : nullptr;
  });
}

GlobalNamespace::BeatmapLevelsModel* LevelsModel() {
  auto mf = MainFlow();
  return mf ? Safe("LevelsModel", (GlobalNamespace::BeatmapLevelsModel*)nullptr, [&] { return mf->_beatmapLevelsModel; })
            : nullptr;
}

GlobalNamespace::PlayerData* Player() {
  auto mf = MainFlow();
  if (!mf) return nullptr;
  return Safe("Player", (GlobalNamespace::PlayerData*)nullptr, [&]() -> GlobalNamespace::PlayerData* {
    auto model = mf->_playerDataModel;
    return model ? model->get_playerData() : nullptr;
  });
}

GlobalNamespace::BeatmapLevel* FindLevel(std::string const& levelId) {
  auto model = LevelsModel();
  if (!model || levelId.empty()) return nullptr;
  return Safe("FindLevel", (GlobalNamespace::BeatmapLevel*)nullptr, [&]() -> GlobalNamespace::BeatmapLevel* {
    auto repo = model->_allLoadedBeatmapLevelsRepository;
    if (!repo) return nullptr;
    GlobalNamespace::BeatmapLevel* level = nullptr;
    if (!repo->TryGetBeatmapLevelById(StringW(levelId), byref(level))) return nullptr;
    return level;
  });
}

std::string CharName(GlobalNamespace::BeatmapCharacteristicSO* characteristic) {
  if (!characteristic) return "";
  return Safe("CharName", std::string(), [&] {
    StringW name = characteristic->get_serializedName();
    return name ? static_cast<std::string>(name) : std::string();
  });
}

std::vector<std::pair<std::string, int>> KeysOf(GlobalNamespace::BeatmapLevel* level) {
  std::vector<std::pair<std::string, int>> keys;
  if (!level) return keys;
  Safe("KeysOf", 0, [&] {
    auto dict = level->_beatmapBasicDatas;
    if (!dict) return 0;
    auto entries = dict->_entries;
    if (!entries) return 0;
    int count = std::min<int>(dict->_count, (int)entries.size());
    for (int i = 0; i < count; i++) {
      auto& e = entries[i];
      if (e.hashCode < 0 || !e.value) continue;
      auto ch = CharName(e.key.Item1.unsafePtr());
      if (!ch.empty()) keys.emplace_back(ch, (int)e.key.Item2.value__);
    }
    return 0;
  });
  return keys;
}
}

namespace {
constexpr int kHistoryVersion = 1;
std::string HistoryPath() { return Paths::Data() + "history.json"; }

struct Play {
  std::string id, ch;
  int diff = 0;
  int64_t t = 0;
  bool pal = false;
  bool geo = false;
};

std::vector<Play> history;
bool historyLoaded = false;
bool historyReadOnly = false;
int historyVersion = 0;

bool historyLocked = false;
int historyTaken = -1;
std::vector<Play> sessionPlays;
size_t sessionSent = 0;

bool ParseHistory(std::string const& text, std::vector<Play>& out, bool& newer) {
  rapidjson::Document d;
  SafeJson::Parse(d, text);
  newer = !d.HasParseError() && d.IsObject() && d.HasMember("version") && d["version"].IsInt() && d["version"].GetInt() > kHistoryVersion;
  if (newer) return true;
  bool ok = !d.HasParseError() && d.IsObject() && d.HasMember("version") && d["version"].IsInt() &&
            d["version"].GetInt() == kHistoryVersion && d.HasMember("plays") && d["plays"].IsArray();
  if (!ok) return false;
  for (auto const& p : d["plays"].GetArray()) {
    if (!p.IsObject() || !p.HasMember("id") || !p["id"].IsString() || !p.HasMember("t") || !p["t"].IsInt64()) continue;
    Play play;
    play.id = p["id"].GetString();
    play.ch = p.HasMember("c") && p["c"].IsString() ? p["c"].GetString() : "Standard";
    play.diff = p.HasMember("d") && p["d"].IsInt() ? std::clamp(p["d"].GetInt(), 0, 4) : 0;
    play.t = p["t"].GetInt64();
    play.pal = p.HasMember("pal") && p["pal"].IsBool() && p["pal"].GetBool();
    play.geo = p.HasMember("geo") && p["geo"].IsBool() && p["geo"].GetBool();
    out.push_back(std::move(play));
  }
  if ((int)out.size() > kMaxHistory) out.erase(out.begin(), out.end() - kMaxHistory);
  return true;
}
std::string SerializeHistory(std::vector<Play> const& plays) {
  rapidjson::StringBuffer sb;
  rapidjson::Writer<rapidjson::StringBuffer> w(sb);
  w.StartObject();
  w.Key("version");
  w.Int(kHistoryVersion);
  w.Key("plays");
  w.StartArray();
  for (auto const& p : plays) {
    w.StartObject();
    w.Key("id");
    w.String(p.id.c_str(), (rapidjson::SizeType)p.id.size());
    w.Key("c");
    w.String(p.ch.c_str(), (rapidjson::SizeType)p.ch.size());
    w.Key("d");
    w.Int(p.diff);
    w.Key("t");
    w.Int64(p.t);
    if (p.pal) {
      w.Key("pal");
      w.Bool(true);
    }
    if (p.geo) {
      w.Key("geo");
      w.Bool(true);
    }
    w.EndObject();
  }
  w.EndArray();
  w.EndObject();
  return std::string(sb.GetString(), sb.GetSize());
}
void Append(std::vector<Play>& to, Play const& p) {
  to.push_back(p);
  if ((int)to.size() > kMaxHistory) to.erase(to.begin(), to.end() - kMaxHistory);
}

void SaveHistory();
void LoadHistory() {
  if (historyLoaded && historyTaken == SealedFiles::Generation(HistoryPath())) return;
  Seal::Loaded r;
  int gen = 0;
  if (!SealedFiles::Take(HistoryPath(), r, &gen)) return;
  bool again = historyLoaded;
  historyLoaded = true, historyTaken = gen;
  historyReadOnly = r.state == Seal::State::ReadOnly, historyLocked = r.state == Seal::State::Locked;
  history.clear();
  historyVersion++;
  if (again) sessionPlays.erase(sessionPlays.begin(), sessionPlays.begin() + (long)std::min(sessionSent, sessionPlays.size())), sessionSent = 0;
  bool newer = false;
  if (!r.text.empty() && !ParseHistory(r.text, history, newer)) {
    history.clear();
    if (historyReadOnly || historyLocked) historyReadOnly = true, WARN("LevelPicker: history.json corrupt: read-only");
    else SealedFiles::SetAside(HistoryPath());
  }
  if (newer) history.clear(), historyReadOnly = true, WARN("LevelPicker: history.json from a newer version: ignored, read-only this session");
  if (historyReadOnly && r.text.empty()) WARN("LevelPicker: history.json unreadable: read-only this session");
  if (!sessionPlays.empty()) {
    for (auto const& p : sessionPlays) Append(history, p);
    SaveHistory();
  }
}

void EnsureHistory() { LoadHistory(); }

void SaveHistory() {
  if (historyReadOnly || !historyLoaded) return;
  if (historyLocked) {
    bool in = SealedFiles::Update(HistoryPath(), [plays = sessionPlays](std::string const& stored) {
      std::vector<Play> all;
      bool newer = false;
      if (!stored.empty() && (!ParseHistory(stored, all, newer) || newer)) return stored;
      for (auto const& p : plays) Append(all, p);
      return SerializeHistory(all);
    });
    if (in) sessionSent = sessionPlays.size();
    else LoadHistory();
    return;
  }
  SealedFiles::Write(HistoryPath(), SerializeHistory(history));
  sessionPlays.clear(), sessionSent = 0;
}

std::string companionLevel;
bool companionPlays = false;
float companionAt = -1000;

void Record(std::string const& id, std::string const& ch, int diff) {
  float now = UnityEngine::Time::get_realtimeSinceStartup();
  bool hers = id == companionLevel && now - companionAt < 30;
  companionLevel.clear();
  if (hers && companionPlays) return ((void)0);
  EnsureHistory();
  Play p;
  p.id = id;
  p.ch = ch.empty() ? "Standard" : ch;
  p.diff = std::clamp(diff, 0, 4);
  p.t = (int64_t)std::time(nullptr);
  p.pal = hers;
  Append(history, p);
  sessionPlays.push_back(p);
  historyVersion++;
  SaveHistory();
}
}

namespace detail {
bool lastPractice = false;
void NoteCompanionStart(std::string const& levelId, bool forHerself) {
  companionLevel = levelId;
  companionPlays = forHerself;
  companionAt = UnityEngine::Time::get_realtimeSinceStartup();
}

bool MapFiles(GlobalNamespace::BeatmapLevel* level, std::string const& characteristic, int difficulty,
              std::string& folder, MapKind::Difficulty& info) {
  return Safe("MapFiles", false, [&] {
    if (!level || !level->levelID || !static_cast<std::string>(level->levelID).starts_with("custom_level_")) return false;
    auto media = il2cpp_utils::try_cast<GlobalNamespace::FileSystemPreviewMediaData>(level->previewMediaData).value_or(nullptr);
    if (!media || !media->_previewAudioClipPath) return false;
    auto dir = std::filesystem::path(static_cast<std::string>(media->_previewAudioClipPath)).parent_path();
    for (auto name : {"Info.dat", "info.dat"}) {
      std::string text;
      if (auto r = ReadUpTo((dir / name).string(), MapKind::kMostInfo, text); r == Read::Missing) continue;
      else if (r != Read::Ok) return false;
      if (!MapKind::ReadInfo(text, characteristic, difficulty, info)) return false;
      folder = dir.string();
      return true;
    }
    return false;
  });
}

void NoteMapKind(std::string const& levelId, std::string const& characteristic, int difficulty, bool customGeometry) {
  if (history.empty()) return;
  auto& p = history.back();
  if (p.id != levelId || p.ch != characteristic || p.diff != difficulty || std::time(nullptr) - p.t > 120 || p.geo == customGeometry) return;
  p.geo = customGeometry;
  if (!sessionPlays.empty() && sessionPlays.back().id == p.id && sessionPlays.back().t == p.t) {
    sessionPlays.back().geo = customGeometry;
  }
  SaveHistory();
}
}

bool StartedInPractice() { return detail::lastPractice; }

int HistoryCount() {
  EnsureHistory();
  return (int)history.size();
}
}

MAKE_HOOK_MATCH_NO_CATCH(PalSaber_LevelPickerStartLevel, &GlobalNamespace::SinglePlayerLevelSelectionFlowCoordinator::StartLevel, void,
                GlobalNamespace::SinglePlayerLevelSelectionFlowCoordinator* self, System::Action* beforeSceneSwitchCallback,
                bool practice) {
  std::string id, ch;
  int diff = 0;
  PalSaber::LevelPicker::detail::lastPractice = practice;
  PalSaber::Guard("LevelPicker start hook (read)", [&] {
    if (practice) return;
    auto key = self->get_selectedBeatmapKey();
    if (!key.levelId) return;
    id = static_cast<std::string>(key.levelId);
    ch = PalSaber::LevelPicker::detail::CharName(key.beatmapCharacteristic.unsafePtr());
    diff = (int)key.difficulty.value__;
  });
  PalSaber_LevelPickerStartLevel(self, beforeSceneSwitchCallback, practice);
  PalSaber::Guard("LevelPicker start hook (end)", [] {
    PalSaber::LevelPicker::detail::OnLevelStart();
    PalSaber::LevelPicker::End();
  });
  if (!id.empty()) PalSaber::Guard("LevelPicker start hook (log)", [&] { PalSaber::LevelPicker::Record(id, ch, diff); });
}

namespace PalSaber::LevelPicker {
void InstallHooks() {
  SealedFiles::Preload(HistoryPath(), [] { if (historyLoaded) LoadHistory(); });
  PALSABER_INSTALL_HOOK(Logger, PalSaber_LevelPickerStartLevel);
  detail::InstallBackButtonWatch();
  MenuUi::InstallHooks();
}

namespace {
struct Library {
  void* repo = nullptr;
  void* packs = nullptr;
  int rawCount = -1;
  std::vector<std::string> ids;
  std::unordered_set<std::string> free;
  std::unordered_map<std::string, std::string> dlcPack;
} lib;

struct PackCheck {
  SafePtr<System::Threading::Tasks::Task_1<GlobalNamespace::EntitlementStatus>> task;
  int status = 0;
};
std::unordered_map<std::string, PackCheck> packChecks;

using Key = std::pair<std::string, int>;
struct LevelStat {
  int gamePlays = 0;
  int64_t last = 0;
  bool fav = false;
  float plays = 0;
  std::map<Key, float> keyPlays;
  std::map<Key, int> gameKey, logKey, palKey;
};
std::unordered_map<std::string, LevelStat> stats;
float statsAt = -1000;
int statsHistoryVersion = -1;
float diffPlays[5] = {};
std::unordered_map<std::string, float> charPlays;
int64_t historyOldest = 0;

std::unordered_set<std::string> excluded;

template <typename F>
int ForEachLevel(GlobalNamespace::BeatmapLevelsRepository* repo, F&& fn) {
  int raw = 0;
  if (!repo) return 0;
  auto packs = repo->_beatmapLevelPacks;
  if (!packs) return 0;
  for (auto pack : packs) {
    if (!pack) continue;
    auto levels = pack->_beatmapLevels;
    if (!levels) continue;
    raw += (int)levels.size();
    std::string packId = pack->packID ? static_cast<std::string>(pack->packID) : std::string();
    for (auto level : levels) {
      if (!level || !level->levelID) continue;
      fn(static_cast<std::string>(level->levelID), packId);
    }
  }
  return raw;
}

int RawCount(GlobalNamespace::BeatmapLevelsRepository* repo) {
  int raw = 0;
  if (!repo || !repo->_beatmapLevelPacks) return 0;
  for (auto pack : repo->_beatmapLevelPacks)
    if (pack && pack->_beatmapLevels) raw += (int)pack->_beatmapLevels.size();
  return raw;
}

bool RefreshLibrary() {
  auto model = LevelsModel();
  if (!model) return false;
  auto repo = model->_allLoadedBeatmapLevelsRepository;
  if (!repo) return false;
  int raw = RawCount(repo);
  void* packs = repo->_beatmapLevelPacks.convert();
  if (repo == lib.repo && packs == lib.packs && raw == lib.rawCount) return true;

  float t0 = UnityEngine::Time::get_realtimeSinceStartup();
  Library fresh;
  fresh.repo = repo;
  fresh.packs = packs;
  std::unordered_set<std::string> seen;
  fresh.rawCount = ForEachLevel(repo, [&](std::string const& id, std::string const&) {
    if (!id.ends_with(" WIP") && seen.insert(id).second) fresh.ids.push_back(id);
  });
  ForEachLevel(model->ostAndExtrasBeatmapLevelsRepository,
               [&](std::string const& id, std::string const&) { fresh.free.insert(id); });
  ForEachLevel(model->dlcBeatmapLevelsRepository,
               [&](std::string const& id, std::string const& pack) { fresh.dlcPack.emplace(id, pack); });
  lib = std::move(fresh);
  return true;
}

int PackOwned(std::string const& packId) {
  auto& check = packChecks[packId];
  if (check.status) return check.status;
  if (!check.task) {
    auto model = LevelsModel();
    auto ent = model ? model->_entitlements : nullptr;
    if (!ent) return 0;
    auto task = ent->GetPackEntitlementStatusAsync(StringW(packId), System::Threading::CancellationToken::get_None());
    if (!task) return check.status = 2;
    check.task = task;
  }
  auto task = check.task.ptr();
  if (!task->get_IsCompleted()) return 0;
  check.status = task->get_IsCompletedSuccessfully() && task->get_Result() == GlobalNamespace::EntitlementStatus::Owned ? 1 : 2;
  check.task = nullptr;
  return check.status;
}

bool Owned(std::string const& id, LevelStat const* st) {
  if (id.starts_with("custom_level_")) return true;
  if (lib.free.contains(id)) return true;
  if (st && st->gamePlays > 0) return true;
  auto it = lib.dlcPack.find(id);
  if (it == lib.dlcPack.end()) return false;
  return PackOwned(it->second) == 1;
}

void RefreshStats(bool force) {
  float now = UnityEngine::Time::get_realtimeSinceStartup();
  if (!force && now - statsAt < kStatsRefreshSeconds && statsHistoryVersion == historyVersion) return;
  statsAt = now;
  statsHistoryVersion = historyVersion;
  stats.clear();
  charPlays.clear();
  std::fill(std::begin(diffPlays), std::end(diffPlays), 0.0f);

  historyOldest = history.empty() ? 0 : history.front().t;
  for (auto const& p : history) {
    auto& s = stats[p.id];
    s.last = std::max(s.last, p.t);
    s.logKey[{p.ch, p.diff}]++;
    if (p.pal) s.palKey[{p.ch, p.diff}]++;
  }

  auto pd = Player();
  if (pd) Safe("stats", 0, [&] {
    auto dict = pd->get_levelsStatsData();
    if (!dict || !dict->_entries) return 0;
    auto entries = dict->_entries;
    int count = std::min<int>(dict->_count, (int)entries.size());
    for (int i = 0; i < count; i++) {
      auto& e = entries[i];
      if (e.hashCode < 0 || !e.value) continue;
      auto s = e.value;
      int plays = s->get_playCount();
      if (plays <= 0 || !s->get_levelID()) continue;
      auto& st = stats[static_cast<std::string>(s->get_levelID())];
      st.gamePlays += plays;
      st.gameKey[{CharName(s->get_beatmapCharacteristic().unsafePtr()), (int)s->get_difficulty().value__}] += plays;
    }
    return 0;
  });
  if (pd) Safe("favourites", 0, [&] {
    auto favs = pd->get_favoritesLevelIds();
    if (!favs || !favs->_slots) return 0;
    auto slots = favs->_slots;
    int last = std::min<int>(favs->_lastIndex, (int)slots.size());
    for (int i = 0; i < last; i++) {
      auto& slot = slots[i];
      if (slot.hashCode < 0 || !slot.value) continue;
      stats[static_cast<std::string>(slot.value)].fav = true;
    }
    return 0;
  });
  for (auto& [id, s] : stats) {
    auto combine = [&](Key const& key) {
      auto get = [&](std::map<Key, int> const& m) {
        auto it = m.find(key);
        return it == m.end() ? 0 : it->second;
      };
      float palDiscount = get(s.palKey) * (1 - kCompanionPlayWeight);
      float game = std::max(0.0f, get(s.gameKey) - palDiscount);
      float log = get(s.logKey) - palDiscount;
      s.keyPlays[key] = std::max(game, log);
    };
    for (auto const& [key, n] : s.gameKey) combine(key);
    for (auto const& [key, n] : s.logKey) combine(key);
    s.plays = 0;
    for (auto const& [key, n] : s.keyPlays) s.plays += n;
  }
  for (auto const& [id, s] : stats)
    for (auto const& [key, n] : s.keyPlays) {
      if (key.second >= 0 && key.second <= 4) diffPlays[key.second] += n;
      charPlays[key.first] += n;
    }
}

float TotalPlays(LevelStat const& s) { return s.plays; }

bool ChooseKey(GlobalNamespace::BeatmapLevel* level, LevelStat const* st, std::string& ch, int& diff) {
  auto keys = KeysOf(level);
  if (keys.empty()) return false;
  auto has = [&](std::string const& c, int d) {
    return std::find(keys.begin(), keys.end(), std::make_pair(c, d)) != keys.end();
  };
  if (st) {
    float best = 0;
    for (auto const& [key, n] : st->keyPlays)
      if (n > best && has(key.first, key.second)) best = n, ch = key.first, diff = key.second;
    if (best > 0) return true;
  }
  ch.clear();
  if (std::any_of(keys.begin(), keys.end(), [](auto const& k) { return k.first == "Standard"; })) {
    ch = "Standard";
  } else {
    float best = 0;
    for (auto const& k : keys) {
      auto it = charPlays.find(k.first);
      if (k.first != "Lightshow" && it != charPlays.end() && it->second > best) best = it->second, ch = k.first;
    }
  }
  if (ch.empty()) return false;
  int usual = 2;
  float most = 0;
  for (int d = 0; d < 5; d++)
    if (diffPlays[d] > most) most = diffPlays[d], usual = d;
  for (int dist = 0; dist < 5; dist++)
    for (int d : {usual - dist, usual + dist})
      if (d >= 0 && d <= 4 && has(ch, d)) return diff = d, true;
  return false;
}

bool WatchOnly(GlobalNamespace::BeatmapLevel* level, Pick const& p) {
  for (auto it = history.rbegin(); it != history.rend(); ++it)
    if (it->geo && it->id == p.levelId && it->ch == p.characteristic && it->diff == p.difficulty) return true;
  std::string folder;
  MapKind::Difficulty info;
  return detail::MapFiles(level, p.characteristic, p.difficulty, folder, info) && (info.required || info.suggested);
}
constexpr float kWatchOnlyChance = 0.3f;

struct Cand {
  std::string id;
  float weight = 1;
  std::string reason;
  bool wildcard = false;
  float plays = 0;
  char const* line = "pick.this";
};
}

void Exclude(std::string const& levelId) {
  if (!levelId.empty() && excluded.insert(levelId).second) ((void)0);
}

namespace detail {
bool IsExcluded(std::string const& levelId) { return excluded.contains(levelId); }
}

void Invalidate() {
  lib = Library{};
  statsAt = -1000;
  packChecks.clear();
}

std::vector<Pick> Candidates(int max) {
  std::vector<Pick> out;
  if (max <= 0) return out;
  Safe("Candidates", 0, [&] {
    EnsureHistory();
    if (!RefreshLibrary()) {
      WARN("LevelPicker: level library not available");
      return 0;
    }
    RefreshStats(false);
    int64_t now = (int64_t)std::time(nullptr);
    double logAgeDays = historyOldest ? (now - historyOldest) / 86400.0 : 0;

    std::vector<Cand> familiar, wild;
    for (auto const& id : lib.ids) {
      if (excluded.contains(id)) continue;
      auto it = stats.find(id);
      LevelStat const* st = it == stats.end() ? nullptr : &it->second;
      float plays = st ? TotalPlays(*st) : 0;
      if (st && (plays > 0 || st->fav)) {
        double days = st->last ? (now - st->last) / 86400.0 : -1;
        Cand c{id, 1.0f + 1.2f * std::log1p(plays), "", false, plays};
        if (st->fav) c.weight += 1.5f;
        if (days >= 0) c.weight += 1.5f * (float)std::exp(-days / 7.0);
        if (st->last && now - st->last < kJustPlayedSeconds) {
          c.weight *= 0.15f;
          c.reason = "again?", c.line = "pick.this.again";
        } else if (days >= 0 && days <= 3) {
          c.reason = "you played this recently", c.line = "pick.this.recent";
        } else if (st->fav && plays < 3) {
          c.reason = "one of your favourites", c.line = "pick.this.favourite";
        } else if (plays >= 5) {
          c.reason = "you play this a lot", c.line = "pick.this.often";
        } else if (st->fav) {
          c.reason = "one of your favourites", c.line = "pick.this.favourite";
        } else {
          c.reason = "you've played this before", c.line = "pick.this.before";
        }
        familiar.push_back(c);
        bool longAgo = days > kWhileDays || (days < 0 && plays > 0 && logAgeDays >= kHistoryTrustDays);
        if (longAgo) wild.push_back(Cand{id, 1, "haven't played in a while", true, plays});
      } else {
        wild.push_back(Cand{id, 1, id.starts_with("custom_level_") ? "something new from your songs" : "you've never played this",
                            true, plays});
      }
    }

    std::unordered_set<std::string> used;
    std::vector<Pick> watchOnly;
    int attempts = max * 6 + 10;
    while ((int)out.size() < max && attempts-- > 0 && (!familiar.empty() || !wild.empty())) {
      bool takeWild = !wild.empty() && (familiar.empty() || Rng::Chance(kWildcardChance));
      auto& pool = takeWild ? wild : familiar;
      size_t idx = 0;
      if (takeWild) {
        idx = (size_t)Rng::RangeInt(0, (int)pool.size() - 1);
      } else {
        float total = 0;
        for (auto const& c : pool) total += c.weight;
        float r = Rng::Range(0, total);
        for (idx = 0; idx + 1 < pool.size() && (r -= pool[idx].weight) > 0; idx++) {}
      }
      Cand c = pool[idx];
      pool[idx] = pool.back();
      pool.pop_back();
      if (used.contains(c.id)) continue;

      auto it = stats.find(c.id);
      LevelStat const* st = it == stats.end() ? nullptr : &it->second;
      if (!Owned(c.id, st)) continue;
      auto level = FindLevel(c.id);
      if (!level) continue;
      Pick p;
      if (!ChooseKey(level, st, p.characteristic, p.difficulty)) continue;
      used.insert(c.id);
      p.levelId = c.id;
      if (level->songName) p.songName = SongName::Cut(static_cast<std::string>(level->songName));
      if (level->songAuthorName) p.author = SongName::Cut(static_cast<std::string>(level->songAuthorName));
      p.reason = c.reason, p.line = c.line;
      p.wildcard = c.wildcard;
      p.plays = (int)std::lround(c.plays);
      p.weight = c.weight;
      if (!Rng::Chance(kWatchOnlyChance) && WatchOnly(level, p)) watchOnly.push_back(std::move(p));
      else out.push_back(std::move(p));
    }
    for (auto& p : watchOnly)
      if ((int)out.size() < max) out.push_back(std::move(p));
    return 0;
  });
  return out;
}

std::vector<SongCoach::Map> CoachMaps() {
  std::vector<SongCoach::Map> out;
  Safe("CoachMaps", 0, [&] {
    EnsureHistory();
    if (!RefreshLibrary()) return 0;
    RefreshStats(false);
    float t0 = UnityEngine::Time::get_realtimeSinceStartup();
    struct Mine {
      int plays = 0, rank = -1;
      bool valid = false, fc = false;
    };
    std::map<std::string, Mine> mine;
    auto key = [](std::string const& id, std::string const& ch, int d) { return id + "|" + ch + "|" + std::to_string(d); };
    if (auto pd = Player()) {
      auto dict = pd->get_levelsStatsData();
      if (dict && dict->_entries) {
        auto entries = dict->_entries;
        int count = std::min<int>(dict->_count, (int)entries.size());
        for (int i = 0; i < count; i++) {
          auto& e = entries[i];
          if (e.hashCode < 0 || !e.value || !e.value->get_levelID()) continue;
          auto s = e.value;
          auto& m = mine[key(static_cast<std::string>(s->get_levelID()), CharName(s->get_beatmapCharacteristic().unsafePtr()),
                             (int)s->get_difficulty().value__)];
          m.plays = s->get_playCount(), m.valid = s->get_validScore(), m.fc = s->get_fullCombo();
          m.rank = m.valid ? (int)s->get_maxRank().value__ : -1;
        }
      }
    }
    for (auto const& id : lib.ids) {
      if (excluded.contains(id)) continue;
      auto sit = stats.find(id);
      if (!Owned(id, sit == stats.end() ? nullptr : &sit->second)) continue;
      auto level = FindLevel(id);
      if (!level || !(level->songDuration > 1) || !Tempo::SaneTime(level->songDuration) || !level->_beatmapBasicDatas) continue;
      auto dict = level->_beatmapBasicDatas;
      auto entries = dict->_entries;
      if (!entries) continue;
      std::string name = level->songName ? SongName::Cut(static_cast<std::string>(level->songName)) : id, mapper;
      if (level->allMappers && level->allMappers.size() > 0 && level->allMappers[0]) mapper = SongName::Cut(static_cast<std::string>(level->allMappers[0]));
      int count = std::min<int>(dict->_count, (int)entries.size());
      for (int i = 0; i < count; i++) {
        auto& e = entries[i];
        if (e.hashCode < 0 || !e.value) continue;
        auto ch = CharName(e.key.Item1.unsafePtr());
        if (ch != "Standard" && (ch == "Lightshow" || !charPlays.contains(ch))) continue;
        SongCoach::Map m;
        m.id = id, m.name = name, m.mapper = mapper, m.ch = ch, m.diff = (int)e.key.Item2.value__;
        m.nps = (float)e.value->notesCount / level->songDuration, m.bpm = Tempo::Known(level->beatsPerMinute);
        if (auto it = mine.find(key(id, ch, m.diff)); it != mine.end())
          m.plays = it->second.plays, m.cleared = it->second.valid, m.rank = it->second.rank, m.fc = it->second.fc;
        out.push_back(std::move(m));
      }
    }
    return 0;
  });
  return out;
}

bool WatchOnly(Pick const& p) {
  return Safe("WatchOnly", false, [&] {
    auto level = FindLevel(p.levelId);
    return level && WatchOnly(level, p);
  });
}

bool CantJoin(Pick const& p) {
  return p.characteristic == "90Degree" || p.characteristic == "360Degree" || p.characteristic == "OneSaber" || WatchOnly(p);
}

bool PickFor(std::string const& levelId, Pick& out) {
  return Safe("PickFor", false, [&] {
    EnsureHistory();
    if (!RefreshLibrary()) return false;
    RefreshStats(false);
    auto it = stats.find(levelId);
    LevelStat const* st = it == stats.end() ? nullptr : &it->second;
    if (!Owned(levelId, st)) {
      WARN("LevelPicker: {} not owned or ownership unknown", PrivateLog::Song(levelId));
      return false;
    }
    auto level = FindLevel(levelId);
    if (!level) {
      WARN("LevelPicker: {} not loaded", PrivateLog::Song(levelId));
      return false;
    }
    Pick p;
    if (!ChooseKey(level, st, p.characteristic, p.difficulty)) {
      WARN("LevelPicker: {}: no matching characteristic or difficulty", PrivateLog::Song(levelId));
      return false;
    }
    p.levelId = levelId;
    if (level->songName) p.songName = SongName::Cut(static_cast<std::string>(level->songName));
    if (level->songAuthorName) p.author = SongName::Cut(static_cast<std::string>(level->songAuthorName));
    p.plays = st ? (int)std::lround(TotalPlays(*st)) : 0;
    p.reason = "requested";
    out = std::move(p);
    return true;
  });
}

}
