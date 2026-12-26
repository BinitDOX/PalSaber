#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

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

inline Remark Choose(Facts const& f, Kind lastKind, std::string const& lastLine, float r1, float r2) {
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
  char buf[64];
  std::string lines[3];
  int n = 0;
  auto add = [&](std::string s) { lines[n++] = std::move(s); };
  switch ((Kind)kind) {
    case Kind::Never: add("hm? you've never played this one?"); add("ooh, a new one for you~"); add("hm~ this one's new, isn't it?");
      out.mood = Mood::Surprised; break;
    case Kind::Once:
      add(f.plays == 1 ? "hm, only played it once?" : "hm, only a couple of times?"); add("hm~ still new to you, huh");
      out.mood = Mood::Relaxed; break;
    case Kind::Lots:
      snprintf(buf, sizeof buf, "whoa, %d times already~", f.plays);
      add(buf); add("hehe, this one again~"); add("hehe~ you really like this one, huh");
      out.mood = Mood::Joy; break;
    case Kind::FullCombo: add("ooh, you full-combo'd this one!"); add("whoa, a full combo here~"); out.mood = Mood::Joy; break;
    case Kind::HighRank:
      snprintf(buf, sizeof buf, "ooh, an %s here~ not bad", RankName(f.rank));
      add(buf); add("hm~ you're good at this one"); out.mood = Mood::Smug; break;
    case Kind::Tough: add("hm, this one's tough for you, huh"); add("hm~ still fighting this one?"); out.mood = Mood::Relaxed; break;
    case Kind::YouWin: add("hmph, you beat me on this one"); add("hmph... you're better here"); out.mood = Mood::Pout; break;
    case Kind::SheWins: add("hehe, mine's higher here~"); add("hehe, mine beats yours here~"); out.mood = Mood::Smug; break;
    case Kind::Tie: add("whoa, we're almost tied here!"); add("whoa, so close to mine~"); out.mood = Mood::Joy; break;
    case Kind::Count: return out;
  }
  int i = std::min(n - 1, (int)(r2 * (float)n));
  if (n > 1 && lines[i] == lastLine) i = (i + 1) % n;
  out.kind = (Kind)kind, out.line = lines[i], out.ok = true;
  return out;
}

}
