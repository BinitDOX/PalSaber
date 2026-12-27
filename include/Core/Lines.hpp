#pragma once
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace PalSaber::Lines {
struct Clip {
  int sound = -1;
  int take = 0;
};
struct Said {
  std::string text;
  Clip clip;
  bool small = false;
  bool always = false;
  std::vector<Clip> first;
};
using Vars = std::vector<std::pair<std::string, std::string>>;

void SetCharacter(std::string const& model);
bool Next(std::string_view key, Said& out, Vars const& vars = {});
bool Has(std::string_view key);
bool OfClip(int sound, int take, std::string& out);
bool OwnClips();

struct Entry {
  std::string key;
  bool any = false;
  std::vector<Clip> first;
  struct Line {
    std::string text;
    Clip clip;
    bool small = false, always = false;
    int weight = 1;
  };
  std::vector<Line> lines;
  int last = -1;
};
std::vector<Entry> const& All(std::string_view who);
std::vector<std::string> const& Errors();
}
