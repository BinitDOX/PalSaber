#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "Core/Memories.hpp"

namespace PalSaber::Milestones {
enum class Kind { Days, Songs, FullCombos };
inline constexpr int kDays[] = {7, 30, 100};
inline constexpr int kSongs[] = {10, 50, 100, 250, 500, 1000};
inline constexpr int kFullCombos[] = {1, 10, 25, 50, 100};
constexpr bool kDiaryCounts = true;

struct Past {
  int64_t session = 0;
  double start = 0;
  int together = -1, fc = -1;
  std::vector<std::string> done;
};

struct FromFiles {
  int together = 0, fc = 0;
};
inline std::optional<Past> FromIndexLine(std::string const& line, std::map<int64_t, FromFiles> const& files) {
  auto f = Memories::Parse(line);
  if (!f.Get("session")) return std::nullopt;
  Past p;
  p.session = (int64_t)f.Num("session"), p.start = f.Num("start");
  if (p.start <= 0) return std::nullopt;
  if (f.Get("songs_together") && f.Get("fc_together")) {
    p.together = (int)f.Num("songs_together"), p.fc = (int)f.Num("fc_together");
  } else if (auto it = files.find(p.session); it != files.end()) {
    p.together = it->second.together, p.fc = it->second.fc;
  } else {
    int songs = (int)f.Num("songs", 0), listed = 0, together = 0;
    for (char const* w : {"\"who\":\"together\"", "\"who\":\"duel\"", "\"who\":\"you\"", "\"who\":\"her\""}) {
      for (size_t at = 0; (at = line.find(w, at)) != std::string::npos; at++) {
        listed++;
        together += std::string(w).find("together") != std::string::npos || std::string(w).find("duel") != std::string::npos;
      }
    }
    if (listed >= songs) p.together = together;
    if (together == 0 && listed >= songs) p.fc = 0;
  }
  std::string d = f.Str("milestones");
  for (size_t a = 0; a < d.size();) {
    size_t b = d.find(',', a);
    if (b == std::string::npos) b = d.size();
    if (b > a) p.done.push_back(d.substr(a, b - a));
    a = b + 1;
  }
  return p;
}

struct History {
  double first = 0;
  int sessions = 0;
  int together = 0, fc = 0;
  bool togetherKnown = true, fcKnown = true;
  std::set<std::string> done;
};
inline History Sum(std::vector<Past> const& past) {
  History h;
  std::set<int64_t> seen;
  for (auto const& p : past) {
    if (!seen.insert(p.session).second) continue;
    h.sessions++;
    if (h.first <= 0 || p.start < h.first) h.first = p.start;
    if (p.together < 0) h.togetherKnown = false;
    else h.together += p.together;
    if (p.fc < 0) h.fcKnown = false;
    else h.fc += p.fc;
    for (auto const& d : p.done) h.done.insert(d);
  }
  return h;
}

struct Milestone {
  Kind kind = Kind::Days;
  int n = 0;
  std::string key;
  std::string line;
  std::string card;
  bool big = false;
};

inline std::string Ordinal(int n) {
  int t = n % 100, u = n % 10;
  char const* s = (t >= 11 && t <= 13) ? "th" : u == 1 ? "st" : u == 2 ? "nd" : u == 3 ? "rd" : "th";
  return std::to_string(n) + s;
}
inline Milestone Make(Kind k, int n, int actual, bool justNow = false, bool diary = false) {
  Milestone m;
  m.kind = k, m.n = n;
  if (diary && k != Kind::Days) {
    constexpr char const* kSince = " since i started counting";
    bool songs = k == Kind::Songs;
    m.key = std::string("diary-") + (songs ? "songs:" : "fc:") + std::to_string(n);
    if (!songs && n == 1)
      m.line = std::string("ooh! we got our first full combo together") + kSince + "~";
    else
      m.line = std::string(songs ? "ooh! we've played " : "ooh! we've got ") + (actual > n ? "over " : "") + std::to_string(n) + (songs ? " songs" : " full combos") +
               " together" + kSince + "~";
    m.card = songs ? std::to_string(n) + " songs \xE2\x99\xAA" : n == 1 ? std::string("first full combo \xE2\x98\x85") : std::to_string(n) + " full combos \xE2\x98\x85";
    m.big = songs && n >= 100;
    return m;
  }
  if (k == Kind::Days) {
    m.key = "days:" + std::to_string(n);
    bool over = actual > n + 2;
    std::string span = n == 7 ? "a week" : n == 30 ? "a month" : n == 100 ? "100 days" : n == 365 ? "a year" : std::to_string(n / 365) + " years";
    m.line = n == 100 && !over ? "ooh! 100 days together~ hehe" : "ooh! it's been " + std::string(over ? "over " : "") + span + " since we met~";
    m.card = (n == 7 ? std::string("1 week") : n == 30 ? std::string("1 month") : n == 100 ? std::string("100 days") : n == 365 ? std::string("1 year") : std::to_string(n / 365) + " years") +
             " \xE2\x99\xA1";
    m.big = n >= 30;
  } else if (k == Kind::Songs) {
    m.key = "songs:" + std::to_string(n);
    m.line = justNow && actual == n ? "ooh! that was our " + Ordinal(n) + " song together!"
                                    : "ooh! we've played " + std::string(actual > n ? "over " : "") + std::to_string(n) + " songs together~";
    m.card = std::to_string(n) + " songs \xE2\x99\xAA";
    m.big = n >= 100;
  } else {
    m.key = "fc:" + std::to_string(n);
    if (justNow && actual == n) m.line = n == 1 ? "ooh! our first full combo together!" : "ooh! that's our " + Ordinal(n) + " full combo together!";
    else if (n == 1) m.line = "ooh! we got our first full combo together~";
    else m.line = "ooh! we've got " + std::string(actual > n ? "over " : "") + std::to_string(n) + " full combos together~";
    m.card = n == 1 ? std::string("first full combo \xE2\x98\x85") : std::to_string(n) + " full combos \xE2\x98\x85";
    m.big = false;
  }
  return m;
}

inline std::vector<Milestone> Reached(History const& h, int days, int together, int fc, int justSongs = -1, int justFc = -1) {
  std::vector<Milestone> out;
  if (h.sessions <= 0) return out;
  auto add = [&](Kind k, int n, int actual, bool diary = false) {
    int before = k == Kind::Songs ? justSongs : k == Kind::FullCombos ? justFc : -1;
    auto m = Make(k, n, actual, before >= 0 && before < n, diary);
    std::string other = m.key.rfind("diary-", 0) == 0 ? m.key.substr(6) : "diary-" + m.key;
    if (!h.done.count(m.key) && (k == Kind::Days || !h.done.count(other))) out.push_back(std::move(m));
  };
  if (h.first > 0 && days > 0) {
    for (int n : kDays)
      if (days >= n) add(Kind::Days, n, days);
    for (int y = 1; y <= 50 && days >= 365 * y; y++) add(Kind::Days, 365 * y, days);
  }
  if (h.togetherKnown || kDiaryCounts)
    for (int n : kSongs)
      if (together >= n) add(Kind::Songs, n, together, !h.togetherKnown);
  if (h.fcKnown || kDiaryCounts)
    for (int n : kFullCombos)
      if (fc >= n) add(Kind::FullCombos, n, fc, !h.fcKnown);
  auto rank = [](Milestone const& m) {
    double w = m.kind == Kind::Days ? m.n / 7.0 : m.kind == Kind::Songs ? m.n / 10.0 : m.n / 1.0;
    return (m.big ? 1000.0 : 0.0) + w;
  };
  std::stable_sort(out.begin(), out.end(), [&](Milestone const& a, Milestone const& b) { return rank(a) > rank(b); });
  return out;
}

inline long DayNumber(int y, int m, int d) {
  y -= m <= 2;
  int era = (y >= 0 ? y : y - 399) / 400, yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  return (long)era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy;
}

void Install(std::string dir, std::function<std::string(std::string_view)> unseal);
void SongEnded(std::string const& who, bool fc);
bool Ready();
std::optional<Milestone> Due();
void Celebrated(Milestone const& m);
bool CardNow(std::string& text);
}
