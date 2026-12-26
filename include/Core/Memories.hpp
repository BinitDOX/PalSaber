#pragma once
#include <algorithm>
#include <cmath>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "Core/JournalFile.hpp"
#include "Utils/ReadFile.hpp"

#include "Core/FinallyBeat.hpp"

namespace PalSaber::Memories {
constexpr size_t kKeep = 40;

struct Fields {
  std::vector<std::pair<std::string, std::string>> kv;
  std::vector<bool> isString;
  std::string const* Get(std::string_view k) const {
    for (auto const& p : kv)
      if (p.first == k) return &p.second;
    return nullptr;
  }
  std::string Str(std::string_view k) const {
    auto p = Get(k);
    return p ? *p : std::string();
  }
  double Num(std::string_view k, double def = 0) const {
    auto p = Get(k);
    if (!p || p->empty()) return def;
    char* end = nullptr;
    double v = std::strtod(p->c_str(), &end);
    return end && *end == 0 && std::isfinite(v) ? v : def;
  }
  bool Bool(std::string_view k) const {
    auto p = Get(k);
    return p && *p == "true";
  }
};

struct Memory {
  double t = 0;
  int64_t session = 0;
  std::string text;
  std::string kind;
  Fields fields;
};

namespace detail {
inline void Utf8(std::string& out, uint32_t c) {
  if (c < 0x80) {
    out += (char)c;
  } else if (c < 0x800) {
    out += (char)(0xC0 | c >> 6), out += (char)(0x80 | (c & 63));
  } else if (c < 0x10000) {
    out += (char)(0xE0 | c >> 12), out += (char)(0x80 | (c >> 6 & 63)), out += (char)(0x80 | (c & 63));
  } else {
    out += (char)(0xF0 | c >> 18), out += (char)(0x80 | (c >> 12 & 63)), out += (char)(0x80 | (c >> 6 & 63)), out += (char)(0x80 | (c & 63));
  }
}
inline int Hex4(std::string_view s, size_t at) {
  if (at + 4 > s.size()) return -1;
  int v = 0;
  for (size_t i = at; i < at + 4; i++) {
    char c = s[i];
    int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
    if (d < 0) return -1;
    v = v * 16 + d;
  }
  return v;
}
inline bool String(std::string_view s, size_t& i, std::string& out) {
  out.clear();
  for (i++; i < s.size(); i++) {
    char c = s[i];
    if (c == '"') return i++, true;
    if (c != '\\') {
      out += c;
      continue;
    }
    if (++i >= s.size()) return false;
    switch (s[i]) {
      case 'n': out += '\n'; break;
      case 't': out += '\t'; break;
      case 'r': out += '\r'; break;
      case 'b': out += '\b'; break;
      case 'f': out += '\f'; break;
      case 'u': {
        int v = Hex4(s, i + 1);
        if (v < 0) return false;
        i += 4;
        uint32_t c32 = (uint32_t)v;
        if (v >= 0xD800 && v < 0xDC00 && i + 6 < s.size() && s[i + 1] == '\\' && s[i + 2] == 'u') {
          int lo = Hex4(s, i + 3);
          if (lo >= 0xDC00 && lo < 0xE000) c32 = 0x10000 + ((uint32_t)(v - 0xD800) << 10) + (uint32_t)(lo - 0xDC00), i += 6;
        }
        Utf8(out, c32);
        break;
      }
      default: out += s[i];
    }
  }
  return false;
}
inline void Skip(std::string_view s, size_t& i, std::string& raw) {
  raw.clear();
  int depth = 0;
  std::string tmp;
  while (i < s.size()) {
    char c = s[i];
    if (c == '"') {
      if (!String(s, i, tmp)) return;
      continue;
    }
    if (c == '[' || c == '{') depth++;
    if (c == ']' || c == '}') {
      if (depth == 0) return;
      depth--;
    }
    if (c == ',' && depth == 0) return;
    if (depth == 0 && c != ' ') raw += c;
    i++;
  }
}
}

inline Fields Parse(std::string_view s) {
  Fields f;
  size_t i = s.find('{');
  if (i == std::string_view::npos) return f;
  i++;
  std::string key, val;
  while (i < s.size()) {
    while (i < s.size() && (s[i] == ' ' || s[i] == ',')) i++;
    if (i >= s.size() || s[i] != '"') break;
    if (!detail::String(s, i, key)) break;
    while (i < s.size() && s[i] == ' ') i++;
    if (i >= s.size() || s[i] != ':') break;
    i++;
    while (i < s.size() && s[i] == ' ') i++;
    if (i >= s.size()) break;
    bool str = s[i] == '"';
    bool nested = s[i] == '[' || s[i] == '{';
    if (str) {
      if (!detail::String(s, i, val)) break;
    } else {
      detail::Skip(s, i, val);
    }
    if (!nested) f.kv.emplace_back(key, val), f.isString.push_back(str);
  }
  return f;
}

inline char const* Difficulty(int d) {
  static constexpr char const* k[] = {"Easy", "Normal", "Hard", "Expert", "Expert+"};
  return d >= 0 && d <= 4 ? k[d] : "";
}
inline std::string Fmt(char const* f, double v) {
  char b[32];
  std::snprintf(b, sizeof b, f, v);
  return b;
}
inline std::string Clock(double h) {
  int m = (int)std::lround(std::fmod(std::fmod(h, 24.0) + 24.0, 24.0) * 60) % (24 * 60);
  char b[8];
  std::snprintf(b, sizeof b, "%02d:%02d", m / 60, m % 60);
  return b;
}
inline std::string Away(double s) {
  double h = s / 3600;
  if (h < 36) return Fmt("%.0f h", std::max(1.0, std::round(h)));
  double d = h / 24;
  if (d < 14) return Fmt("%.0f days", std::round(d));
  return Fmt("%.0f weeks", std::round(d / 7));
}

struct Doing {
  char const* id;
  float least;
  char const* text;
};
inline constexpr Doing kDoings[] = {
    {"nap", 60, "companion napped on the sofa"},       {"rest-with-you", 30, "rested together on the sofa"},
    {"play-catch", 20, "played catch"},       {"rps", 10, "played rock-paper-scissors"},
    {"high-five", 2, "high-five"},           {"dance", 30, "companion danced for the player"},
    {"pom-poms", 10, "companion cheered with pom-poms"}, {"sing", 20, "companion sang"},
    {"photo-song", 3, "companion took a photo of the player"}, {"film-song", 5, "companion filmed the player"},
    {"move-chair", 5, "companion moved the chair"}, {"hand-saber", 3, "companion handed over a saber"},
    {"steal-saber", 3, "companion stole a saber"},
};

inline std::optional<Memory> FromRecord(std::string_view line) {
  size_t k = line.find("\"k\":\"");
  if (k == std::string_view::npos || k > 64) return std::nullopt;
  std::string_view kind = line.substr(k + 5);
  kind = kind.substr(0, kind.find('"'));
  static constexpr std::string_view kKinds[] = {"session_start", "song_end",     "greeting",       "photowall",  "photowall_swap",
                                                "oursong",       "hum",          "favourite_new",  "rhythm",     "teleport",
                                                "doing",         "note",         "key_new",        "finally_beat",
                                                "snack"};
  bool known = false;
  for (auto w : kKinds) known |= kind == w;
  if (!known) return std::nullopt;
  Memory m;
  m.fields = Parse(line), m.kind = std::string(kind);
  Fields const& f = m.fields;
  m.t = f.Num("t"), m.session = (int64_t)f.Num("s");
  std::string& out = m.text;
  if (kind == "session_start") {
    double away = f.Num("away_s", -1);
    if (away == -1) out = "first session";
    else if (away >= 3 * 3600) out = "player returned after " + Away(away);
    else return std::nullopt;
  } else if (kind == "song_end") {
    std::string name = f.Str("name"), who = f.Str("who"), result = f.Str("result");
    if (name.empty()) return std::nullopt;
    std::string diff = Difficulty((int)f.Num("diff", -1));
    std::string d = diff.empty() ? "" : " (" + diff + ")";
    bool fc = f.Bool("fc");
    double acc = f.Num("acc", -1);
    std::string how = result == "cleared" ? (fc ? "full combo" : acc >= 0 ? Fmt("%.1f%%", acc) : "cleared") : result == "failed" ? "failed" : "stopped early";
    if (who == "together") out = "played " + name + " together" + d + ", " + how;
    else if (who == "duel") {
      double her = f.Num("her_acc", -1);
      bool herFailed = f.Bool("her_failed"), youFailed = result == "failed", youQuit = result != "cleared" && !youFailed;
      out = "duel on " + name + d + ": player " + (youFailed ? std::string("failed") : acc >= 0 ? Fmt("%.1f%%", acc) : "?") + ", companion " +
            (herFailed ? std::string("failed") : her >= 0 ? Fmt("%.1f%%", her) : "?");
      if (youQuit || her < 0) {}
      else if (herFailed != youFailed) out += herFailed ? " (player won)" : " (companion won)";
      else if (!youFailed && acc >= 0 && her >= 0) out += acc > her ? " (player won)" : acc < her ? " (companion won)" : " (tie)";
    } else if (who == "her") out = "companion played " + name + d + " for the player, " + how;
    else out = "player played " + name + d + ", " + how;
  } else if (kind == "greeting") {
    std::string g = f.Str("kind");
    if (f.Str("done") == "dropped" || g.empty() || g == "none") return std::nullopt;
    bool hug = f.Bool("hug"), morning = f.Bool("morning");
    if (g == "firsthello") out = "companion greeting: first hello";
    else if (g == "emotional") out = "companion greeting: emotional";
    else if (g == "runover") out = "companion greeting: ran over";
    else if (g == "comeover") out = "companion greeting: came over";
    else if (g == "wave") out = "companion greeting: wave";
    else out = "companion greeting: nod";
    if (hug) out += ", with a hug";
    if (morning) out += " (morning)";
  } else if (kind == "photowall") {
    out = "companion showed a photo on the wall";
  } else if (kind == "photowall_swap") {
    out = "new photo on the wall";
  } else if (kind == "oursong") {
    std::string n = f.Str("name");
    out = n.empty() ? "companion recognised a shared song" : "companion recognised a shared song, " + n;
  } else if (kind == "hum") {
    std::string n = f.Str("name");
    out = n.empty() ? "companion hummed a favourite" : "companion hummed " + n;
  } else if (kind == "favourite_new") {
    std::string n = f.Str("name");
    if (n.empty()) return std::nullopt;
    out = n + " became a companion favourite" + (f.Get("rank") ? Fmt(" (#%.0f)", f.Num("rank")) : "");
  } else if (kind == "rhythm") {
    double bed = f.Num("bedtime_h", -1);
    if (bed <= 0) return std::nullopt;
    out = "player's daily rhythm: usual stop around " + Clock(bed) + Fmt(" (%.0f days)", f.Num("days"));
  } else if (kind == "teleport") {
    if (f.Str("to") != "sofa") return std::nullopt;
    out = "player sat with the companion on the sofa";
  } else if (kind == "doing") {
    std::string what = f.Str("what");
    double secs = f.Num("for_s");
    for (auto const& d : kDoings)
      if (what == d.id && secs >= d.least) {
        out = d.text;
        if (secs >= 120) out += Fmt(" (%.0f min)", std::round(secs / 60));
      }
    if (out.empty()) return std::nullopt;
  } else if (kind == "note") {
    std::string t = f.Str("text");
    if (t.empty()) return std::nullopt;
    out = "note: " + t;
  } else if (kind == "key_new") {
    out = "memory restarted (earlier records archived)";
  } else if (kind == "snack") {
    std::string what = f.Str("what"), how = f.Str("outcome");
    if (what.empty()) return std::nullopt;
    std::string hers = what == "chips" ? "one of the companion's chips" : "companion's " + what;
    if (how == "you ate it") out = "player ate " + hers;
    else if (how == "you threw it" || how == "you dropped it") out = "player threw away " + hers + " (companion displeased)";
    else if (how == "she ate it") out = "companion offered " + what + ", player declined";
    else out = "companion snack: " + std::string(what == "chips" ? "chips" : "a " + what);
  } else if (kind == "finally_beat") {
    std::string n = f.Str("name"), diff = Difficulty((int)f.Num("diff", -1));
    if (n.empty()) return std::nullopt;
    out = "player first cleared " + n + (diff.empty() ? "" : " (" + diff + ")") + ", after " + FinallyBeat::Tries((int)f.Num("fails")) + " tries";
  }
  if (out.empty() || m.t <= 0) return std::nullopt;
  return m;
}

inline std::string When(std::tm const& t, std::tm const& now, double agoSeconds) {
  char hm[8];
  std::snprintf(hm, sizeof hm, "%02d:%02d", t.tm_hour, t.tm_min);
  auto dayNo = [](std::tm const& x) {
    int y = x.tm_year + 1900, m = x.tm_mon + 1, d = x.tm_mday;
    y -= m <= 2;
    int era = (y >= 0 ? y : y - 399) / 400, yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return (long)era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy;
  };
  long days = dayNo(now) - dayNo(t);
  if (agoSeconds < -60) return hm;
  if (days <= 0) return hm;
  if (days == 1) return std::string("yesterday ") + hm;
  if (days < 7) {
    static constexpr char const* kDay[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    return std::string(kDay[(t.tm_wday % 7 + 7) % 7]) + " " + hm;
  }
  if (days < 14) return "last week";
  if (days < 60) return Fmt("%.0f weeks ago", std::floor(days / 7.0));
  return Fmt("%.0f months ago", std::floor(days / 30.0));
}

enum class Tone { Warm, Tease, Proud };
struct Remark {
  std::string key;
  std::string line;
  std::string voice;
  Tone tone = Tone::Warm;
  double t = 0;
};

inline std::string Spoken(std::tm const& t, std::tm const& now, double ago) {
  if (ago < 20 * 60 || ago > 3.2 * 86400) return {};
  std::string w = When(t, now, ago);
  bool today = w.size() == 5 && w[2] == ':';
  bool yesterday = w.rfind("yesterday", 0) == 0;
  if (today) {
    if (t.tm_hour < 5 && now.tm_hour >= 5) return "last night";
    if (t.tm_hour < 12 && now.tm_hour >= 12) return "this morning";
    return "earlier";
  }
  if (yesterday) return t.tm_hour >= 18 ? "last night" : "yesterday";
  return "the other day";
}

inline std::optional<Remark> RemarkFor(Memory const& m, std::string const& when) {
  if (when.empty()) return std::nullopt;
  Fields const& f = m.fields;
  Remark r;
  r.key = m.kind + "@" + std::to_string((long long)m.t), r.t = m.t;
  std::string name = f.Str("name");
  auto line = [&](Tone tone, std::string text) { r.tone = tone, r.line = std::move(text); };
  if (m.kind == "song_end") {
    std::string who = f.Str("who"), result = f.Str("result");
    bool fc = f.Bool("fc");
    double acc = f.Num("acc", -1), her = f.Num("her_acc", -1);
    if (name.empty()) return std::nullopt;
    if (who == "together") {
      if (result == "cleared" && fc) line(Tone::Proud, "hehe, we got a full combo on " + name + " " + when + "!");
      else if (result == "cleared") line(Tone::Warm, "hm~ we played " + name + " together " + when + "~ that was fun");
      else return std::nullopt;
    } else if (who == "duel") {
      if (acc < 0 || her < 0 || result != "cleared") return std::nullopt;
      if (f.Bool("her_failed")) line(Tone::Tease, "i ran out of energy in our duel " + when + "... hmph. rematch?");
      else if (acc > her) line(Tone::Tease, "you beat me in our duel " + when + "... hmph. rematch?");
      else if (her > acc) line(Tone::Tease, "hehe, i won our duel " + when + "~ want a rematch?");
      else line(Tone::Tease, "our duel " + when + " was a tie! hehe, again?");
    } else if (who == "her") {
      if (result != "cleared") return std::nullopt;
      line(Tone::Warm, "hm~ did you like it when i played " + name + " for you " + when + "?");
    } else {
      if (result != "cleared") return std::nullopt;
      if (fc) line(Tone::Proud, "ooh, you full-combo'd " + name + " " + when + "! so cool~");
      else if (acc >= 90) line(Tone::Proud, "ooh, you were so good at " + name + " " + when + "~");
      else return std::nullopt;
    }
  } else if (m.kind == "finally_beat") {
    if (name.empty()) return std::nullopt;
    line(Tone::Proud, "ooh, you finally beat " + name + " " + when + " after " + FinallyBeat::Tries((int)f.Num("fails")) + " tries! i knew you could~");
  } else if (m.kind == "session_start") {
    if (f.Num("away_s", -1) < 2 * 86400) return std::nullopt;
    line(Tone::Warm, "hm~ i'm really glad you came back " + when + "~");
  } else if (m.kind == "greeting") {
    if (!f.Bool("hug")) return std::nullopt;
    line(Tone::Warm, "hm~ that hug " + when + " was nice~");
  } else if (m.kind == "photowall_swap") {
    line(Tone::Warm, "hm~ did you see the new photo on the wall?");
  } else if (m.kind == "favourite_new") {
    if (name.empty()) return std::nullopt;
    line(Tone::Warm, "hm~ " + name + " is one of my favourites now~");
  } else if (m.kind == "snack") {
    std::string what = f.Str("what"), how = f.Str("outcome");
    if (what.empty()) return std::nullopt;
    bool chips = what == "chips";
    if (how == "you ate it") line(Tone::Tease, chips ? "you ate my chip " + when + "... hehe, you owe me one~" : "you ate my whole " + what + " " + when + "! hehe, was it good?");
    else if (how == "you threw it" || how == "you dropped it")
      line(Tone::Tease, "you threw my " + std::string(chips ? "chip" : what) + " away " + when + "... hmph! i'm still a little mad~");
    else return std::nullopt;
  } else if (m.kind == "doing") {
    std::string what = f.Str("what");
    double secs = f.Num("for_s");
    if (what == "nap" && secs >= 60) line(Tone::Warm, "hm~ my nap " + when + " was so nice~");
    else if (what == "rest-with-you" && secs >= 30) line(Tone::Warm, "hm~ resting with you on the sofa " + when + " was nice~");
    else if (what == "play-catch" && secs >= 20) line(Tone::Tease, "hehe, catch " + when + " was fun! i'll catch more next time");
    else if (what == "rps" && secs >= 10) line(Tone::Tease, "hehe, i'll beat you at rock-paper-scissors next time!");
    else if (what == "dance" && secs >= 30) line(Tone::Warm, "hm~ did you like my dance " + when + "?");
    else if (what == "pom-poms" && secs >= 10) line(Tone::Warm, "hehe, did you hear me cheering for you " + when + "?");
    else if (what == "photo-song" && secs >= 3) line(Tone::Tease, "hehe, i took a photo of you playing " + when + "~");
    else if (what == "steal-saber" && secs >= 3) line(Tone::Tease, "hehe, remember when i stole your saber " + when + "?");
    else return std::nullopt;
  } else {
    return std::nullopt;
  }
  r.voice = r.line;
  if (!name.empty())
    for (size_t p; (p = r.voice.find(name)) != std::string::npos;) r.voice.erase(p, name.size());
  return r;
}

inline std::vector<Remark> Remarks(std::deque<Memory> const& items, double now, std::vector<std::string> const& said,
                                   std::function<std::tm(double)> const& local, int64_t current = 0) {
  std::vector<Remark> out;
  auto saidBefore = [&](std::string const& k) { return std::find(said.begin(), said.end(), k) != said.end(); };
  std::tm nowTm = local(now);
  double late = 0, bedtime = 0;
  std::vector<double> finally;
  for (auto const& m : items)
    if (m.kind == "finally_beat") finally.push_back(m.t);
  for (auto const& m : items) {
    double ago = now - m.t;
    if (m.kind == "song_end" && std::any_of(finally.begin(), finally.end(), [&](double t) { return std::abs(t - m.t) < 10; })) continue;
    std::tm t = local(m.t);
    if (m.kind == "rhythm") bedtime = m.fields.Num("bedtime_h", 0);
    bool tonight = t.tm_year == nowTm.tm_year && t.tm_yday == nowTm.tm_yday;
    if (ago > 0 && tonight && m.session != current && ((t.tm_hour == 0 && t.tm_min >= 30) || (t.tm_hour >= 1 && t.tm_hour < 5))) late = std::max(late, m.t);
    auto r = RemarkFor(m, Spoken(t, nowTm, ago));
    if (r && !saidBefore(r->key)) out.push_back(std::move(*r));
  }
  if (late > 0 && bedtime < 24.5 && nowTm.tm_hour >= 6 && nowTm.tm_hour < 15 && now - late > 3600) {
    std::tm lt = local(late);
    Remark r;
    char day[16];
    std::snprintf(day, sizeof day, "%04d-%02d-%02d", lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday);
    r.key = std::string("late@") + day, r.t = late, r.tone = Tone::Tease;
    r.line = r.voice = "you stayed up so late last night... hehe, sleepy?";
    if (!saidBefore(r.key)) out.push_back(std::move(r));
  }
  return out;
}

inline std::string RemarkKey(std::string_view line) {
  size_t k = line.find("\"k\":\"remark\"");
  if (k == std::string_view::npos || k > 64) return {};
  return Parse(line).Str("key");
}

struct Ring {
  std::deque<Memory> items;
  uint64_t version = 0;
  void Add(Memory m) {
    items.push_back(std::move(m));
    while (items.size() > kKeep) items.pop_front();
    version++;
  }
  void Merge(std::vector<Memory> past) {
    for (auto& m : items) past.push_back(std::move(m));
    std::stable_sort(past.begin(), past.end(), [](Memory const& a, Memory const& b) { return a.t < b.t; });
    size_t from = past.size() > kKeep ? past.size() - kKeep : 0;
    items.assign(std::make_move_iterator(past.begin() + (long)from), std::make_move_iterator(past.end()));
    version++;
  }
};

inline std::vector<Memory> ReadPast(std::string const& dir, int64_t skip, std::function<std::string(std::string_view)> const& unseal, int files = 2,
                                    std::vector<std::string>* said = nullptr) {
  std::vector<int> nums;
  std::error_code e;
  for (std::filesystem::directory_iterator it(dir, e), end; !e && it != end; it.increment(e)) {
    std::string n = it->path().filename().string();
    int id = 0;
    char tail[8] = {};
    if (std::sscanf(n.c_str(), "journal_%d.jsonl%7s", &id, tail) == 1 && id > 0 && n.size() == 19) nums.push_back(id);
  }
  std::sort(nums.begin(), nums.end());
  std::vector<Memory> out;
  for (size_t i = nums.size() > (size_t)files ? nums.size() - files : 0; i < nums.size(); i++) {
    char name[40];
    std::snprintf(name, sizeof name, "journal_%05d.jsonl", nums[i]);
    std::vector<std::string> lines;
    Read r = JournalFile::Writer::ReadLinesWhole(dir + name, lines, true);
    if (r == Read::Missing) continue;
    if (r != Read::Ok) return said ? said->clear() : void(), std::vector<Memory>{};
    for (auto& line : lines) {
      std::string plain = unseal ? unseal(line) : line;
      if (said) {
        if (auto k = RemarkKey(plain); !k.empty()) said->push_back(std::move(k));
      }
      if (auto m = FromRecord(plain); m && m->session != skip) {
        out.push_back(std::move(*m));
        if (out.size() > 4 * kKeep) out.erase(out.begin(), out.begin() + (long)kKeep);
      }
    }
  }
  return out;
}

void Install(std::string dir, int64_t session, std::function<std::string(std::string_view)> unseal);
void Add(std::string_view record);
std::vector<std::string> Recent(size_t n);
void Show(bool on);
bool Shown();
std::string Hud();
std::vector<Remark> RemarksNow();
void Said(Remark const& r);
}
