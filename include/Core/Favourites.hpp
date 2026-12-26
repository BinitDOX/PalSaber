#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "Core/SongName.hpp"
#include "Core/Tempo.hpp"

namespace GlobalNamespace {
class BeatmapLevel;
}

namespace PalSaber::Favourites {
constexpr double kHalfLife = 21 * 86400.0;
constexpr double kMinScore = 2.0;
constexpr int kTop = 3, kKeep = 200;

inline double Weight(std::string const& who, std::string const& result, bool fullCombo, double played) {
  double w = who == "together" || who == "duel" ? 1.0 : who == "her" ? 0.6 : 0.35;
  if (result == "cleared") w += 0.2;
  if (fullCombo) w += 0.2;
  if (result == "quit" && played < 0.5) w *= 0.3;
  return w;
}

struct Entry {
  std::string id, name, artist;
  double score = 0, last = 0;
  int plays = 0;
  float bpm = 0;
};

class Book {
 public:
  std::vector<Entry> all;

  static double Fade(double score, double from, double now) { return now > from ? score * std::exp2(-(now - from) / kHalfLife) : score; }
  double Score(Entry const& e, double now) const { return Fade(e.score, e.last, now); }
  void Add(std::string const& id, std::string const& name, std::string const& artist, float bpm, double weight, double now) {
    if (id.empty()) return;
    auto it = std::find_if(all.begin(), all.end(), [&](Entry const& e) { return e.id == id; });
    if (it == all.end()) all.push_back(Entry{id, "", "", 0, now, 0, 0}), it = all.end() - 1;
    it->score = Score(*it, now) + weight, it->last = now, it->plays++;
    if (!name.empty()) it->name = SongName::Cut(name), it->artist = SongName::Cut(artist);
    if (Tempo::Known(bpm) > 0) it->bpm = bpm;
    if ((int)all.size() > kKeep) {
      auto low = std::min_element(all.begin(), all.end(), [&](Entry const& a, Entry const& b) { return Score(a, now) < Score(b, now); });
      all.erase(low);
    }
  }
  std::vector<int> Top(double now, int n = kTop, double min = kMinScore) const {
    std::vector<int> idx;
    for (int i = 0; i < (int)all.size(); i++)
      if (Score(all[i], now) >= min) idx.push_back(i);
    std::sort(idx.begin(), idx.end(), [&](int a, int b) { return Score(all[a], now) > Score(all[b], now); });
    if ((int)idx.size() > n) idx.resize(n);
    return idx;
  }
  int Rank(std::string const& id, double now) const {
    auto top = Top(now);
    for (int r = 0; r < (int)top.size(); r++)
      if (all[top[r]].id == id) return r;
    return -1;
  }

  std::string Save() const {
    std::string out = "# PalSaber favourite songs v1\n";
    auto clean = [](std::string s) {
      for (char& c : s)
        if (c == '\t' || c == '\n' || c == '\r') c = ' ';
      return s;
    };
    char num[96];
    for (auto const& e : all) {
      std::snprintf(num, sizeof num, "\t%.4f\t%.0f\t%d\t%.2f\t", e.score, e.last, e.plays, e.bpm);
      out += clean(e.id) + num + clean(e.name) + "\t" + clean(e.artist) + "\n";
    }
    return out;
  }
  bool Load(std::string const& text) {
    all.clear();
    size_t at = 0;
    while (at < text.size()) {
      size_t end = text.find('\n', at);
      if (end == std::string::npos) end = text.size();
      std::string line = text.substr(at, end - at);
      at = end + 1;
      if (!line.empty() && line.back() == '\r') line.pop_back();
      if (line.empty() || line[0] == '#') continue;
      std::vector<std::string> f;
      size_t p = 0;
      for (;;) {
        size_t t = line.find('\t', p);
        f.push_back(line.substr(p, t == std::string::npos ? std::string::npos : t - p));
        if (t == std::string::npos) break;
        p = t + 1;
      }
      if (f.size() < 5 || f[0].empty()) continue;
      Entry e;
      char* stop = nullptr;
      e.id = f[0];
      e.score = std::strtod(f[1].c_str(), &stop);
      if (stop == f[1].c_str() || !std::isfinite(e.score) || e.score < 0) continue;
      e.last = std::strtod(f[2].c_str(), nullptr), e.plays = std::atoi(f[3].c_str()), e.bpm = Tempo::Known((float)std::strtod(f[4].c_str(), nullptr));
      if (f.size() > 5) e.name = SongName::Cut(f[5]);
      if (f.size() > 6) e.artist = SongName::Cut(f[6]);
      if (std::none_of(all.begin(), all.end(), [&](Entry const& x) { return x.id == e.id; })) all.push_back(std::move(e));
    }
    return !all.empty();
  }
};

inline float SwayRate(float bpm) {
  if (!(Tempo::Known(bpm) > 0)) return 0.42f;
  float r = bpm / 60 / 2;
  return r * Tempo::Octave(r, 0.3f, 0.7f);
}

void Install();
void OnSelected(GlobalNamespace::BeatmapLevel* level);
void SongEnded(std::string const& levelId, std::string const& name, std::string const& artist, float bpm, std::string const& who,
               std::string const& result, bool fullCombo, double played);
bool TakePicked(int& rank, std::string& name);
bool HumPick(std::string& name, float& bpm);
int Count();
}
