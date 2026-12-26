#include "Core/Paths.hpp"
#include "Core/PrivateLog.hpp"
#include "Brain/HardParts.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>
#include <unordered_map>
#include <vector>

#include "Brain/Personality.hpp"
#include "Core/LevelPicker.hpp"
#include "Core/LevelPickerInternal.hpp"
#include "Core/Song.hpp"
#include "GlobalNamespace/BeatmapLevel.hpp"
#include "Utils/Rng.hpp"
#include "beatsaber-hook/shared/rapidjson/include/rapidjson/document.h"
#include "beatsaber-hook/shared/rapidjson/include/rapidjson/stringbuffer.h"
#include "beatsaber-hook/shared/rapidjson/include/rapidjson/writer.h"
#include "fmt/format.h"
#include "Utils/SafeJson.hpp"
#include "logging.hpp"
#include "Core/SealedFiles.hpp"
#include "metacore/shared/internals.hpp"

namespace PalSaber::HardParts {
namespace {
constexpr int kVersion = 1, kMaxMaps = 400, kMaxSections = 400;
constexpr float kSection = 4;
constexpr int kMost = 3;
constexpr float kApart = 20;
std::string Path() { return Paths::Data() + "troublespots.json"; }

struct Record {
  int64_t t = 0;
  std::vector<uint16_t> plays, misses;
};
using Records = std::unordered_map<std::string, Record>;
Records record;
bool loaded = false, readOnly = false;
bool locked = false;
size_t sent = 0;
int taken = -1;
struct Played {
  std::string key;
  int64_t t;
  int reached;
  std::vector<uint16_t> misses;
};
std::vector<Played> session;
int Apply(Records& to, Played const& p) {
  auto& r = to[p.key];
  r.t = p.t;
  if ((int)r.plays.size() < (int)p.misses.size()) r.plays.resize(p.misses.size()), r.misses.resize(p.misses.size());
  int missed = 0;
  for (int i = 0; i < (int)p.misses.size(); i++) {
    if (i >= p.reached && p.misses[i] == 0) continue;
    if (r.plays[i] < 65535) r.plays[i]++;
    r.misses[i] = (uint16_t)std::min(65535, r.misses[i] + p.misses[i]);
    missed += p.misses[i];
  }
  return missed;
}

bool Parse(std::string const& text, Records& out, bool& newer) {
  rapidjson::Document d;
  SafeJson::Parse(d, text);
  bool ok = !d.HasParseError() && d.IsObject() && d.HasMember("version") && d["version"].IsInt() && d.HasMember("maps") && d["maps"].IsObject();
  newer = ok && d["version"].GetInt() > kVersion;
  if (newer) return true;
  if (!ok || d["version"].GetInt() != kVersion) return false;
  for (auto const& m : d["maps"].GetObject()) {
    auto const& v = m.value;
    if (!v.IsObject() || !v.HasMember("p") || !v["p"].IsArray() || !v.HasMember("m") || !v["m"].IsArray()) continue;
    Record r;
    r.t = v.HasMember("t") && v["t"].IsInt64() ? v["t"].GetInt64() : 0;
    for (auto const& x : v["p"].GetArray())
      if ((int)r.plays.size() < kMaxSections) r.plays.push_back(x.IsInt() ? (uint16_t)std::clamp(x.GetInt(), 0, 65535) : 0);
    for (auto const& x : v["m"].GetArray())
      if ((int)r.misses.size() < kMaxSections) r.misses.push_back(x.IsInt() ? (uint16_t)std::clamp(x.GetInt(), 0, 65535) : 0);
    r.misses.resize(r.plays.size());
    out[m.name.GetString()] = std::move(r);
  }
  return true;
}
std::string Serialize(Records& rec) {
  if ((int)rec.size() > kMaxMaps) {
    std::vector<std::pair<int64_t, std::string>> by;
    for (auto const& [k, r] : rec) by.push_back({r.t, k});
    std::sort(by.begin(), by.end());
    for (size_t i = 0; i + kMaxMaps < by.size(); i++) rec.erase(by[i].second);
  }
  rapidjson::StringBuffer sb;
  rapidjson::Writer<rapidjson::StringBuffer> w(sb);
  w.StartObject();
  w.Key("version");
  w.Int(kVersion);
  w.Key("maps");
  w.StartObject();
  for (auto const& [k, r] : rec) {
    w.Key(k.c_str(), (rapidjson::SizeType)k.size());
    w.StartObject();
    w.Key("t");
    w.Int64(r.t);
    w.Key("p");
    w.StartArray();
    for (auto x : r.plays) w.Int(x);
    w.EndArray();
    w.Key("m");
    w.StartArray();
    for (auto x : r.misses) w.Int(x);
    w.EndArray();
    w.EndObject();
  }
  w.EndObject();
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
  record.clear();
  if (again) session.erase(session.begin(), session.begin() + (long)std::min(sent, session.size())), sent = 0;
  bool newer = false;
  if (!r.text.empty() && !Parse(r.text, record, newer)) {
    record.clear();
    if (readOnly || locked) readOnly = true, WARN("HardParts: troublespots.json corrupt: read-only");
    else SealedFiles::SetAside(Path());
  }
  if (newer) record.clear(), readOnly = true, WARN("HardParts: troublespots.json from a newer version: ignored, read-only this session");
  if (readOnly && r.text.empty()) WARN("HardParts: troublespots.json unreadable: read-only");
  if (!session.empty()) {
    for (auto const& p : session) Apply(record, p);
    Save();
  }
}

void Save() {
  if (readOnly || !loaded) return;
  if (locked) {
    bool in = SealedFiles::Update(Path(), [played = session](std::string const& stored) {
      Records rec;
      bool newer = false;
      if (!stored.empty() && (!Parse(stored, rec, newer) || newer)) return stored;
      for (auto const& p : played) Apply(rec, p);
      return Serialize(rec);
    });
    if (in) sent = session.size();
    else Load();
    return;
  }
  SealedFiles::Write(Path(), Serialize(record));
  session.clear(), sent = 0;
}

std::string key;
bool off = true, recording = false;
std::vector<uint16_t> runMisses;
float lastTime = 0;
std::vector<Part> plan;
std::string offWhy;

std::string MapKey() {
  auto level = MetaCore::Internals::beatmapLevel;
  if (!level || !level->levelID) return "";
  auto k = MetaCore::Internals::beatmapKey;
  return fmt::format("{}|{}|{}", static_cast<std::string>(level->levelID), LevelPicker::detail::CharName(k.beatmapCharacteristic.unsafePtr()),
                     (int)k.difficulty.value__);
}

void FromYou(Record const& r, std::vector<Part>& out) {
  int sum = 0, plays = 0, n = 0;
  for (size_t i = 0; i < r.plays.size(); i++)
    if (r.plays[i] > 0) sum += r.misses[i], plays += r.plays[i], n++;
  if (n < 4 || plays == 0) return;
  float avg = (float)sum / plays;
  Part p;
  bool in = false;
  for (size_t i = 0; i < r.plays.size(); i++) {
    float rate = r.plays[i] >= 2 ? (float)r.misses[i] / r.plays[i] : 0;
    bool bad = r.plays[i] >= 2 && r.misses[i] >= 2 && rate >= 0.6f && rate >= 2 * avg;
    if (bad && !in) {
      in = true;
      p = {};
      p.start = i * kSection, p.end = (i + 1) * kSection, p.strength = rate / std::max(avg, 0.05f);
    } else if (bad) {
      p.end = (i + 1) * kSection;
      p.strength = std::max(p.strength, rate / std::max(avg, 0.05f));
    } else if (in) {
      in = false;
      out.push_back(p);
    }
  }
  if (in) out.push_back(p);
}

void MakePlan(Song::Now const& s) {
  plan.clear();
  std::vector<Part> all;
  if (auto it = record.find(key); !key.empty() && it != record.end()) FromYou(it->second, all);
  std::stable_sort(all.begin(), all.end(), [](Part const& a, Part const& b) { return a.strength > b.strength; });
  float react = std::clamp(CurrentPersonality().reactToPlay, 0.3f, 1.5f);
  int voiced = 0;
  std::string log;
  for (auto& p : all) {
    if ((int)plan.size() >= kMost) break;
    if (p.start < 8 || p.start > s.length - 3) continue;
    bool near = false;
    for (auto const& q : plan) near |= std::abs(q.start - p.start) < kApart || (p.start < q.end + 6 && q.start < p.end + 6);
    if (near) continue;
    float keep = std::min(0.95f, (0.65f + 0.08f * std::min(p.strength - 2, 3.0f)) * react);
    bool kept = Rng::Chance(keep);
    log += fmt::format(" {:.0f}-{:.0f}s x{:.1f} {:.0f}%{}", p.start, p.end, p.strength, 100 * keep, kept ? "" : " (skipped)");
    if (!kept) continue;
    p.end = std::min(p.end, p.start + 8);
    p.lead = Rng::Range(1.5f, 3);
    p.voiced = voiced < 2 && Rng::Chance(0.45f);
    voiced += p.voiced;
    plan.push_back(p);
  }
  std::sort(plan.begin(), plan.end(), [](Part const& a, Part const& b) { return a.start < b.start; });
}

void OnEnded();
void OnStarted() {
  if (recording) OnEnded();
  auto s = Song::Current();
  Load();
  bool practice = LevelPicker::StartedInPractice() && !s.campaign && !s.multiplayer;
  off = practice || s.replay || s.multiplayer;
  offWhy = practice ? "practice mode" : s.replay ? "a replay" : s.multiplayer ? "multiplayer" : "";
  recording = !off && s.songSpeed > 0.99f && s.songSpeed < 1.01f;
  key = MapKey();
  if (key.empty()) recording = false;
  runMisses.assign(std::min(kMaxSections, (int)std::ceil(std::max(s.length, 1.0f) / kSection)), 0);
  lastTime = 0;
  plan.clear();
  if (off) return ((void)0);
  MakePlan(s);
}

void OnEnded() {
  if (!recording || lastTime < 10) return;
  recording = false;
  int reached = std::min((int)runMisses.size(), (int)(lastTime / kSection));
  Played p{key, (int64_t)std::time(nullptr), reached, runMisses};
  int missed = Apply(record, p);
  session.push_back(std::move(p));
  Save();
}
}

void Install() {
  SealedFiles::Preload(Path(), [] { if (loaded) Load(); });
  Song::Subscribe([](Song::Event e, int) {
    auto s = Song::Current();
    if (e == Song::Event::Started) return OnStarted();
    if (recording) lastTime = std::max(lastTime, s.time);
    if ((e == Song::Event::Miss || e == Song::Event::BombHit) && recording) {
      int i = (int)(s.time / kSection);
      if (i >= 0 && i < (int)runMisses.size() && runMisses[i] < 65535) runMisses[i]++;
    }
    if (e == Song::Event::Finished || e == Song::Event::Failed || e == Song::Event::Quit) {
      if (e == Song::Event::Finished) lastTime = std::max(lastTime, s.length);
      OnEnded();
      plan.clear();
    }
  });
}

bool Off() { return off; }

bool Next(Part& out) {
  auto s = Song::Current();
  if (off || !s.active) return false;
  while (!plan.empty() && plan.front().start <= s.time) {
    plan.erase(plan.begin());
  }
  if (plan.empty()) return false;
  out = plan.front();
  return true;
}
void Taken() {
  if (!plan.empty()) plan.erase(plan.begin());
}
void Skip(char const* why) {
  if (plan.empty()) return;
  plan.erase(plan.begin());
}

}
