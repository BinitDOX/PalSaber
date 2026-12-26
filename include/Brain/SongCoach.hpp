#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>
#include <string>
#include <vector>

namespace PalSaber::SongCoach {

struct Map {
  std::string id, name, mapper, ch;
  int diff = 0;
  float nps = 0, bpm = 0;
  int plays = 0;
  bool cleared = false;
  int rank = -1;
  bool fc = false;
};

inline constexpr int kMinWell = 4;
inline constexpr int kStruggled = 3;
inline constexpr float kStepLo = 1.08f;
inline constexpr float kStepHi = 1.35f;
inline constexpr float kMinStep = 0.35f;

inline bool Well(Map const& m) { return m.cleared && (m.rank >= 4 || m.fc) && m.nps > 0; }

inline float Comfort(std::vector<Map> const& maps, int* count = nullptr) {
  std::vector<float> v;
  for (auto const& m : maps)
    if (Well(m)) v.push_back(m.nps);
  if (count) *count = (int)v.size();
  if ((int)v.size() < kMinWell) return 0;
  std::sort(v.begin(), v.end());
  return v[(size_t)std::floor(0.75f * (float)(v.size() - 1))];
}

struct Suggestion {
  int index = -1;
  float comfort = 0;
  int well = 0;
  bool stepUp = false;
  int fromDiff = -1;
  std::string why;
};

template <typename F>
Suggestion Choose(std::vector<Map> const& maps, float r, std::set<std::string> const& skip, F&& allowed) {
  Suggestion s;
  s.comfort = Comfort(maps, &s.well);
  if (s.comfort <= 0) return s.why = "not enough clears yet (" + std::to_string(s.well) + " cleared well)", s;
  float lo = std::max(s.comfort * kStepLo, s.comfort + kMinStep * 0.5f), hi = std::max(s.comfort * kStepHi, s.comfort + kMinStep);
  std::set<std::string> mappers;
  std::vector<float> bpms;
  for (auto const& m : maps)
    if (Well(m)) {
      if (!m.mapper.empty()) mappers.insert(m.mapper);
      if (m.bpm > 0) bpms.push_back(m.bpm);
    }
  std::sort(bpms.begin(), bpms.end());
  float bpm = bpms.empty() ? 0 : bpms[bpms.size() / 2];
  struct Scored {
    int i;
    float score;
    int fromDiff;
  };
  std::vector<Scored> ok;
  for (int i = 0; i < (int)maps.size(); i++) {
    auto const& m = maps[i];
    if (m.nps < lo || m.nps > hi || Well(m)) continue;
    if (m.plays >= kStruggled && !m.cleared) continue;
    if (skip.count(m.id + "|" + m.ch + "|" + std::to_string(m.diff))) continue;
    float score = 1;
    int from = -1;
    for (auto const& o : maps)
      if (o.id == m.id && o.ch == m.ch && o.diff < m.diff && Well(o)) from = std::max(from, o.diff);
    if (from >= 0) score += 3;
    if (mappers.count(m.mapper)) score += 1;
    if (bpm > 0 && m.bpm > 0) score += std::max(0.0f, 1 - std::fabs(m.bpm - bpm) / 60);
    if (m.plays == 0) score += 0.3f;
    ok.push_back({i, score, from});
  }
  std::sort(ok.begin(), ok.end(), [](auto const& a, auto const& b) { return a.score > b.score; });
  std::vector<Scored> best;
  for (auto const& o : ok) {
    if (best.size() >= 8) break;
    if (allowed(o.i)) best.push_back(o);
  }
  ok.swap(best);
  if (ok.empty()) return s.why = "no step up found", s;
  float sum = 0;
  for (auto const& o : ok) sum += o.score;
  float x = r * sum;
  Scored pick = ok.back();
  for (auto const& o : ok)
    if ((x -= o.score) < 0) {
      pick = o;
      break;
    }
  s.index = pick.i, s.fromDiff = pick.fromDiff, s.stepUp = pick.fromDiff >= 0;
  char buf[160];
  std::snprintf(buf, sizeof buf, "%.1f nps vs player %.1f (%d cleared well)%s", maps[pick.i].nps, s.comfort, s.well,
                s.stepUp ? ", a step up on a song cleared well" : "");
  s.why = buf;
  return s;
}
inline Suggestion Choose(std::vector<Map> const& maps, float r, std::set<std::string> const& skip) {
  return Choose(maps, r, skip, [](int) { return true; });
}

inline char const* DiffName(int d) {
  static char const* const k[] = {"Easy", "Normal", "Hard", "Expert", "Expert+"};
  return d >= 0 && d <= 4 ? k[d] : "?";
}

inline std::string Line(Suggestion const& s, Map const& m, float r, std::string& last) {
  std::vector<std::string> lines;
  if (s.stepUp) {
    std::string from = DiffName(s.fromDiff), to = DiffName(m.diff);
    lines = {"ooh~ you've got " + from + " down on this one... " + to + " next?",
             "hehe, " + from + " is easy for you now~ try " + to + "?",
             "hm~ " + to + " on this one? you're ready~"};
  } else {
    lines = {"hehe, I think you're ready for this one~", "ooh, this one's a little step up... you can do it~",
             "hm~ try this one? you're ready~"};
  }
  int n = (int)lines.size(), i = std::min(n - 1, (int)(r * (float)n));
  if (n > 1 && lines[i] == last) i = (i + 1) % n;
  return last = lines[i];
}

}
