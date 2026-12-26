#pragma once
#include <cstdint>
#include <map>
#include <optional>
#include <string>

namespace PalSaber::FinallyBeat {
constexpr int kMinFails = 3;

inline std::string Key(std::string const& level, std::string const& characteristic, int difficulty) {
  if (level.empty()) return {};
  return level + "|" + characteristic + "|" + std::to_string(difficulty);
}

inline bool Attempt(double songS, double wallS, double speed, bool multiplayer, bool campaign, bool noFail) {
  if (noFail || multiplayer || campaign) return false;
  if (speed > 0 && speed < 0.8) return false;
  double sp = speed > 0 ? speed : 1.0;
  return songS - wallS * sp < 5;
}

struct Tally {
  struct Entry {
    int fails = 0;
    bool cleared = false;
  };
  std::map<std::string, Entry> maps;
  std::optional<int> Song(std::string const& key, std::string const& who, std::string const& result, bool replay) {
    if (key.empty() || replay || who == "her" || (who != "you" && who != "together" && who != "duel")) return std::nullopt;
    auto& e = maps[key];
    if (result == "failed") {
      if (!e.cleared) e.fails++;
      return std::nullopt;
    }
    if (result != "cleared") return std::nullopt;
    bool finally = !e.cleared && e.fails >= kMinFails;
    int fails = e.fails;
    e.cleared = true, e.fails = 0;
    return finally ? std::optional<int>(fails) : std::nullopt;
  }
};

inline std::string Tries(int fails) {
  static char const* const kWords[] = {"four", "five", "six", "seven"};
  int tries = fails + 1;
  return tries >= 4 && tries <= 7 ? kWords[tries - 4] : "so many";
}
inline std::string Line(int pick) {
  static char const* const kLines[] = {"you did it!! after all those tries~", "you finally beat it!! i knew you could~",
                                       "yaaay! after all those tries, you did it~!"};
  return kLines[(pick % 3 + 3) % 3];
}

void Install(std::string dir, int64_t self, std::string (*unseal)(std::string_view));
std::optional<int> SongEnded(std::string const& key, std::string const& who, std::string const& result, bool replay);
struct Moment {
  std::string name;
  int fails = 0;
  double at = 0;
};
void Celebrate(Moment m);
std::optional<Moment> Pending();
void Took();
bool JustCelebrated();
}
