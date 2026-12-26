#include "Core/PrivateLog.hpp"
#include "Core/Song.hpp"

#include "Core/LevelPickerInternal.hpp"
#include "Core/MapKind.hpp"
#include "Core/ScoreGuard.hpp"

#include <dlfcn.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <deque>
#include <fstream>
#include <memory>
#include <new>
#include <sstream>
#include <string_view>
#include <thread>
#include <typeinfo>
#include <string>
#include <vector>

#include "GlobalNamespace/AudioTimeSyncController.hpp"
#include "GlobalNamespace/BeatmapCharacteristicSO.hpp"
#include "GlobalNamespace/BeatmapData.hpp"
#include "GlobalNamespace/BeatmapDataItem.hpp"
#include "GlobalNamespace/BeatmapKey.hpp"
#include "GlobalNamespace/BeatmapLevel.hpp"
#include "GlobalNamespace/BeatmapObjectData.hpp"
#include "GlobalNamespace/BeatmapObjectSpawnController.hpp"
#include "GlobalNamespace/BeatmapObjectSpawnMovementData.hpp"
#include "GlobalNamespace/ColorType.hpp"
#include "GlobalNamespace/ComboController.hpp"
#include "GlobalNamespace/IVariableMovementDataProvider.hpp"
#include "GlobalNamespace/LevelCompletionResults.hpp"
#include "GlobalNamespace/MultiplayerLocalActivePlayerGameplayManager.hpp"
#include "GlobalNamespace/NoteController.hpp"
#include "GlobalNamespace/NoteCutDirection.hpp"
#include "GlobalNamespace/NoteCutInfo.hpp"
#include "GlobalNamespace/NoteData.hpp"
#include "GlobalNamespace/NoteLineLayer.hpp"
#include "GlobalNamespace/PlayerHeightToJumpOffsetYProvider.hpp"
#include "GlobalNamespace/MissionLevelGameplayManager.hpp"
#include "GlobalNamespace/ObstacleData.hpp"
#include "GlobalNamespace/SliderData.hpp"
#include "GlobalNamespace/PlayerTransforms.hpp"
#include "GlobalNamespace/StandardLevelGameplayManager.hpp"
#include "GlobalNamespace/VariableMovementDataProvider.hpp"
#include "System/Collections/Generic/LinkedListNode_1.hpp"
#include "System/Collections/Generic/LinkedList_1.hpp"
#include "UnityEngine/AudioSource.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/Vector2.hpp"
#include "Utils/Guard.hpp"
#include "beatsaber-hook/shared/utils/hooking.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "Core/Tempo.hpp"
#include "Utils/ReadFile.hpp"
#include "Core/SongName.hpp"
#include "logging.hpp"
#include "metacore/shared/events.hpp"
#include "metacore/shared/internals.hpp"
#include "metacore/shared/stats.hpp"
#include "scotland2/shared/modloader.h"
#include "Utils/SafeHook.hpp"

using namespace GlobalNamespace;

namespace PalSaber::Song {
namespace {
constexpr float kNoNote = 1e6f;

std::vector<NoteInfo> notes;
std::vector<float> noteTimes;
std::vector<NoteInfo> bombs;
std::vector<float> objectTimes;
std::vector<std::pair<float, float>> walls;
std::vector<WallInfo> wallInfos;
std::vector<SliderInfo> sliders;
std::vector<float> wallMaxEnd;
std::vector<float> beatTimes;
std::vector<float> beatBeats;
bool variableBpm = false;
float levelBpm = 0;
bool replay = false, rotating = false, customGeometry = false;
bool timelineBuilt = false;

bool active = false;
bool paused = false;
int cuts = 0, misses = 0;
CompanionPlay companionPlay[2];
std::vector<CompanionNote> companionNotes;
int combo = 0, maxCombo = 0;

bool inScene = false;
bool multiplayer = false;
bool campaign = false;
SafePtrUnity<AudioTimeSyncController> audioTime;
SafePtrUnity<BeatmapObjectSpawnController> spawnController;
BeatmapObjectSpawnMovementData* movementData = nullptr;
VariableMovementDataProvider* variableMovement = nullptr;
SafePtrUnity<PlayerTransforms> playerTransforms;

std::deque<std::function<void(Event, int)>> listeners;

void Emit(Event e, int value) {
  size_t n = listeners.size();
  for (size_t i = 0; i < n; i++) Guard("Song listener", [&] { listeners[i](e, value); });
}

struct CondDepsTInfo {
  std::string name;
  size_t size;
};
struct CondDepsRet {
  CondDepsTInfo ret;
  std::vector<CondDepsTInfo> params;
  void* func;
};

void* FindModHandle(char const* soName, char const* modId) {
  if (void* h = dlopen(soName, RTLD_NOLOAD | RTLD_NOW)) return h;
  void* sl2 = dlopen("libsl2.so", RTLD_NOLOAD | RTLD_NOW);
  if (!sl2) return nullptr;
  using GetModFn = CModResult (*)(CModInfo*, CMatchType);
  auto getMod = reinterpret_cast<GetModFn>(dlsym(sl2, "modloader_get_mod"));
  if (!getMod) return nullptr;
  CModInfo info{.id = modId, .version = nullptr, .version_long = 0};
  return getMod(&info, MatchType_IdOnly).handle;
}

using IsInReplayFn = bool (*)();
IsInReplayFn FindIsInReplay() {
  void* lib = FindModHandle("libreplay.so", "replay");
  if (!lib) {
    return nullptr;
  }
  auto expose = reinterpret_cast<CondDepsRet (*)()>(dlsym(lib, "__IsInReplay"));
  if (!expose) {
    WARN("Song: Replay mod has no IsInReplay API: replay detection disabled");
    return nullptr;
  }
  union Holder {
    CondDepsRet r;
    Holder() {}
    ~Holder() {}
  };
  static Holder holder;
  new (&holder.r) CondDepsRet(expose());
  bool isBool = (holder.r.ret.name == "bool" || holder.r.ret.name == typeid(bool).name()) &&
                holder.r.ret.size == sizeof(bool);
  if (!isBool || !holder.r.params.empty() || !holder.r.func) {
    WARN("Song: unexpected IsInReplay signature ({}): replay detection disabled", holder.r.ret.name);
    return nullptr;
  }
  return reinterpret_cast<IsInReplayFn>(holder.r.func);
}

bool IsReplaying() {
  static IsInReplayFn fn = FindIsInReplay();
  return fn && fn();
}

struct KindCheck {
  std::atomic<int> answer{0};
};
std::shared_ptr<KindCheck> kindCheck;
std::string mapId, mapCharacteristic;
Title title;
int starts = 0;
int mapDifficulty = 0;

void PollKind() {
  int a = kindCheck ? kindCheck->answer.load() : 0;
  if (!a) return;
  kindCheck.reset();
  customGeometry = a == 2;
  LevelPicker::detail::NoteMapKind(mapId, mapCharacteristic, mapDifficulty, customGeometry);
}

void ClearMap() {
  kindCheck.reset();
  mapId.clear();
  title = {};
  notes.clear();
  noteTimes.clear();
  objectTimes.clear();
  bombs.clear();
  walls.clear();
  wallMaxEnd.clear();
  wallInfos.clear();
  sliders.clear();
  beatTimes.clear();
  beatBeats.clear();
  variableBpm = false;
  levelBpm = 0;
  replay = rotating = customGeometry = false;
  timelineBuilt = false;
}

void ClearRun() {
  active = paused = false;
  cuts = misses = combo = maxCombo = 0;
  companionPlay[0] = companionPlay[1] = CompanionPlay{};
  companionNotes.clear();
}

void ClearScene() {
  multiplayer = false;
  campaign = false;
  audioTime = nullptr;
  spawnController = nullptr;
  movementData = nullptr;
  variableMovement = nullptr;
  playerTransforms = nullptr;
}

bool OutOfGrid(int lineIndex, int layer) { return lineIndex < 0 || lineIndex > 3 || layer < 0 || layer > 2; }

void BuildTimeline(IReadonlyBeatmapData* readonlyData) {
  auto* data = readonlyData ? il2cpp_utils::try_cast<BeatmapData>(readonlyData).value_or(nullptr) : nullptr;
  if (!data) return;
  timelineBuilt = true;
  auto lanes = [](int v) { return std::clamp(v, -1000000, 1000000); };
  auto number = [](float v, float otherwise) { return std::isfinite(v) ? std::clamp(v, -100.0f, 100.0f) : otherwise; };
  int odd = 0;
  int fakes = 0, customEvents = 0, offGrid = 0, offGridWalls = 0, besideWalls = 0, rotated = 0;
  std::vector<std::pair<Il2CppClass*, bool>> eventClasses;
  auto* list = data->get_allBeatmapDataItems();
  for (auto* node = list ? list->get_First() : nullptr; node; node = node->get_Next()) {
    BeatmapDataItem* item = node->get_Value();
    if (!item) continue;
    if (item->get_type() != BeatmapDataItem_BeatmapDataItemType::BeatmapObject) {
      Il2CppClass* k = reinterpret_cast<Il2CppObject*>(item)->klass;
      auto known = std::find_if(eventClasses.begin(), eventClasses.end(), [k](auto& e) { return e.first == k; });
      if (known == eventClasses.end()) {
        char const* cls = il2cpp_functions::class_get_name(k);
        eventClasses.emplace_back(k, cls && std::string_view(cls) == "CustomEventData");
        known = eventClasses.end() - 1;
      }
      if (known->second) customEvents++;
      continue;
    }
    if (auto* note = il2cpp_utils::try_cast<NoteData>(item).value_or(nullptr)) {
      if (!Tempo::SaneTime(note->get_time())) {
        odd++;
        continue;
      }
      if (float beat = note->get_beat(); std::isfinite(beat) && std::abs(beat) < 1e6f) {
        beatTimes.push_back(note->get_time());
        beatBeats.push_back(beat);
      }
      if (note->get_rotation() != 0) rotated++;
      auto type = note->get_gameplayType();
      if (type == NoteData_GameplayType::Bomb) {
        objectTimes.push_back(note->get_time());
        if (!MetaCore::Stats::IsFakeNote(note)) {
          NoteInfo b;
          b.time = note->get_time(), b.lineIndex = lanes(note->get_lineIndex()), b.lineLayer = lanes(note->get_noteLineLayer().value__);
          bombs.push_back(b);
        }
        continue;
      }
      if (MetaCore::Stats::IsFakeNote(note)) {
        fakes++;
        continue;
      }
      if (type != NoteData_GameplayType::Normal && type != NoteData_GameplayType::BurstSliderHead) continue;
      NoteInfo n;
      n.time = note->get_time();
      n.color = note->get_colorType() == ColorType::ColorA ? 0 : 1;
      n.lineIndex = lanes(note->get_lineIndex());
      n.lineLayer = lanes(note->get_noteLineLayer().value__);
      n.cutDirection = std::clamp(note->get_cutDirection().value__, -1, 1000000);
      n.chainHead = type == NoteData_GameplayType::BurstSliderHead;
      if (OutOfGrid(n.lineIndex, n.lineLayer)) offGrid++;
      notes.push_back(n);
    } else if (auto* sl = il2cpp_utils::try_cast<SliderData>(item).value_or(nullptr)) {
      SliderInfo a;
      a.chain = sl->get_sliderType() == SliderData_Type::Burst;
      a.color = sl->get_colorType() == ColorType::ColorA ? 0 : 1;
      a.time = sl->get_time(), a.tailTime = sl->get_tailTime();
      if (!Tempo::SaneTime(a.time) || !Tempo::SaneTime(a.tailTime)) {
        odd++;
        continue;
      }
      a.headLine = lanes(sl->get_headLineIndex()), a.headLayer = lanes(sl->get_headLineLayer().value__), a.headDirection = lanes(sl->get_headCutDirection().value__);
      a.tailLine = lanes(sl->get_tailLineIndex()), a.tailLayer = lanes(sl->get_tailLineLayer().value__), a.tailDirection = lanes(sl->get_tailCutDirection().value__);
      a.slices = std::clamp(sl->get_sliceCount(), 1, 256), a.squish = number(sl->get_squishAmount(), 1);
      a.headLength = number(sl->get_headControlPointLengthMultiplier(), 1), a.tailLength = number(sl->get_tailControlPointLengthMultiplier(), 1);
      sliders.push_back(a);
    } else if (auto* wall = il2cpp_utils::try_cast<ObstacleData>(item).value_or(nullptr)) {
      if (!Tempo::SaneTime(wall->get_time())) {
        odd++;
        continue;
      }
      if (wall->get_rotation() != 0) rotated++;
      float lasts = wall->get_duration();
      lasts = std::isnan(lasts) ? 0 : std::clamp(lasts, 0.0f, Tempo::kLongest);
      walls.push_back({wall->get_time(), wall->get_time() + lasts});
      int line = lanes(wall->get_lineIndex()), width = lanes(wall->get_width());
      wallInfos.push_back({wall->get_time(), lasts, line, width, lanes(wall->get_lineLayer().value__), lanes(wall->get_height())});
      int layer = wall->get_lineLayer().value__;
      if (layer < 0 || layer > 2 || width < 0 || line < -1 || line + width > 5) offGridWalls++;
      else if (line < 0 || line + width > 4) besideWalls++;
    }
  }
  if (odd) WARN("Song: {} objects with invalid times ignored", odd);
  std::stable_sort(notes.begin(), notes.end(), [](NoteInfo const& a, NoteInfo const& b) { return a.time < b.time; });
  std::stable_sort(bombs.begin(), bombs.end(), [](NoteInfo const& a, NoteInfo const& b) { return a.time < b.time; });
  for (auto& n : notes) objectTimes.push_back(n.time);
  std::sort(objectTimes.begin(), objectTimes.end());
  std::sort(walls.begin(), walls.end());
  std::stable_sort(wallInfos.begin(), wallInfos.end(), [](WallInfo const& a, WallInfo const& b) { return a.time < b.time; });
  std::stable_sort(sliders.begin(), sliders.end(), [](SliderInfo const& a, SliderInfo const& b) { return a.time < b.time; });
  wallMaxEnd.reserve(walls.size());
  for (auto& w : walls) wallMaxEnd.push_back(wallMaxEnd.empty() ? w.second : std::max(wallMaxEnd.back(), w.second));
  noteTimes.reserve(notes.size());
  for (auto& n : notes) noteTimes.push_back(n.time);

  if (levelBpm > 0 && beatTimes.size() >= 2) {
    std::vector<size_t> order(beatTimes.size());
    for (size_t i = 0; i < order.size(); i++) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [](size_t a, size_t b) { return beatTimes[a] < beatTimes[b]; });
    std::vector<float> t, b;
    t.reserve(order.size());
    b.reserve(order.size());
    bool monotonic = true, deviates = false, anyBeat = false;
    for (size_t i : order) {
      if (!t.empty() && beatTimes[i] - t.back() < 1e-4f) continue;
      if (!b.empty() && beatBeats[i] < b.back()) monotonic = false;
      if (beatBeats[i] > 0) anyBeat = true;
      if (std::abs(beatBeats[i] - beatTimes[i] * levelBpm / 60.0f) > 0.05f) deviates = true;
      t.push_back(beatTimes[i]);
      b.push_back(beatBeats[i]);
    }
    variableBpm = monotonic && deviates && anyBeat && t.size() >= 2;
    beatTimes = std::move(t);
    beatBeats = std::move(b);
  }
  if (!variableBpm) {
    beatTimes.clear();
    beatBeats.clear();
  }

  int lines = data->get_numberOfLines();
  if (rotated > 0) rotating = true;
  std::vector<float> bombTimes;
  for (auto& b : bombs) bombTimes.push_back(b.time);
  bool crowded = MapKind::Crowded(noteTimes, 0.5f, 200) || MapKind::Crowded(bombTimes, 0.5f, 300);
  if (crowded) WARN("Song: object density limit exceeded: companion play disabled");
  customGeometry = offGrid > 0 || offGridWalls > 0 || fakes > 0 || lines != 4 || odd > 0 || crowded;
  auto* level = MetaCore::Internals::beatmapLevel;
  auto key = MetaCore::Internals::beatmapKey;
  MapKind::Difficulty info;
  std::string folder;
  if (level && level->levelID) mapId = static_cast<std::string>(level->levelID);
  mapCharacteristic = LevelPicker::detail::CharName(key.beatmapCharacteristic.unsafePtr());
  mapDifficulty = key.difficulty.value__;
  bool files = !customGeometry && LevelPicker::detail::MapFiles(level, mapCharacteristic, mapDifficulty, folder, info);
  if (!customGeometry && !files && mapId.starts_with("custom_level_"))
    WARN("Song: Info.dat unreadable: Noodle detection incomplete");
  if (files && info.required) customGeometry = true;
  else if (!customGeometry && (customEvents > 0 || info.suggested)) {
    customGeometry = true;
    if (files) {
      auto reading = std::make_shared<KindCheck>();
      std::thread([check = reading, path = folder + "/" + info.file] {
        std::string why = "map file read failed";
        bool moves = true;
        try {
          std::string text;
          if (auto r = ReadUpTo(path, MapKind::kMostBeatmap, text); r == Read::Ok) moves = MapKind::MovesThings(text, why);
          else why += std::string(": ") + Why(r);
        } catch (std::exception const& e) {
          moves = true, why = PrivateLog::Scrub(e.what());
        } catch (...) {
          moves = true, why = "unknown error";
        }
        check->answer = moves ? 2 : 1;
      }).detach();
      kindCheck = reading;
    }
  }
  if (!kindCheck) LevelPicker::detail::NoteMapKind(mapId, mapCharacteristic, mapDifficulty, customGeometry);
}

float BeatAt(float t, float* localBpm) {
  if (!variableBpm) {
    if (localBpm) *localBpm = levelBpm;
    return t * levelBpm / 60.0f;
  }
  size_t n = beatTimes.size();
  size_t hi = std::upper_bound(beatTimes.begin(), beatTimes.end(), t) - beatTimes.begin();
  size_t lo = hi == 0 ? 0 : std::min(hi - 1, n - 2);
  float dt = beatTimes[lo + 1] - beatTimes[lo];
  float slope = dt > 1e-4f ? (beatBeats[lo + 1] - beatBeats[lo]) / dt : levelBpm / 60.0f;
  if (localBpm) *localBpm = Tempo::Known(slope * 60.0f);
  if (hi == 0) return beatBeats[0] + (t - beatTimes[0]) * slope;
  if (hi >= n) return beatBeats[n - 1] + (t - beatTimes[n - 1]) * slope;
  return beatBeats[lo] + (t - beatTimes[lo]) * slope;
}

void End(Event e);
void OnMapStarted();

void OnSceneStarted() {
  End(Event::Quit);
  ClearMap();
  ClearRun();
  inScene = true;
  auto* level = MetaCore::Internals::beatmapLevel;
  if (!audioTime && MetaCore::Internals::audioTimeSyncController) audioTime = MetaCore::Internals::audioTimeSyncController;
  if (level) {
    levelBpm = Tempo::Known(level->beatsPerMinute);
    if (level->songName) title.name = SongName::Cut(static_cast<std::string>(level->songName));
    if (level->songSubName) title.sub = SongName::Cut(static_cast<std::string>(level->songSubName));
    if (level->songAuthorName) title.artist = SongName::Cut(static_cast<std::string>(level->songAuthorName));
  }
  auto key = MetaCore::Internals::beatmapKey;
  if (auto c = key.beatmapCharacteristic; c && (c->get_containsRotationEvents() || c->get_requires360Movement()))
    rotating = true;
  auto* data = reinterpret_cast<IReadonlyBeatmapData*>(MetaCore::Internals::beatmapData);
  if (!data && spawnController) data = spawnController->_beatmapData;
  BuildTimeline(data);
  replay = IsReplaying();
  campaign = UnityEngine::Object::FindObjectOfType<MissionLevelGameplayManager*>() != nullptr;
  if (auto* cc = MetaCore::Internals::comboController) {
    combo = cc->_combo;
    maxCombo = cc->get_maxCombo();
  }
  if (audioTime && audioTime->_state == AudioTimeSyncController_State::Playing) OnMapStarted();
}

void OnMapStarted() {
  if (active || !inScene) return;
  active = true;
  starts++;
  paused = false;
  replay = replay || IsReplaying();
  if (!campaign) campaign = UnityEngine::Object::FindObjectOfType<MissionLevelGameplayManager*>() != nullptr;
  Emit(Event::Started, 0);
}

void End(Event e) {
  if (!active) return;
  active = false;
  paused = false;
  Emit(e, 0);
}

void OnMapEnded() {
  if (!active) return;
  if (MetaCore::Internals::mapWasQuit || multiplayer) End(Event::Quit);
  else End(MetaCore::Internals::health <= 0 && !MetaCore::Internals::noFail ? Event::Failed : Event::Finished);
}

void OnSceneEnded() {
  End(Event::Quit);
  ClearRun();
  ClearMap();
  ClearScene();
  inScene = false;
}

void CheckEndState(LevelCompletionResults_LevelEndStateType state) {
  if (state == LevelCompletionResults_LevelEndStateType::Cleared) End(Event::Finished);
  else if (state == LevelCompletionResults_LevelEndStateType::Failed) End(Event::Failed);
}

void ComboChanged(ComboController* cc, int before, bool countIt, bool good, bool bomb, int who, bool wasCut = true,
                  float noteTime = -1) {
  combo = cc->_combo;
  maxCombo = cc->get_maxCombo();
  if (!active) return;
  if ((who == 0 || who == 1) && ScoreGuard::CompanionPlaying(who)) {
    if (bomb) return;
    auto& c = companionPlay[who];
    if (countIt && good) c.good++;
    else if (countIt) (wasCut ? c.bad : c.missed)++;
    if (countIt && ScoreGuard::Settling(who, noteTime)) (good ? c.earlyGood : c.earlyLost)++;
    return;
  }
  if (bomb) Emit(Event::BombHit, 0);
  else if (countIt && good) {
    cuts++;
    Emit(Event::Cut, combo);
  } else if (countIt) {
    misses++;
    Emit(Event::Miss, 0);
  }
  if (before > 0 && combo < before) Emit(Event::ComboBreak, before);
}

bool Counted(NoteData* d) {
  if (!d || MetaCore::Stats::IsFakeNote(d)) return false;
  auto type = d->get_gameplayType();
  return type == NoteData_GameplayType::Normal || type == NoteData_GameplayType::BurstSliderHead;
}
}

Title const& Name() { return title; }
int Which() { return starts; }
UnityEngine::AudioSource* Source() { return active && audioTime ? audioTime->_audioSource.unsafePtr() : nullptr; }

Now Current() {
  Now n;
  n.active = active;
  n.paused = paused;
  n.multiplayer = multiplayer;
  n.campaign = campaign;
  n.replay = replay;
  n.rotating = rotating;
  PollKind();
  n.customGeometry = customGeometry;
  n.difficulty = mapDifficulty;
  n.kindPending = kindCheck != nullptr;
  n.cuts = cuts;
  n.misses = misses;
  n.combo = combo;
  n.maxCombo = maxCombo;
  if (!audioTime) return n;
  n.time = audioTime->_songTime;
  n.length = Tempo::SaneTime(MetaCore::Internals::songLength) ? MetaCore::Internals::songLength : 0;
  n.energy = std::clamp(MetaCore::Internals::health, 0.0f, 1.0f);
  n.beat = BeatAt(n.time, &n.bpm);
  if (spawnController && variableMovement) n.njs = variableMovement->_noteJumpMovementSpeed;
  if (MetaCore::Internals::songSpeed > 0.05f) n.songSpeed = MetaCore::Internals::songSpeed;
  return n;
}

float Density(float t0, float t1) {
  if (t1 <= t0) return 0;
  auto a = std::lower_bound(noteTimes.begin(), noteTimes.end(), t0);
  auto b = std::lower_bound(a, noteTimes.end(), t1);
  return static_cast<float>(b - a) / (t1 - t0);
}

float TimeToNextObject(float t) {
  float next = kNoNote;
  auto it = std::lower_bound(objectTimes.begin(), objectTimes.end(), t);
  if (it != objectTimes.end()) next = *it - t;
  size_t i = std::upper_bound(walls.begin(), walls.end(), std::make_pair(t, kNoNote)) - walls.begin();
  if (i > 0 && wallMaxEnd[i - 1] >= t) return 0;
  if (i < walls.size()) next = std::min(next, walls[i].first - t);
  return next;
}

float NoteLeadTime() {
  float lead = 2.0f;
  Guard("Song NoteLeadTime", [&] {
    if (spawnController && variableMovement && variableMovement->_spawnAheadTime > 0.1f)
      lead = variableMovement->_spawnAheadTime;
  });
  return lead;
}

float TimeToNextNote(float t) {
  auto it = std::lower_bound(noteTimes.begin(), noteTimes.end(), t);
  return it == noteTimes.end() ? kNoNote : *it - t;
}

void TakeCompanionNotes(std::vector<CompanionNote>& out) {
  out.clear();
  std::swap(out, companionNotes);
}
void KeepCompanionNote(NoteController* nc, NoteData* d, NoteCutInfo const* info) {
  int who = info ? info->saberType.value__ : d->get_colorType().value__;
  if (!active || (who != 0 && who != 1) || !ScoreGuard::CompanionPlaying(who)) return;
  CompanionNote n;
  n.note.time = d->get_time(), n.note.color = d->get_colorType().value__, n.note.lineIndex = d->get_lineIndex();
  n.note.lineLayer = d->get_noteLineLayer().value__, n.note.cutDirection = d->get_cutDirection().value__;
  n.result = !info ? 2 : 1;
  n.at = Current().time;
  if (auto t = nc->get_noteTransform()) n.position = t->get_position();
  if (info) {
    n.saberSpeed = info->saberSpeed, n.speedOk = info->speedOK, n.directionOk = info->directionOK;
    if (info->speedOK && info->directionOK && info->saberTypeOK && !info->wasCutTooSoon) n.result = 0;
  }
  if (companionNotes.size() >= 32) companionNotes.erase(companionNotes.begin());
  companionNotes.push_back(n);
}

CompanionPlay CompanionStats(int color) { return color == 0 || color == 1 ? companionPlay[color] : CompanionPlay{}; }

void BombsBetween(float t0, float t1, std::vector<NoteInfo>& out) {
  out.clear();
  auto it = std::lower_bound(bombs.begin(), bombs.end(), t0, [](NoteInfo const& n, float t) { return n.time < t; });
  for (; it != bombs.end() && it->time < t1; ++it) out.push_back(*it);
}

template <class T>
void StartingBetween(std::vector<T> const& all, float t0, float t1, std::vector<T>& out) {
  out.clear();
  if (t1 <= t0) return;
  auto it = std::lower_bound(all.begin(), all.end(), t0, [](T const& x, float t) { return x.time < t; });
  for (; it != all.end() && it->time < t1; ++it) out.push_back(*it);
}
void WallsBetween(float t0, float t1, std::vector<WallInfo>& out) { StartingBetween(wallInfos, t0, t1, out); }
void SlidersBetween(float t0, float t1, std::vector<SliderInfo>& out) { StartingBetween(sliders, t0, t1, out); }

void NotesBetween(float t0, float t1, int color, std::vector<NoteInfo>& out) {
  out.clear();
  if (t1 <= t0) return;
  size_t i = std::lower_bound(noteTimes.begin(), noteTimes.end(), t0) - noteTimes.begin();
  for (; i < notes.size() && notes[i].time < t1; i++)
    if (color < 0 || notes[i].color == color) out.push_back(notes[i]);
}

UnityEngine::Vector3 NoteCutPosition(NoteInfo const& n) {
  float x = (-1.5f + static_cast<float>(n.lineIndex)) * 0.6f;
  static constexpr float kPeak[3] = {0.85f, 1.4f, 1.9f};
  float y = kPeak[std::clamp(n.lineLayer, 0, 2)];
  float z = 0;
  Guard("Song NoteCutPosition", [&] {
    if (!spawnController || !movementData) return;
    auto precise = [](int v) {
      return v >= 1000 ? (v - 1000) / 1000.0f : v <= -1000 ? (v + 1000) / 1000.0f : static_cast<float>(v);
    };
    constexpr float kNoteLinesDistance = 0.6f;
    float offX = (-0.5f * static_cast<float>(movementData->_noteLinesCount - 1) + precise(n.lineIndex)) * kNoteLinesDistance;
    UnityEngine::Vector3 center = movementData->_centerPos, right = movementData->_rightVec;
    x = center.x + right.x * offX;
    z = center.z + right.z * offX;
    float peaks[3] = {movementData->_baseLinesHighestJumpPosY, movementData->_upperLinesHighestJumpPosY,
                      movementData->_topLinesHighestJumpPosY};
    float l = precise(n.lineLayer);
    int seg = std::clamp(static_cast<int>(std::floor(l)), 0, 1);
    y = peaks[seg] + (peaks[seg + 1] - peaks[seg]) * (l - static_cast<float>(seg));
    if (auto* p = il2cpp_utils::try_cast<PlayerHeightToJumpOffsetYProvider>(movementData->_jumpOffsetYProvider).value_or(nullptr))
      y += p->_jumpOffsetY;
    if (variableMovement) z = (variableMovement->_moveEndPosition.z + variableMovement->_jumpEndPosition.z) * 0.5f;
    if (playerTransforms) z += playerTransforms->get_headPseudoLocalZOnlyPos().z;
  });
  return {x, y, z};
}

void Subscribe(std::function<void(Event, int)> listener) {
  if (listener) listeners.push_back(std::move(listener));
}
}

namespace Song = PalSaber::Song;
using PalSaber::Guard;

MAKE_HOOK_MATCH(PalSaber_Song_ComboCut, &ComboController::HandleNoteWasCut, void, ComboController* self,
                NoteController* noteController, ByRef<NoteCutInfo> info) {
  int before = 0;
  Guard("Song combo cut (pre)", [&] { before = self->_combo; });
  PalSaber_Song_ComboCut(self, noteController, info);
  Guard("Song combo cut", [&] {
    NoteData* d = noteController ? noteController->get_noteData() : nullptr;
    if (!d) return;
    bool bomb = d->get_gameplayType() == NoteData_GameplayType::Bomb;
    if (!bomb && MetaCore::Stats::IsFakeNote(d)) return;
    Song::ComboChanged(self, before, !bomb && Song::Counted(d), info->get_allIsOK(), bomb, info->saberType.value__, true,
                       d->get_time());
    if (!bomb && Song::Counted(d)) Song::KeepCompanionNote(noteController, d, &*info);
  });
}

MAKE_HOOK_MATCH(PalSaber_Song_ComboMiss, &ComboController::HandleNoteWasMissed, void, ComboController* self,
                NoteController* noteController) {
  int before = 0;
  Guard("Song combo miss (pre)", [&] { before = self->_combo; });
  PalSaber_Song_ComboMiss(self, noteController);
  Guard("Song combo miss", [&] {
    NoteData* d = noteController ? noteController->get_noteData() : nullptr;
    if (!d || d->get_gameplayType() == NoteData_GameplayType::Bomb || MetaCore::Stats::IsFakeNote(d)) return;
    Song::ComboChanged(self, before, Song::Counted(d), false, false, d->get_colorType().value__, false, d->get_time());
    if (Song::Counted(d)) Song::KeepCompanionNote(noteController, d, nullptr);
  });
}

MAKE_HOOK_MATCH(PalSaber_Song_ComboWall, &ComboController::HandlePlayerHeadDidEnterObstacles, void,
                ComboController* self) {
  int before = 0;
  Guard("Song combo wall (pre)", [&] { before = self->_combo; });
  PalSaber_Song_ComboWall(self);
  Guard("Song combo wall", [&] { Song::ComboChanged(self, before, false, false, false, -1); });
}

MAKE_HOOK_MATCH(PalSaber_Song_SoloFinish, &StandardLevelGameplayManager::HandleSongDidFinish, void,
                StandardLevelGameplayManager* self) {
  PalSaber_Song_SoloFinish(self);
  Guard("Song solo finish", [&] { Song::CheckEndState(self->_levelEndStateType); });
}

MAKE_HOOK_MATCH(PalSaber_Song_SoloFail, &StandardLevelGameplayManager::HandleGameEnergyDidReach0, void,
                StandardLevelGameplayManager* self) {
  PalSaber_Song_SoloFail(self);
  Guard("Song solo fail", [&] { Song::CheckEndState(self->_levelEndStateType); });
}

MAKE_HOOK_MATCH(PalSaber_Song_MissionFinish, &MissionLevelGameplayManager::HandleSongDidFinish, void,
                MissionLevelGameplayManager* self) {
  PalSaber_Song_MissionFinish(self);
  Guard("Song mission finish", [&] { Song::CheckEndState(self->_levelEndStateType); });
}

MAKE_HOOK_MATCH(PalSaber_Song_MissionFail, &MissionLevelGameplayManager::HandleGameEnergyDidReach0, void,
                MissionLevelGameplayManager* self) {
  PalSaber_Song_MissionFail(self);
  Guard("Song mission fail", [&] { Song::CheckEndState(self->_levelEndStateType); });
}

MAKE_HOOK_MATCH(PalSaber_Song_MissionObjectiveFail,
                &MissionLevelGameplayManager::HandleMissionObjectiveCheckersManagerObjectiveDidFail, void,
                MissionLevelGameplayManager* self) {
  PalSaber_Song_MissionObjectiveFail(self);
  Guard("Song mission objective fail", [&] { Song::CheckEndState(self->_levelEndStateType); });
}

MAKE_HOOK_MATCH(PalSaber_Song_StartSong, &AudioTimeSyncController::StartSong, void, AudioTimeSyncController* self,
                float startTimeOffset) {
  PalSaber_Song_StartSong(self, startTimeOffset);
  Guard("Song start", [&] {
    if (!Song::inScene || Song::active) return;
    Song::audioTime = self;
    Song::OnMapStarted();
  });
}

MAKE_HOOK_MATCH(PalSaber_Song_MultiStart, &MultiplayerLocalActivePlayerGameplayManager::Start, void,
                MultiplayerLocalActivePlayerGameplayManager* self) {
  PalSaber_Song_MultiStart(self);
  Guard("Song multiplayer start", [&] { Song::multiplayer = true; });
}

MAKE_HOOK_MATCH(PalSaber_Song_MultiFinish, &MultiplayerLocalActivePlayerGameplayManager::HandleSongDidFinish, void,
                MultiplayerLocalActivePlayerGameplayManager* self) {
  PalSaber_Song_MultiFinish(self);
  Guard("Song multiplayer finish", [&] { Song::End(Song::Event::Finished); });
}

MAKE_HOOK_MATCH(PalSaber_Song_MultiFail, &MultiplayerLocalActivePlayerGameplayManager::PerformPlayerFail, void,
                MultiplayerLocalActivePlayerGameplayManager* self) {
  PalSaber_Song_MultiFail(self);
  Guard("Song multiplayer fail", [&] { Song::End(Song::Event::Failed); });
}

MAKE_HOOK_MATCH(PalSaber_Song_MultiGiveUp, &MultiplayerLocalActivePlayerGameplayManager::PerformPlayerGivenUp, void,
                MultiplayerLocalActivePlayerGameplayManager* self) {
  PalSaber_Song_MultiGiveUp(self);
  Guard("Song multiplayer give up", [&] { Song::End(Song::Event::Quit); });
}

MAKE_HOOK_MATCH(PalSaber_Song_SpawnStart, &BeatmapObjectSpawnController::Start, void,
                BeatmapObjectSpawnController* self) {
  PalSaber_Song_SpawnStart(self);
  Guard("Song spawn start", [&] {
    auto* local = MetaCore::Internals::beatmapData;
    if (local && Song::inScene && self->_beatmapData != reinterpret_cast<IReadonlyBeatmapData*>(local)) {
      static int rejected = 0;
      if (rejected++ < 5) ((void)0);
      return;
    }
    if (Song::spawnController && Song::spawnController.ptr() != self) return;
    Song::spawnController = self;
    Song::movementData = self->_beatmapObjectSpawnMovementData;
    Song::variableMovement =
        il2cpp_utils::try_cast<VariableMovementDataProvider>(self->_variableMovementDataProvider).value_or(nullptr);
    if (Song::variableMovement) Song::playerTransforms = Song::variableMovement->_playerTransforms.unsafePtr();
    if (Song::inScene && !Song::timelineBuilt) Song::BuildTimeline(self->_beatmapData);
  });
}

void PalSaber::Song::InstallHooks() {
  using namespace MetaCore::Events;
  AddCallback(GameplaySceneStarted, [] { Guard("Song scene started", [] { OnSceneStarted(); }); });
  AddCallback(MapPaused, [] {
    Guard("Song paused", [] {
      if (!active || paused || multiplayer) return;
      paused = true;
      Emit(Event::Paused, 0);
    });
  });
  AddCallback(MapUnpaused, [] {
    Guard("Song resumed", [] {
      if (!active || !paused) return;
      paused = false;
      Emit(Event::Resumed, 0);
    });
  });
  AddCallback(MapEnded, [] { Guard("Song map ended", [] { OnMapEnded(); }); });
  AddCallback(MapRestarted, [] { Guard("Song map restarted", [] { End(Event::Quit); }); });
  AddCallback(GameplaySceneEnded, [] { Guard("Song scene ended", [] { OnSceneEnded(); }); });

  PALSABER_INSTALL_HOOK(Logger, PalSaber_Song_ComboCut);
  PALSABER_INSTALL_HOOK(Logger, PalSaber_Song_ComboMiss);
  PALSABER_INSTALL_HOOK(Logger, PalSaber_Song_ComboWall);
  PALSABER_INSTALL_HOOK(Logger, PalSaber_Song_SoloFinish);
  PALSABER_INSTALL_HOOK(Logger, PalSaber_Song_SoloFail);
  PALSABER_INSTALL_HOOK(Logger, PalSaber_Song_MissionFinish);
  PALSABER_INSTALL_HOOK(Logger, PalSaber_Song_MissionFail);
  PALSABER_INSTALL_HOOK(Logger, PalSaber_Song_MissionObjectiveFail);
  PALSABER_INSTALL_HOOK(Logger, PalSaber_Song_StartSong);
  PALSABER_INSTALL_HOOK(Logger, PalSaber_Song_MultiStart);
  PALSABER_INSTALL_HOOK(Logger, PalSaber_Song_MultiFinish);
  PALSABER_INSTALL_HOOK(Logger, PalSaber_Song_MultiFail);
  PALSABER_INSTALL_HOOK(Logger, PalSaber_Song_MultiGiveUp);
  PALSABER_INSTALL_HOOK(Logger, PalSaber_Song_SpawnStart);
}
