#pragma once
#include <string>
#include <vector>

namespace PalSaber::SongTags {
struct Tag {
  std::string name;
  std::vector<std::string> match;
  float sing = 0.75f;
  std::string dance;
};
struct Character {
  int voice = 0;
  float colour[3] = {1, 0.85f, 0.95f};
  std::vector<Tag> tags;
};
Character const& Of(std::string const& character);
Tag const* Find(Character const& c, std::string const& title, std::string const& subtitle, std::string const& artist);
std::string Plain(std::string const& text);
bool Parse(std::string const& json, Character& out);
}
