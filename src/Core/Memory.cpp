#include "Core/Paths.hpp"
#include "Core/Memory.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <set>
#include <sstream>
#include <thread>
#include <utility>

#include "Brain/FirstMeeting.hpp"
#include "Config.hpp"
#include "Core/SealedFiles.hpp"
#include "beatsaber-hook/shared/rapidjson/include/rapidjson/document.h"
#include "beatsaber-hook/shared/rapidjson/include/rapidjson/stringbuffer.h"
#include "beatsaber-hook/shared/rapidjson/include/rapidjson/writer.h"
#include "Utils/SafeJson.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace {
constexpr int kVersion = 1;
std::string Path() { return Paths::Data() + "state.json"; }
int64_t awayAtStart = -2;
std::atomic<bool> readOnly = false;
}

int64_t Memory::AwaySeconds() { return awayAtStart; }
int64_t firstMetAtStart = 0;
int sessionsAtStart = -2;
int64_t Memory::FirstMet() { return firstMetAtStart; }
int Memory::SessionsBefore() { return sessionsAtStart == -2 ? -1 : sessionsAtStart; }
bool firstMetGuessed = false;
bool Memory::FirstMetGuessed() { return firstMetGuessed; }
int lastHugAtStart = -2;
std::atomic<int> hugThisRun = -1;
bool Memory::HuggedLastTime() { return lastHugAtStart == 1; }
void Memory::GreetingHug(bool hugged) { hugThisRun = hugged ? 1 : 0; }

namespace {
std::set<std::string> met;
std::set<std::string> metNow;
bool saveSoon = false;
bool metLoaded = false;
std::string Lower(std::string s) {
  for (char& c : s) c = (char)std::tolower((unsigned char)c);
  return s;
}
}
bool Memory::Met(std::string const& model) { return !metLoaded || met.count("*") || met.count(Lower(model)); }
bool Memory::MetAnybody() { return !metLoaded || !met.empty(); }
void Memory::SetMet(std::string const& model) { met.insert(Lower(model)), metNow.insert(Lower(model)), saveSoon = true; }
bool Memory::TakeSaveSoon() { return std::exchange(saveSoon, false); }

namespace {
int taken = -1;
bool locked = false;
Memory start;
Memory sent;
Memory lastLocked;
bool haveLast = false;
std::atomic<bool> blind = false;
std::string extras = "{}";

bool Parse(std::string const& text, Memory& m, bool& newer, std::string* keep, std::set<std::string>* metOut = nullptr, bool* hasMet = nullptr) {
  rapidjson::Document d;
  SafeJson::Parse(d, text);
  if (d.HasParseError() || !d.IsObject()) return false;
  newer = d.HasMember("version") && d["version"].IsInt() && d["version"].GetInt() > kVersion;
  if (d.HasMember("affection") && d["affection"].IsNumber()) m.affection = d["affection"].GetFloat();
  if (d.HasMember("pats") && d["pats"].IsInt()) m.pats = d["pats"].GetInt();
  if (d.HasMember("bestRally") && d["bestRally"].IsInt()) m.bestRally = d["bestRally"].GetInt();
  if (d.HasMember("lastSeen") && d["lastSeen"].IsInt64()) m.lastSeen = d["lastSeen"].GetInt64();
  auto tally = [](rapidjson::Value const& from, char const* you, char const* her, char const* draws) {
    auto number = [&](char const* key) { return from.HasMember(key) && from[key].IsInt() ? from[key].GetInt() : 0; };
    return Rivalry::Tally{number(you), number(her), number(draws)};
  };
  if (d.HasMember("rivals") && d["rivals"].IsObject()) {
    for (auto it = d["rivals"].MemberBegin(); it != d["rivals"].MemberEnd(); ++it)
      if (it->value.IsObject()) m.rivals[it->name.GetString()] = tally(it->value, "you", "her", "draws");
  } else if (auto shared = tally(d, "rivalYou", "rivalHer", "rivalDraws"); shared.you + shared.her + shared.draws > 0) {
    m.rivals[getPluginConfig().Character.GetValue()] = shared;
  }
  if (d.HasMember("sessions") && d["sessions"].IsInt()) m.sessions = d["sessions"].GetInt();
  if (d.HasMember("firstMet") && d["firstMet"].IsInt64()) m.firstMet = d["firstMet"].GetInt64();
  if (hasMet) *hasMet = d.HasMember("met") && d["met"].IsArray();
  if (metOut && d.HasMember("met") && d["met"].IsArray())
    for (auto const& one : d["met"].GetArray())
      if (one.IsString()) metOut->insert(Lower(one.GetString()));
  if (keep) {
    static constexpr char const* kKnown[] = {"version", "affection", "pats", "bestRally", "lastSeen", "sessions", "firstMet", "lastHug",
                                             "met", "rivals", "rivalYou", "rivalHer", "rivalDraws"};
    rapidjson::Document x;
    x.SetObject();
    for (auto it = d.MemberBegin(); it != d.MemberEnd(); ++it) {
      bool known = false;
      for (char const* k : kKnown) known = known || std::string_view(it->name.GetString()) == k;
      if (!known) x.AddMember(rapidjson::Value(it->name, x.GetAllocator()), rapidjson::Value(it->value, x.GetAllocator()), x.GetAllocator());
    }
    rapidjson::StringBuffer sb;
    rapidjson::Writer<rapidjson::StringBuffer> w(sb);
    x.Accept(w);
    *keep = std::string(sb.GetString(), sb.GetSize());
  }
  return true;
}
bool LastHug(std::string const& text) {
  rapidjson::Document d;
  SafeJson::Parse(d, text);
  return !d.HasParseError() && d.IsObject() && d.HasMember("lastHug") && d["lastHug"].IsBool() && d["lastHug"].GetBool();
}
}

void Memory::Preload() { SealedFiles::Preload(Path()); }
bool Memory::Ready() {
  Seal::Loaded r;
  return SealedFiles::Take(Path(), r);
}
bool Memory::Stale() { return Ready() && taken >= 0 && SealedFiles::Generation(Path()) != taken; }

Memory Memory::Load() {
  Memory m;
  Seal::Loaded r;
  int gen = 0;
  if (!SealedFiles::Take(Path(), r, &gen)) return m;
  bool again = taken >= 0;
  if (again && gen == taken && locked && haveLast && r.state == Seal::State::Locked) return lastLocked;
  taken = gen;
  readOnly = r.state == Seal::State::ReadOnly;
  locked = r.state == Seal::State::Locked;
  extras = "{}";
  auto fresh = [&] {
    if (!metLoaded) metLoaded = true, met = FirstMeeting::Now().newPlayer && !locked && !readOnly ? std::set<std::string>{} : std::set<std::string>{"*"};
    if (awayAtStart == -2) awayAtStart = locked ? -3 : -1;
    if (sessionsAtStart == -2) sessionsAtStart = readOnly || locked ? -1 : 0;
    if (!again) start = sent = m;
    return m;
  };
  if (r.text.empty()) {
    if (readOnly) return WARN("Memory: state.json unreadable: defaults used, read-only"), fresh();
    if (locked) {
      m.sessions = 10, blind = true;
      return WARN("Memory: sealed, key unavailable"), fresh();
    }
    m.firstMet = (int64_t)std::time(nullptr);
    if (firstMetAtStart == 0) firstMetAtStart = m.firstMet;
    return ((void)0), fresh();
  }
  bool newer = false, hasMet = false;
  std::set<std::string> metRead;
  if (!Parse(r.text, m, newer, &extras, &metRead, &hasMet)) {
    m = Memory{};
    if (readOnly || locked) return readOnly = true, WARN("Memory: state.json corrupt: defaults used, read-only"), fresh();
    SealedFiles::SetAside(Path());
    return WARN("Memory: state.json corrupt ({} bytes): moved aside, reset", r.text.size()), fresh();
  }
  if (newer) readOnly = true, WARN("Memory: state.json from a newer version: read-only");
  bool guessed = m.firstMet <= 0 || (m.lastSeen > 0 && m.firstMet > m.lastSeen);
  if (guessed) m.firstMet = m.lastSeen > 0 ? m.lastSeen : (int64_t)std::time(nullptr);
  if (firstMetAtStart == 0) firstMetAtStart = m.firstMet, firstMetGuessed = guessed;
  if (!metLoaded) {
    metLoaded = true;
    if (locked) met = {"*"};
    else if (!hasMet) met = {"*"};
    else if ((met = metRead).empty()) FirstMeeting::Now().newPlayer = true;
  }
  if (sessionsAtStart == -2) sessionsAtStart = m.sessions;
  if (lastHugAtStart == -2) lastHugAtStart = LastHug(r.text) ? 1 : 0;
  if (awayAtStart == -2) awayAtStart = m.lastSeen > 0 ? std::max<int64_t>(0, (int64_t)std::time(nullptr) - m.lastSeen) : -1;
  if (!again) start = sent = m;
  return m;
}

namespace {
std::string Serialize(Memory const& m, bool hug, std::string const& keep, std::set<std::string> const& metList) {
  rapidjson::Document x;
  x.Parse(keep.c_str());
  rapidjson::StringBuffer sb;
  rapidjson::Writer<rapidjson::StringBuffer> w(sb);
  w.StartObject();
  w.Key("version");
  w.Int(kVersion);
  w.Key("affection");
  w.Double(m.affection);
  w.Key("pats");
  w.Int(m.pats);
  w.Key("bestRally");
  w.Int(m.bestRally);
  w.Key("lastSeen");
  w.Int64(m.lastSeen);
  w.Key("sessions");
  w.Int(m.sessions);
  w.Key("firstMet");
  w.Int64(m.firstMet);
  w.Key("lastHug");
  w.Bool(hug);
  w.Key("met");
  w.StartArray();
  for (auto& one : metList) w.String(one.c_str());
  w.EndArray();
  w.Key("rivals");
  w.StartObject();
  for (auto& [name, t] : m.rivals) {
    w.Key(name.c_str());
    w.StartObject();
    w.Key("you");
    w.Int(t.you);
    w.Key("her");
    w.Int(t.her);
    w.Key("draws");
    w.Int(t.draws);
    w.EndObject();
  }
  w.EndObject();
  if (!x.HasParseError() && x.IsObject())
    for (auto it = x.MemberBegin(); it != x.MemberEnd(); ++it) w.Key(it->name.GetString(), it->name.GetStringLength()), it->value.Accept(w);
  w.EndObject();
  return std::string(sb.GetString(), sb.GetSize());
}
}

void Memory::AddChanges(Memory& m, Memory const& now, Memory const& begun) {
  if (!blind) m.affection = std::clamp(m.affection + (now.affection - begun.affection), 0.0f, 1.0f);
  m.pats += now.pats - begun.pats;
  m.bestRally = std::max(m.bestRally, now.bestRally);
  m.sessions += now.sessions - begun.sessions;
  m.lastSeen = std::max(m.lastSeen, now.lastSeen);
  if (m.firstMet <= 0) m.firstMet = now.firstMet;
  for (auto const& [name, t] : now.rivals) {
    auto b = begun.rivals.count(name) ? begun.rivals.at(name) : Rivalry::Tally{};
    auto& to = m.rivals[name];
    to.you += t.you - b.you, to.her += t.her - b.her, to.draws += t.draws - b.draws;
  }
}
std::string Memory::MergeOnto(std::string const& stored, Memory const& now, Memory const& begun, bool hug, std::set<std::string> const& hellos) {
  Memory m;
  bool newer = false, hasMet = false;
  std::string keep = "{}";
  std::set<std::string> list;
  if (stored.empty()) m = begun;
  else if (!Parse(stored, m, newer, &keep, &list, &hasMet) || newer) return stored;
  if (stored.empty() || !hasMet) list = {"*"};
  list.insert(hellos.begin(), hellos.end());
  AddChanges(m, now, begun);
  return Serialize(m, hug, keep, list);
}
Memory Memory::Retake(Memory const& current) {
  Memory m = Load();
  if (Seal::Loaded r; SealedFiles::Take(Path(), r) && r.state == Seal::State::Loaded) {
    Memory skip;
    bool newer = false, hasMet = false;
    std::set<std::string> list;
    if (Parse(r.text, skip, newer, nullptr, &list, &hasMet) && hasMet) met = list, met.insert(metNow.begin(), metNow.end());
  }
  AddChanges(m, current, sent);
  sent = start = m;
  blind = false, haveLast = false;
  return m;
}

void Memory::Save(bool wait) const {
  if (taken < 0 || readOnly || Stale()) return;
  bool hug = hugThisRun >= 0 ? hugThisRun == 1 : lastHugAtStart == 1;
  if (locked) {
    lastLocked = *this, haveLast = true;
    if (SealedFiles::Update(Path(), [now = *this, begun = start, hug, hellos = metNow](std::string const& stored) { return MergeOnto(stored, now, begun, hug, hellos); }))
      sent = *this;
  } else {
    SealedFiles::Write(Path(), Serialize(*this, hug, extras, metLoaded ? met : std::set<std::string>{"*"}));
  }
  if (wait) SealedFiles::Flush(400);
}
}
