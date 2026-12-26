#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <map>
#include <string>
#include <tuple>

namespace PalSaber::HerScores {
struct Key {
  std::string character, level, characteristic;
  int difficulty = 0;
  bool operator<(Key const& o) const {
    return std::tie(character, level, characteristic, difficulty) < std::tie(o.character, o.level, o.characteristic, o.difficulty);
  }
};
struct Run {
  int score = 0, most = 0;
  int misses = 0;
  bool fullCombo = false, passed = false;
  int64_t when = 0;
};
struct Entry {
  Run best;
  int plays = 0, passes = 0;
  float Percent() const { return best.most > 0 ? 100.0f * (float)best.score / (float)best.most : 0.0f; }
};
using Book = std::map<Key, Entry>;

inline bool Add(Book& book, Key const& k, Run const& r) {
  if (!r.passed || r.most <= 0) {
    if (auto it = book.find(k); it != book.end()) it->second.plays++;
    return false;
  }
  Entry& e = book[k];
  e.plays++;
  e.passes++;
  if (e.passes > 1 && r.score <= e.best.score) return false;
  e.best = r;
  return true;
}
inline std::string Percent(float p) {
  if (p < 100) p = std::min(p, 99.9f);
  char out[16];
  snprintf(out, sizeof out, "%.1f%%", p);
  return out;
}
inline std::string Line(float yours, Entry const& hers, std::string const& name) {
  auto side = [](std::string const& who, std::string const& what, bool best) {
    return std::string(best ? "<color=#FFD966>" : "<color=#FFFFFF>") + who + " " + what + "</color>";
  };
  float her = hers.Percent();
  if (hers.passes == 0) return "<color=#AAAAAA>" + name + " hasn't got through it yet (" + std::to_string(hers.plays) + (hers.plays == 1 ? " try)" : " tries)") + "</color>";
  return side("You", yours > 0 ? Percent(yours) : "-", yours > her) + "  /  " + side(name, Percent(her) + (hers.best.fullCombo ? " FC" : ""), her >= yours);
}
}
