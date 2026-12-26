#pragma once
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "Core/JournalFile.hpp"

namespace PalSaber::Journal {
struct F {
  enum class T : uint8_t { Int, Num, Str, Bool };
  char const* key;
  T t;
  int64_t i = 0;
  double d = 0;
  std::string_view s;
  F(char const* k, int v) : key(k), t(T::Int), i(v) {}
  F(char const* k, long v) : key(k), t(T::Int), i(v) {}
  F(char const* k, long long v) : key(k), t(T::Int), i(v) {}
  F(char const* k, unsigned v) : key(k), t(T::Int), i(v) {}
  F(char const* k, double v) : key(k), t(T::Num), d(v) {}
  F(char const* k, float v) : key(k), t(T::Num), d(v) {}
  F(char const* k, bool v) : key(k), t(T::Bool), i(v) {}
  F(char const* k, std::string_view v) : key(k), t(T::Str), s(v) {}
  F(char const* k, char const* v) : key(k), t(T::Str), s(v ? v : "") {}
  F(char const* k, std::string const& v) : key(k), t(T::Str), s(v) {}
};

struct MoodValues {
  float v[6] = {0, 0, 0, 0, 0, 0};
};
constexpr char const* kMoodKeys[6] = {"val", "aro", "nrg", "bore", "aff", "mis"};

class Session {
 public:
  static constexpr double kQuiet = 20;
  static constexpr double kSnapshotEvery = 300;
  static constexpr float kBigChange = 0.18f;
  static constexpr int kSongList = 60;

  void Start(int64_t id, double t) { session = id, started = last = t; }
  int64_t Id() const { return session; }

  std::string const& Line(double t, std::string_view kind, std::initializer_list<F> fields) {
    Begin(t, kind);
    for (auto& f : fields) Field(f);
    out += '}';
    Tally(kind);
    return out;
  }
  std::string const& Feel(double t, int index, char const* name, float scale, float const moved[6], MoodValues const& after) {
    out.clear();
    if (index < 0 || index >= kMaxFeels) return out;
    feelNames[index] = name;
    Tally(name);
    mood = after, haveMood = true;
    float total = 0;
    for (int k = 0; k < 6; k++) total += std::fabs(moved[k]);
    bool big = total >= kBigChange;
    if (!big && t - lastFeel[index] < kQuiet) {
      quiet[index]++;
      return out;
    }
    lastFeel[index] = t;
    Begin(t, "feel");
    Field(F("what", name));
    if (std::fabs(scale - 1) > 0.001f) Field(F("x", (double)scale));
    if (quiet[index] > 0) Field(F("also", quiet[index])), quiet[index] = 0;
    out += ",\"d\":{";
    bool first = true;
    for (int k = 0; k < 6; k++) {
      if (std::fabs(moved[k]) < 0.0005f) continue;
      if (!first) out += ',';
      first = false;
      JournalFile::Quote(out, kMoodKeys[k]);
      out += ':';
      JournalFile::Number(out, moved[k]);
    }
    out += '}';
    if (big) out += ",\"big\":true";
    out += '}';
    if (big) bigChanges++;
    return out;
  }
  bool SnapshotDue(double t) const { return haveMood && t - lastSnapshot >= kSnapshotEvery; }
  std::string const& Mood(double t, std::string_view why, MoodValues const& m) {
    mood = m, haveMood = true, lastSnapshot = t;
    if (!haveStartMood) startMood = m, haveStartMood = true;
    Begin(t, "mood");
    Field(F("why", why));
    for (int k = 0; k < 6; k++) {
      out += ',';
      JournalFile::Quote(out, kMoodKeys[k]);
      out += ':';
      JournalFile::Number(out, m.v[k]);
    }
    bool any = false;
    for (int i = 0; i < kMaxFeels; i++)
      if (quiet[i] > 0) any = true;
    if (any) {
      out += ",\"quiet\":{";
      bool first = true;
      for (int i = 0; i < kMaxFeels; i++) {
        if (quiet[i] <= 0) continue;
        if (!first) out += ',';
        first = false;
        JournalFile::Quote(out, feelNames[i] ? feelNames[i] : "?");
        out += ':';
        out += std::to_string(quiet[i]);
        quiet[i] = 0;
      }
      out += '}';
    }
    out += '}';
    return out;
  }
  void NameFeel(int index, char const* name) {
    if (index >= 0 && index < kMaxFeels) feelNames[index] = name;
  }

  void Set(std::string const& key, std::string value) { notes[key] = std::move(value); }
  void SetNumber(std::string const& key, double v) {
    std::string s;
    JournalFile::Number(s, v);
    numbers[key] = s;
  }
  struct SongLine {
    std::string name, who, result;
    int difficulty = 0;
    double accuracy = -1;
  };
  void Song(SongLine s) {
    songs++;
    if (songList.size() < (size_t)kSongList) songList.push_back(std::move(s));
  }
  int Count(std::string_view what) const {
    auto it = counts.find(std::string(what));
    return it == counts.end() ? 0 : it->second;
  }
  std::string Summary(bool open) const {
    std::string s = "{\"session\":";
    s += std::to_string(session);
    s += ",\"start\":";
    JournalFile::Number(s, started, 0);
    s += ",\"last\":";
    JournalFile::Number(s, last, 0);
    s += ",\"minutes\":";
    JournalFile::Number(s, (last - started) / 60, 1);
    s += open ? ",\"open\":true" : ",\"open\":false";
    for (auto& [k, v] : notes) {
      s += ',';
      JournalFile::Quote(s, k);
      s += ':';
      JournalFile::Quote(s, v);
    }
    for (auto& [k, v] : numbers) {
      s += ',';
      JournalFile::Quote(s, k);
      s += ':';
      s += v;
    }
    s += ",\"songs\":" + std::to_string(songs) + ",\"songList\":[";
    for (size_t i = 0; i < songList.size(); i++) {
      auto& g = songList[i];
      if (i) s += ',';
      s += "{\"name\":";
      JournalFile::Quote(s, g.name);
      s += ",\"diff\":" + std::to_string(g.difficulty) + ",\"who\":";
      JournalFile::Quote(s, g.who);
      s += ",\"result\":";
      JournalFile::Quote(s, g.result);
      if (g.accuracy >= 0) s += ",\"acc\":", JournalFile::Number(s, g.accuracy, 2);
      s += '}';
    }
    s += "],\"bigMoodChanges\":" + std::to_string(bigChanges) + ",\"counts\":{";
    bool first = true;
    for (auto& [k, v] : counts) {
      if (!first) s += ',';
      first = false;
      JournalFile::Quote(s, k);
      s += ':' + std::to_string(v);
    }
    s += '}';
    auto moodObj = [&](char const* key, MoodValues const& m) {
      s += ",\"";
      s += key;
      s += "\":{";
      for (int k = 0; k < 6; k++) {
        if (k) s += ',';
        JournalFile::Quote(s, kMoodKeys[k]);
        s += ':';
        JournalFile::Number(s, m.v[k]);
      }
      s += '}';
    };
    if (haveStartMood) moodObj("moodStart", startMood);
    if (haveMood) moodObj("moodEnd", mood);
    s += '}';
    return s;
  }
  double Last() const { return last; }

 private:
  static constexpr int kMaxFeels = 128;
  void Begin(double t, std::string_view kind) {
    last = t;
    out.clear();
    out += "{\"t\":";
    JournalFile::Number(out, t, 3);
    out += ",\"s\":";
    out += std::to_string(session);
    out += ",\"k\":";
    JournalFile::Quote(out, kind);
  }
  void Field(F const& f) {
    out += ',';
    JournalFile::Quote(out, f.key);
    out += ':';
    switch (f.t) {
      case F::T::Int: out += std::to_string(f.i); break;
      case F::T::Num: JournalFile::Number(out, f.d); break;
      case F::T::Bool: out += f.i ? "true" : "false"; break;
      case F::T::Str: JournalFile::Quote(out, f.s); break;
    }
  }
  void Tally(std::string_view what) { counts[std::string(what)]++; }

  int64_t session = 0;
  double started = 0, last = 0, lastSnapshot = -1e18;
  std::string out;
  std::map<std::string, int> counts;
  std::map<std::string, std::string> notes, numbers;
  std::vector<SongLine> songList;
  int songs = 0, bigChanges = 0;
  double lastFeel[kMaxFeels] = {};
  int quiet[kMaxFeels] = {};
  char const* feelNames[kMaxFeels] = {};
  MoodValues mood, startMood;
  bool haveMood = false, haveStartMood = false;

 public:
  Session() {
    for (auto& t : lastFeel) t = -1e18;
  }
};
}
