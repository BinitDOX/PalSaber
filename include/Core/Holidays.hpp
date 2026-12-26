#pragma once
#include "Core/Characters.hpp"

#include <ctime>
#include <optional>
#include <string>
#include <vector>

namespace PalSaber::Holidays {
enum class Kind { Christmas, NewYear, Countdown, HerBirthday, Halloween, Valentine };
enum class Tone { Warm, Shy, Tease, Party };

struct Holiday {
  Kind kind = Kind::Christmas;
  std::string id;
  std::string key;
  std::string line;
  Tone tone = Tone::Warm;
};

inline int BirthdayMonthDay(std::string const& who) { return Characters::Named(who).birthday; }

inline std::optional<Holiday> Today(std::tm const& t, std::string const& who = "") {
  int m = t.tm_mon + 1, d = t.tm_mday, y = t.tm_year + 1900;
  Holiday h;
  auto set = [&](Kind k, char const* id, std::string line, Tone tone = Tone::Warm, int year = 0) {
    h.kind = k, h.id = id, h.key = std::string(id) + "@" + std::to_string(year ? year : y), h.line = std::move(line), h.tone = tone;
    return h;
  };
  if (m == 12 && d == 31 && t.tm_hour == 23 && t.tm_min == 59 && t.tm_sec >= 30)
    return set(Kind::Countdown, "newyear", "ooh, it's almost midnight!", Tone::Party, y + 1);
  if (m == 1 && d == 1) return set(Kind::NewYear, "newyear", "happy new year~! hehe", Tone::Party);
  if (int b = BirthdayMonthDay(who); b && m * 100 + d == b)
    return set(Kind::HerBirthday, "birthday", Characters::Named(who).manner == Characters::Manner::Dry ? "heh... it's my birthday today, actually." : "ehehe... it's my birthday today~", Tone::Shy);
  if (m == 10 && d == 31) return set(Kind::Halloween, "halloween", "boo! hehe, happy halloween~", Tone::Tease);
  if (m == 2 && d == 14) return set(Kind::Valentine, "valentine", "h-happy valentine's day~", Tone::Shy);
  if (m == 12 && d == 24) return set(Kind::Christmas, "christmas", "ooh, it's christmas eve~ merry christmas!");
  if (m == 12 && d == 25) return set(Kind::Christmas, "christmas", "merry christmas~! hehe");
  return std::nullopt;
}

inline std::vector<std::string> Keys(std::string const& note) {
  std::vector<std::string> out;
  for (size_t a = 0; a < note.size();) {
    size_t b = note.find(',', a);
    if (b == std::string::npos) b = note.size();
    if (b > a) out.push_back(note.substr(a, b - a));
    a = b + 1;
  }
  return out;
}

void Install();
bool Ready();
std::optional<Holiday> Due();
void Tick(float dt);
void Said(Holiday const& h);
}
