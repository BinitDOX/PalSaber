#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace PalSaber::SongRemarks {

struct Facts {
  bool have = false;
  int plays = 0;
  int rank = -1;
  bool fullCombo = false;
  bool hers = false;
  float yours = 0, her = 0;
};

enum class Kind { Never, Once, Lots, FullCombo, HighRank, Tough, YouWin, SheWins, Tie, Count };
enum class Mood { Joy, Smug, Pout, Surprised, Relaxed };

inline char const* ToString(Kind k) {
  static char const* const n[] = {"never played", "played once", "played a lot", "full combo", "high rank",
                                  "tough for player", "player ahead", "companion ahead", "tied"};
  return k < Kind::Count ? n[(int)k] : "?";
}

struct Remark {
  Kind kind = Kind::Count;
  std::string line;
  std::vector<std::pair<std::string, std::string>> vars;
  Mood mood = Mood::Relaxed;
  bool ok = false;
};

inline bool Fits(Kind k, Facts const& f) {
  bool scored = f.hers && f.yours > 0;
  switch (k) {
    case Kind::Never: return f.plays == 0;
    case Kind::Once: return f.plays >= 1 && f.plays <= 2;
    case Kind::Lots: return f.plays >= 15;
    case Kind::FullCombo: return f.plays > 0 && f.fullCombo;
    case Kind::HighRank: return f.plays > 0 && !f.fullCombo && f.rank >= 5;
    case Kind::Tough: return f.plays >= 3 && f.rank >= 0 && f.rank <= 3;
    case Kind::YouWin: return scored && f.yours > f.her + 0.3f;
    case Kind::SheWins: return scored && f.her > f.yours + 0.3f;
    case Kind::Tie: return scored && std::fabs(f.yours - f.her) <= 0.3f;
    case Kind::Count: break;
  }
  return false;
}

inline char const* RankName(int r) {
  static char const* const n[] = {"E", "D", "C", "B", "A", "S", "SS", "SSS"};
  return r >= 0 && r <= 7 ? n[r] : "?";
}

inline Remark Choose(Facts const& f, Kind lastKind, float r1) {
  Remark out;
  float w[(int)Kind::Count] = {}, total = 0;
  for (int k = 0; k < (int)Kind::Count; k++) {
    if ((Kind)k == lastKind || !Fits((Kind)k, f)) continue;
    bool score = (Kind)k == Kind::YouWin || (Kind)k == Kind::SheWins || (Kind)k == Kind::Tie;
    total += w[k] = score ? 2.0f : 1.0f;
  }
  if (total <= 0) return out;
  float roll = r1 * total;
  int kind = -1;
  for (int k = 0; k < (int)Kind::Count; k++) {
    if (w[k] <= 0) continue;
    kind = k;
    if ((roll -= w[k]) < 0) break;
  }
  auto is = [&](char const* line, Mood mood) { out.line = line, out.mood = mood; };
  switch ((Kind)kind) {
    case Kind::Never: is("remark.never", Mood::Surprised); break;
    case Kind::Once: is(f.plays == 1 ? "remark.once" : "remark.twice", Mood::Relaxed); break;
    case Kind::Lots: is("remark.lots", Mood::Joy); break;
    case Kind::FullCombo: is("remark.fc", Mood::Joy); break;
    case Kind::HighRank: is("remark.rank", Mood::Smug); break;
    case Kind::Tough: is("remark.tough", Mood::Relaxed); break;
    case Kind::YouWin: is("remark.youwin", Mood::Pout); break;
    case Kind::SheWins: is("remark.shewins", Mood::Smug); break;
    case Kind::Tie: is("remark.tie", Mood::Joy); break;
    case Kind::Count: return out;
  }
  out.kind = (Kind)kind, out.ok = true;
  out.vars = {{"n", std::to_string(f.plays)}, {"rank", RankName(f.rank)}};
  return out;
}

}
