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

struct Said {
  char const* key = nullptr;
  std::string name;
  bool empty() const { return !key; }
};

inline Said Line(Tag const& t, std::string const& now, std::vector<std::string> const& installed, bool special) {
  auto w = Of(t, now);
  if (w == Whose::Ours) return {"photo.ours", ""};
  if (w == Whose::Unknown || !special) return {"photo.unknown", ""};
  std::string name = NameOf(t.model, installed);
  bool named = !name.empty();
  if (w == Whose::OtherWithYou) return {named ? "photo.withyou" : "photo.withyou.noname", name};
  if (t.her == 1) return {named ? "photo.other" : "photo.other.noname", name};
  return {named ? "photo.othertook" : "photo.othertook.noname", name};
}
inline Said ForLine(std::string const& other, std::string const& now, std::vector<std::string> const& installed) {
  if (other.empty() || Person(other) == Person(now)) return {};
  std::string name = NameOf(other, installed);
  return {name.empty() ? "photo.for.noname" : "photo.for", name};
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
