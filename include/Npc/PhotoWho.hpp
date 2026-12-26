#pragma once
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "Core/Characters.hpp"
#include "Npc/VoiceLines.hpp"

namespace PalSaber::PhotoWho {
struct Tag {
  std::string model;
  bool byYou = false;
  int her = -1;
  int you = -1;
};
enum class Whose { Unknown, Ours, Other, OtherWithYou };
constexpr float kChance = 0.34f;

inline std::string Lower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
  return s;
}
inline std::string Person(std::string const& model) {
  auto p = Characters::For(model);
  return *p.also ? std::string(p.also) : Lower(model);
}
inline Whose Of(Tag const& t, std::string const& now) {
  if (t.model.empty()) return Whose::Unknown;
  if (Person(t.model) == Person(now)) return Whose::Ours;
  return t.her == 1 && t.you == 1 ? Whose::OtherWithYou : Whose::Other;
}
inline bool Installed(std::string const& model, std::vector<std::string> const& installed) {
  for (auto const& i : installed)
    if (Lower(i) == Lower(model)) return true;
  return false;
}
inline std::string NameOf(std::string const& model, std::vector<std::string> const& installed) {
  if (!Installed(model, installed)) return "";
  if (auto p = Characters::For(model); *p.name) return p.name;
  std::string person = Person(model);
  for (auto const& p : Characters::kProfiles)
    if (person == p.also) return p.name;
  return "";
}

using S = Voice::Sound;
struct Pair {
  char const* voice;
  char const* text;
  S sound;
};
inline constexpr Pair kOtherIn[] = {{"ooh, is that who I think it is? hehe~", "ooh, is that @? hehe~", S::OtherPhoto1},
                                    {"someone looks so serious here, hehe", "@ looks so serious here, hehe", S::OtherPhoto3}};
inline constexpr Pair kOtherTook[] = {{"so this is what you two get up to~", nullptr, S::OtherPhoto2}, {"hmm~ someone took a nice one.", "hmm~ @ took a nice one.", S::OtherPhoto4}};
inline constexpr Pair kOtherInDry[] = {{"them again. figures.", "@ again. figures.", S::OtherPhoto2}, {"...that one's not mine.", "...that one's @'s.", S::OtherPhoto1}};
inline constexpr Pair kOtherTookDry[] = {{"...that one's not mine.", "...that one's @'s.", S::OtherPhoto1}, {"huh. not bad.", "huh. not bad, @.", S::OtherPhoto3},
                                         {"you two, huh.", "you and @, huh.", S::OtherPhoto4}};
inline constexpr Pair kWithYou[] = {{"hmph. you look awfully happy there~", nullptr, S::OtherWithYou1},
                                    {"wait, you two?! ...hmph.", "wait, you and @?! ...hmph.", S::OtherWithYou2},
                                    {"they get a picture with you? ...I want one too!", "@ gets a picture with you? ...I want one too!", S::OtherWithYou3},
                                    {"that's... cute. I guess. hmph~", nullptr, S::OtherWithYou4}};
inline constexpr Pair kWithYouDry[] = {{"...you two look close.", nullptr, S::OtherWithYou1}, {"uh. I'll pretend I didn't see that.", nullptr, S::OtherWithYou2},
                                       {"that's... a lot of smiling.", nullptr, S::OtherWithYou3}, {"hm. ...should I be jealous? kidding.", nullptr, S::OtherWithYou4}};
inline constexpr Pair kFor[] = {{"one for them! hehe~", "one for @! hehe~", S::ForOther1}, {"they have to see this~", "@ has to see this~", S::ForOther2}};
inline constexpr Pair kForDry[] = {{"...one for them. they'd want it.", "...one for @. they'd want it.", S::ForOther1},
                                   {"they keep asking for these.", "@ keeps asking for these.", S::ForOther2}};
inline constexpr char const* kOurs[] = {"remember this one?", "hehe, remember this one?", "look! remember this?", "remember this? hehe"};
inline constexpr char const* kUnknown[] = {"I like this one~"};
inline constexpr char const* kUnknownDry[] = {"this one's nice."};

struct Said {
  std::string text, voice;
  S sound = S::Count;
  bool empty() const { return text.empty(); }
};
inline int Wrap(int pick, int n) { return ((pick % n) + n) % n; }
template <size_t N>
inline Said Pick(char const* const (&list)[N], int pick) {
  std::string s = list[Wrap(pick, (int)N)];
  return {s, s};
}
template <size_t N>
inline Said Pick(Pair const (&list)[N], int pick, std::string const& name) {
  auto const& p = list[Wrap(pick, (int)N)];
  std::string text = p.text && !name.empty() ? p.text : p.voice;
  if (auto at = text.find('@'); at != std::string::npos) text.replace(at, 1, name);
  return {text, p.voice, p.sound};
}

inline Said Line(Tag const& t, std::string const& now, std::vector<std::string> const& installed, bool special, int pick) {
  bool dry = Characters::For(now).manner == Characters::Manner::Dry;
  auto w = Of(t, now);
  if (w == Whose::Ours) return Pick(kOurs, pick);
  if (w == Whose::Unknown || !special) return dry ? Pick(kUnknownDry, pick) : Pick(kUnknown, pick);
  std::string name = NameOf(t.model, installed);
  if (w == Whose::OtherWithYou) return dry ? Pick(kWithYouDry, pick, name) : Pick(kWithYou, pick, name);
  if (t.her == 1) return dry ? Pick(kOtherInDry, pick, name) : Pick(kOtherIn, pick, name);
  return dry ? Pick(kOtherTookDry, pick, name) : Pick(kOtherTook, pick, name);
}
inline Said ForLine(std::string const& other, std::string const& now, std::vector<std::string> const& installed, int pick) {
  if (other.empty() || Person(other) == Person(now)) return {};
  bool dry = Characters::For(now).manner == Characters::Manner::Dry;
  std::string name = NameOf(other, installed);
  return dry ? Pick(kForDry, pick, name) : Pick(kFor, pick, name);
}
inline std::string OtherKnown(std::vector<std::pair<int, Tag>> const& tags, std::string const& now, std::vector<std::string> const& installed) {
  int best = -1;
  std::string out;
  for (auto& [id, t] : tags)
    if (!t.model.empty() && Person(t.model) != Person(now) && id > best && Installed(t.model, installed)) best = id, out = t.model;
  return out;
}

inline std::string Write(int id, Tag const& t) {
  auto f = [](int v) { return v < 0 ? "?" : v ? "1" : "0"; };
  return std::to_string(id) + " " + t.model + " " + (t.byYou ? "y" : "h") + " " + f(t.her) + " " + f(t.you);
}
inline bool Read(std::string const& line, int& id, Tag& t) {
  char model[64], by[4], her[4], you[4];
  if (std::sscanf(line.c_str(), "%d %63s %3s %3s %3s", &id, model, by, her, you) != 5 || id <= 0) return false;
  auto f = [](char const* s) { return s[0] == '1' ? 1 : s[0] == '0' ? 0 : -1; };
  t = {Lower(model), by[0] == 'y', f(her), f(you)};
  return true;
}
}
