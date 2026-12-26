#pragma once
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

#include "Core/Characters.hpp"
#include "Utils/Rng.hpp"

namespace PalSaber::FirstMeeting {
inline bool HerFile(std::string const& n) {
  for (std::string_view w : {"state.json", "herscores.json", "history.json", "favourites.tsv", "troublespots.json", "tips.json"})
    if (n.compare(0, w.size(), w) == 0) return true;
  return false;
}
inline bool Blank(std::string const& dir) {
  namespace fs = std::filesystem;
  std::error_code e;
  bool there = fs::exists(dir, e);
  if (e) return false;
  if (!there) return true;
  fs::directory_iterator it(dir, e), end;
  if (e) return false;
  for (; it != end; it.increment(e)) {
    if (e) return false;
    std::string n = it->path().filename().string();
    if (HerFile(n)) return false;
    if (n == "journal" || n == "locked" || n == "photos" || n == "videos") {
      fs::directory_iterator in(it->path(), e), last;
      if (e) return false;
      for (; in != last; in.increment(e)) {
        if (e) return false;
        if (std::string f = in->path().filename().string(); f != ".nomedia" && f != "sealed.v1") return false;
      }
      if (e) return false;
    }
  }
  return !e;
}

struct Run {
  bool newPlayer = false;
  double startedAt = 0;
};
inline Run& Now() {
  static Run r;
  return r;
}
inline void LookAtDisk(std::string const& dir, double clock) { Now() = {Blank(dir), clock}; }
inline bool Gentle() { return Now().newPlayer; }
inline bool Skips(std::string_view id) {
  if (!Gentle()) return false;
  for (std::string_view w : {"steal-saber", "ask-saber", "walk-past", "pick-song", "hide-seek", "behind-you", "duel-challenge", "solo-ask", "remind", "photo-wall"})
    if (id.substr(0, w.size()) == w) return true;
  return false;
}

enum class Kind { None, Full, After, Short };
inline Kind Which(bool newPlayer, bool met, bool anybody, bool cut, bool played) {
  if (met) return Kind::None;
  if (cut) return Kind::After;
  return newPlayer && !anybody && !played ? Kind::Full : Kind::Short;
}
inline char const* NameOf(Kind k) {
  static constexpr char const* kNames[] = {"none", "full", "after a song", "short"};
  return kNames[(int)k];
}

enum class Tone { Playful, Dry, Neutral };
struct Who {
  Tone tone = Tone::Neutral;
  std::string name;
};
inline Who Of(std::string model) {
  std::string low = model;
  std::transform(low.begin(), low.end(), low.begin(), [](unsigned char c) { return (char)std::tolower(c); });
  for (bool exact : {true, false})
    for (auto const& p : Characters::kProfiles)
      if (exact ? low == p.model : *p.also && low.find(p.also) != std::string::npos)
        return {p.manner == Characters::Manner::Dry ? Tone::Dry : Tone::Playful, p.name};
  return {Tone::Neutral, model};
}
enum class Say { Hello, Name, Five, Slapped, AfterSong, Short, Count };
struct Words {
  char const* text;
  int clip = 0;
};
inline std::vector<Words> Lines(Tone t, Say s) {
  using L = std::vector<Words>;
  static L const lines[3][(int)Say::Count] = {
      {{{"ah, hello~!", 1}, {"oh! hi there~", 2}},
       {{"I'm {name}. nice to meet you!", 3}, {"hehe, I'm {name}~ nice to meet you!", 4}},
       {{"high five?"}, {"up here~ high five?"}},
       {{"yay~!"}, {"hehe, yay!"}},
       {{"oh, right! I'm {name}. nice to meet you~", 3}},
       {{"hi hi! I'm {name}. nice to meet you~", 4}}},
      {{{"hey.", 1}, {"oh. hey there.", 2}},
       {{"I'm {name}. nice to meet you.", 3}, {"name's {name}. nice to meet you.", 3}},
       {{"high five?"}},
       {{"heh. nice."}},
       {{"didn't get to say it. I'm {name}. nice to meet you.", 3}},
       {{"hey. I'm {name}. good to meet you.", 4}}},
      {{{"oh, hello!", 1}, {"hi there!", 2}},
       {{"I'm {name}. nice to meet you!", 3}},
       {{"high five?"}},
       {{"nice!"}},
       {{"I'm {name}, by the way. nice to meet you!", 3}},
       {{"hi! I'm {name}. nice to meet you!", 4}}}};
  return lines[(int)t][(int)s];
}
inline std::string Fill(std::string line, std::string const& name) {
  size_t at = line.find("{name}");
  return at == std::string::npos ? line : line.replace(at, 6, name);
}
inline std::string Line(Who const& w, Say s, int* clip = nullptr) {
  auto l = Lines(w.tone, s);
  auto const& one = l[(size_t)Rng::RangeInt(0, (int)l.size() - 1)];
  if (clip) *clip = one.clip;
  return Fill(one.text, w.name);
}

}
