#pragma once
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <string>
#include <vector>

namespace PalSaber::Voice {
enum class Sound { Giggle, Hm, Gasp, Hum, Yawn, Pout, Yay, Effort, Sigh, Laugh, Sad, Shy, Sorry,
                   Cheer, BigCheer, Call, Ouch, Win, Lose, Throw, Five, Impressed,
                   Chant, Shoot, Tie, Again, OneMore,
                   FullCombo, WeDidIt, Countdown, Squeal, ForMe,
                   Warn, Phew,
                   Boo, HideSeek,
                   Tired, OkFine, Rested,
                   WelcomeBack, MissedYou, WhereWereYou,
                   PhotoWall,
                   OurSong,
                   GoodMorning,
                   Anniversary,
                   Christmas,
                   NewYear,
                   HerBirthday,
                   FinallyBeat,
                   Sneeze, Hiccup, ExcuseMe,
                   BreakTime, Water, RestWithMe,
                   DuelYes, DuelNo, DuelAsk, DuelPick, DuelScared, DuelStart, DuelWin, DuelLose, DuelDraw, DuelVoid,
                   Snack, OfferBite, Yum, HeyMine,
                   Combo50, Combo100, Combo200, ComboBig, ComboBreak,
                   Stretch, StretchWithMe, StretchTogether,
                   NosePinch, NoseFree, NoseSulk, NoseGiggle, Boop, Snort,
                   NiceTrick, CheckThis,
                   OtherPhoto1, OtherPhoto2, OtherPhoto3, OtherPhoto4, OtherWithYou1, OtherWithYou2, OtherWithYou3, OtherWithYou4,
                   ForOther1, ForOther2,
                   Hello1, Hello2, Hello3, Hello4,
                   Count };
constexpr int kSounds = (int)Sound::Count;
struct SoundInfo {
  char const* name;
  float cooldown;
};
constexpr SoundInfo kInfo[kSounds] = {{"giggle", 6}, {"hm", 8},   {"gasp", 6},    {"hum", 15}, {"yawn", 20},
                                      {"pout", 8},   {"yay", 40},  {"effort", 25}, {"sigh", 40},
                                      {"laugh", 12}, {"sad", 15}, {"shy", 12}, {"sorry", 10},
                                      {"cheer", 5}, {"bigcheer", 5}, {"call", 5}, {"ouch", 3}, {"win", 5}, {"lose", 5}, {"throw", 8},
                                      {"five", 3}, {"impressed", 20},
                                      {"rps", 1}, {"shoot", 1}, {"tie", 1}, {"again", 3}, {"onemore", 3},
                                      {"fullcombo", 4}, {"wedidit", 4}, {"countdown", 2}, {"squeal", 4}, {"forme", 3},
                                      {"warn", 20}, {"phew", 20},
                                      {"boo", 3}, {"hideseek", 30},
                                      {"tired", 8}, {"okfine", 8}, {"rested", 30},
                                      {"welcomeback", 30}, {"missedyou", 30}, {"wherewereyou", 30}, {"photowall", 60}, {"oursong", 20}, {"goodmorning", 60}, {"anniversary", 60}, {"christmas", 60}, {"newyear", 60}, {"herbirthday", 60}, {"finallybeat", 30}, {"sneeze", 1}, {"hiccup", 1}, {"excuseme", 20},
                                      {"breaktime", 60}, {"water", 60}, {"restwithme", 60},
                                      {"duelyes", 5}, {"duelno", 5}, {"duelask", 5}, {"duelpick", 5}, {"duelscared", 5},
                                      {"duelstart", 5}, {"duelwin", 5}, {"duellose", 5}, {"dueldraw", 5}, {"duelvoid", 5},
                                      {"snack", 60}, {"offerbite", 20}, {"yum", 10}, {"heymine", 8},
                                      {"combo50", 8}, {"combo100", 8}, {"combo200", 8}, {"combobig", 8}, {"combobreak", 6},
                                      {"stretch", 40}, {"stretchwithme", 60}, {"stretchtogether", 30},
                                      {"nosepinch", 2}, {"nosefree", 2}, {"nosesulk", 4}, {"nosegiggle", 2}, {"boop", 4}, {"snort", 4},
                                      {"nicetrick", 8}, {"checkthis", 8},
                                      {"otherphoto1", 20}, {"otherphoto2", 20}, {"otherphoto3", 20}, {"otherphoto4", 20},
                                      {"otherwithyou1", 20}, {"otherwithyou2", 20}, {"otherwithyou3", 20}, {"otherwithyou4", 20},
                                      {"forother1", 20}, {"forother2", 20},
                                      {"hello1", 20}, {"hello2", 20}, {"hello3", 20}, {"hello4", 20}};
static_assert(sizeof(kInfo) / sizeof(kInfo[0]) == kSounds && kInfo[kSounds - 1].name != nullptr, "sound without a kInfo row");
constexpr bool OfTheMoment(Sound s) { return s == Sound::Sorry || (s >= Sound::BigCheer && s < Sound::Count); }
constexpr float kHoldFor = 1.2f;
constexpr bool Holdable(Sound s) {
  return OfTheMoment(s) && s != Sound::Countdown && s != Sound::Shoot && s != Sound::Chant && s != Sound::Tie &&
         s != Sound::Throw && s != Sound::Boo && s != Sound::Warn && (s < Sound::Combo50 || s > Sound::ComboBreak);
}

inline int PickTake(int n, std::vector<int>& heard, int roll) {
  size_t keep = n <= 1 ? 0 : n <= 3 ? 1 : (size_t)n * 7 / 10;
  if (heard.size() > keep) heard.erase(heard.begin(), heard.end() - keep);
  std::vector<int> free;
  for (int i = 0; i < n; i++)
    if (std::find(heard.begin(), heard.end(), i) == heard.end()) free.push_back(i);
  if (free.empty()) return 0;
  int pick = free[(size_t)roll % free.size()];
  heard.push_back(pick);
  return pick;
}

constexpr int NextMilestone(int m) {
  if (m < 50) return m < 25 ? 25 : 50;
  int step = m < 200 ? (m / 50 + 1) * 50 : (m / 100 + 1) * 100, big = (m / 250 + 1) * 250;
  return step < big ? step : big;
}

inline bool Parse(std::string const& name, Sound& out) {
  for (int i = 0; i < kSounds; i++)
    if (name == kInfo[i].name) return out = (Sound)i, true;
  return false;
}
inline int TakeOf(std::string const& file) {
  size_t u = file.find('_');
  return u == std::string::npos ? 1 : std::atoi(file.c_str() + u + 1);
}
inline bool ParseFile(std::string file, Sound& out, bool& wav) {
  std::transform(file.begin(), file.end(), file.begin(), [](unsigned char c) { return (char)std::tolower(c); });
  size_t dot = file.rfind('.');
  if (dot == std::string::npos) return false;
  std::string ext = file.substr(dot), stem = file.substr(0, dot);
  if (ext != ".ogg" && ext != ".wav") return false;
  wav = ext == ".wav";
  size_t u = stem.find('_');
  if (u != std::string::npos) {
    if (u + 1 == stem.size() || stem.find_first_not_of("0123456789", u + 1) != std::string::npos) return false;
    stem = stem.substr(0, u);
  }
  return Parse(stem, out);
}
inline std::string Lower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
  return s;
}
template <class List>
std::string FolderFor(std::string const& model, List const& folders) {
  std::string best;
  for (std::string const& f : folders)
    if (f.size() >= 3 && f.size() > best.size() && Lower(model).compare(0, f.size(), Lower(f)) == 0) best = f;
  return best;
}
inline bool SmallJoy(int roll, Sound& out) {
  if (roll >= 65) return false;
  out = roll < 30 ? Sound::Giggle : roll < 50 ? Sound::Laugh : Sound::Hm;
  return true;
}
}
