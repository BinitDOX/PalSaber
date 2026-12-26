#include "Core/PrivateLog.hpp"
#include "Core/Paths.hpp"
#include "Core/HerScores.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>
#include <vector>

#include "Config.hpp"
#include "Core/Context.hpp"
#include "Core/LevelPickerInternal.hpp"
#include "Core/ScoreGuard.hpp"
#include "Core/Song.hpp"
#include "GlobalNamespace/BeatmapCharacteristicSO.hpp"
#include "GlobalNamespace/BeatmapDifficulty.hpp"
#include "GlobalNamespace/BeatmapKey.hpp"
#include "GlobalNamespace/PlayerData.hpp"
#include "GlobalNamespace/PlayerLevelStatsData.hpp"
#include "GlobalNamespace/StandardLevelDetailView.hpp"
#include "HMUI/CurvedTextMeshPro.hpp"
#include "Npc/Content.hpp"
#include "TMPro/FontStyles.hpp"
#include "TMPro/TextAlignmentOptions.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/Transform.hpp"
#include "UnityEngine/UI/Button.hpp"
#include "Utils/Guard.hpp"
#include "Utils/Math.hpp"
#include "Utils/Rng.hpp"
#include "beatsaber-hook/shared/rapidjson/include/rapidjson/document.h"
#include "beatsaber-hook/shared/rapidjson/include/rapidjson/stringbuffer.h"
#include "beatsaber-hook/shared/rapidjson/include/rapidjson/writer.h"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "bsml/shared/BSML-Lite.hpp"
#include "Utils/SafeJson.hpp"
#include "logging.hpp"
#include "Core/SealedFiles.hpp"
#include "metacore/shared/songs.hpp"
#include "metacore/shared/stats.hpp"

namespace PalSaber::HerScores {
using namespace M;
namespace {
constexpr int kVersion = 1;
std::string Path() { return Paths::Data() + "herscores.json"; }

Book book;
bool loaded = false, readOnly = false;
bool locked = false;
size_t sent = 0;
int taken = -1;
std::vector<std::pair<Key, Run>> session;
std::string shownFor;
float poll = 0;
SafePtrUnity<UnityEngine::Component> label;

bool Parse(std::string const& text, Book& out, bool& newer) {
  rapidjson::Document d;
  SafeJson::Parse(d, text);
  bool object = !d.HasParseError() && d.IsObject() && d.HasMember("version") && d["version"].IsInt();
  newer = object && d["version"].GetInt() > kVersion;
  if (!object || !d.HasMember("scores") || !d["scores"].IsArray()) return false;
  for (auto const& s : d["scores"].GetArray()) {
    if (!s.IsObject()) continue;
    auto text = [&](char const* k) { return s.HasMember(k) && s[k].IsString() ? std::string(s[k].GetString()) : std::string(); };
    auto number = [&](char const* k) { return s.HasMember(k) && s[k].IsInt64() ? s[k].GetInt64() : (int64_t)0; };
    auto yes = [&](char const* k) { return s.HasMember(k) && s[k].IsBool() && s[k].GetBool(); };
    Key k{text("who"), text("level"), text("characteristic"), (int)number("difficulty")};
    if (k.character.empty() || k.level.empty()) continue;
    Entry e;
    e.best = {(int)number("score"), (int)number("most"), (int)number("misses"), yes("fullCombo"), number("passes") > 0, number("when")};
    e.plays = (int)number("plays"), e.passes = (int)number("passes");
    if (e.passes <= 0 || e.best.most <= 0) continue;
    out[k] = e;
  }
  return true;
}
std::string Serialize(Book const& b) {
  rapidjson::StringBuffer sb;
  rapidjson::Writer<rapidjson::StringBuffer> w(sb);
  auto text = [&](char const* k, std::string const& v) { w.Key(k), w.String(v.c_str(), (rapidjson::SizeType)v.size()); };
  auto number = [&](char const* k, int64_t v) { w.Key(k), w.Int64(v); };
  w.StartObject();
  number("version", kVersion);
  w.Key("scores");
  w.StartArray();
  for (auto const& [k, e] : b) {
    w.StartObject();
    text("who", k.character), text("level", k.level), text("characteristic", k.characteristic), number("difficulty", k.difficulty);
    number("score", e.best.score), number("most", e.best.most), number("misses", e.best.misses), number("when", e.best.when);
    w.Key("fullCombo"), w.Bool(e.best.fullCombo);
    number("plays", e.plays), number("passes", e.passes);
    w.EndObject();
  }
  w.EndArray();
  w.EndObject();
  return std::string(sb.GetString(), sb.GetSize());
}

void Save();
void Load() {
  if (loaded && taken == SealedFiles::Generation(Path())) return;
  Seal::Loaded r;
  int gen = 0;
  if (!SealedFiles::Take(Path(), r, &gen)) return;
  bool again = loaded;
  loaded = true, taken = gen;
  readOnly = r.state == Seal::State::ReadOnly, locked = r.state == Seal::State::Locked;
  book.clear();
  if (again) session.erase(session.begin(), session.begin() + (long)std::min(sent, session.size())), sent = 0;
  bool newer = false;
  if (!r.text.empty() && !Parse(r.text, book, newer)) {
    book.clear();
    if (readOnly || locked) readOnly = true, WARN("Companion scores: file corrupt: read-only this session");
    else SealedFiles::SetAside(Path());
  }
  if (newer) readOnly = true, WARN("Companion scores: file from a newer version: read-only");
  if (readOnly && r.text.empty()) WARN("Companion scores: file unreadable: read-only this session");
  if (!session.empty()) {
    for (auto const& [k, run] : session) Add(book, k, run);
    Save();
  }
}

void Save() {
  if (readOnly || !loaded) return;
  if (locked) {
    bool in = SealedFiles::Update(Path(), [runs = session](std::string const& stored) {
      Book b;
      bool newer = false;
      if (!stored.empty() && (!Parse(stored, b, newer) || newer)) return stored;
      for (auto const& [k, run] : runs) Add(b, k, run);
      return Serialize(b);
    });
    if (in) sent = session.size();
    else Load();
    return;
  }
  SealedFiles::Write(Path(), Serialize(book));
  session.clear(), sent = 0;
}

std::string Who() { return getPluginConfig().Character.GetValue(); }

bool ThisSong(Key& k, bool last) {
  auto key = MetaCore::Songs::GetSelectedKey(last);
  if (!key.levelId) return false;
  k = {Who(), std::string(key.levelId), LevelPicker::detail::CharName(key.beatmapCharacteristic.unsafePtr()), key.difficulty.value__};
  return !k.level.empty();
}
Entry const* Find(Key const& k) {
  Load();
  auto it = book.find(k);
  return it == book.end() ? nullptr : &it->second;
}

float Yours(int most) {
  auto player = LevelPicker::detail::Player();
  auto key = MetaCore::Songs::GetSelectedKey(true);
  if (!player || !key.levelId || most <= 0) return 0;
  auto stats = player->TryGetPlayerLevelStatsData(byref(key));
  return stats ? 100.0f * (float)stats->_highScore / (float)most : 0;
}

void RunEnded(bool passed) {
  if (!ScoreGuard::IsHerRun()) return;
  namespace S = MetaCore::Stats;
  auto s = Song::Current();
  int hers = 0, lost = 0;
  for (int c : {0, 1}) {
    auto p = Song::CompanionStats(c);
    hers += p.good + p.bad + p.missed, lost += p.bad + p.missed;
  }
  int notes = S::GetSongNotes(S::BothSabers);
  if (s.multiplayer || s.replay || s.cuts + s.misses > 0) return ((void)0);
  if (hers <= 0 || (passed && hers < 0.97f * (float)notes)) return ((void)0);
  Run r;
  r.score = S::GetScore(S::BothSabers), r.most = S::GetSongMaxScore();
  r.misses = lost, r.passed = passed;
  r.fullCombo = passed && S::GetFullCombo(S::BothSabers);
  Record(r);
}

void ShowLine() {
  GlobalNamespace::StandardLevelDetailView* page = LevelPicker::detail::DetailPage();
  Key k;
  Entry const* e = page && ThisSong(k, false) ? Find(k) : nullptr;
  if (e && e->passes == 0) e = nullptr;
  if (!e) {
    if (label && !shownFor.empty()) label->get_gameObject()->SetActive(false);
    shownFor.clear();
    return;
  }
  float yours = Yours(e->best.most);
  std::string line = Line(yours, *e, Content::DisplayName(Who()));
  bool there = label && label->get_transform()->IsChildOf(page->get_transform());
  if (there && line == shownFor && label->get_gameObject()->get_activeSelf()) return;
  if (!there) {
    if (label) UnityEngine::Object::Destroy(label->get_gameObject());
    auto t = BSML::Lite::CreateText(page->get_transform(), "", TMPro::FontStyles::Normal, 3.4f, {0, 0}, {70, 5});
    t->set_alignment(TMPro::TextAlignmentOptions::Center);
    t->set_richText(true);
    t->set_enableWordWrapping(false);
    t->set_raycastTarget(false);
    label = t;
  }
  if (auto play = page->_actionButton) {
    auto at = page->get_transform()->InverseTransformPoint(play->get_transform()->get_position());
    label->get_transform()->set_localPosition(v3(0, at.y - 7.0f, at.z));
  }
  reinterpret_cast<HMUI::CurvedTextMeshPro*>(label.ptr())->set_text(line);
  label->get_gameObject()->SetActive(true);
  if (shownFor != line) ((void)0);
  shownFor = line;
}
}

void Init() {
  SealedFiles::Preload(Path(), [] { if (loaded) Load(); });
  Song::Subscribe([](Song::Event e, int) {
    if (e != Song::Event::Finished && e != Song::Event::Failed) return;
    Guard("Companion scores", [&] { RunEnded(e == Song::Event::Finished); });
  });
}

void Record(Run const& run) {
  Key k;
  if (!ThisSong(k, true)) return WARN("Companion scores: song unknown: not saved");
  Load();
  Run r = run;
  r.when = (int64_t)std::time(nullptr);
  bool best = Add(book, k, r);
  session.push_back({k, r});
  Save();
}

bool ForThisSong(Entry& out) {
  Key k;
  auto e = ThisSong(k, true) ? Find(k) : nullptr;
  if (e) out = *e;
  return e;
}

std::string Remark() {
  Entry e;
  auto s = Song::Current();
  if (ScoreGuard::RunInterfered() || s.multiplayer || s.replay || !ForThisSong(e) || e.passes == 0) return "";
  int most = MetaCore::Stats::GetSongMaxScore();
  if (most <= 0 || s.cuts + s.misses < 0.9f * (float)MetaCore::Stats::GetSongNotes(MetaCore::Stats::BothSabers)) return "";
  float you = 100.0f * (float)MetaCore::Stats::GetScore(MetaCore::Stats::BothSabers) / (float)most, her = e.Percent();
  static int last = -1;
  auto pick = [&](std::initializer_list<char const*> lines) {
    int i = Rng::RangeInt(0, (int)lines.size() - 1);
    if (i == last) i = (i + 1) % (int)lines.size();
    return std::string(lines.begin()[last = i]);
  };
  if (you > her) return Rng::Chance(0.75f) ? pick({"hey, you beat my score!", "whoa, better than me!", "mou... I'll win that back"}) : "";
  if (her - you < 1.5f) return Rng::Chance(0.7f) ? pick({"nice! so close to mine", "whoa, almost my score!", "hehe, still mine~"}) : "";
  return Rng::Chance(0.25f) ? pick({"hehe, mine's still up there~", "nice! I'm still ahead~"}) : "";
}

void Update(float dt) {
  if (Context::Current() != GameContext::Menu || (poll -= dt) > 0) return;
  poll = 0.4f;
  Guard("Companion scores line", [] { ShowLine(); });
}

}
