#pragma once
#include <string>
#include <string_view>
#include <vector>

namespace PalSaber::MapKind {
constexpr size_t kMostInfo = 4u << 20, kMostBeatmap = 64u << 20;
bool PlainName(std::string_view name);
struct Difficulty {
  std::string file;
  bool required = false;
  bool suggested = false;
};
bool Crowded(std::vector<float> const& times, float window, size_t most);
bool ReadInfo(std::string const& infoJson, std::string const& characteristic, int difficulty, Difficulty& out);
bool MovesThings(std::string const& beatmapJson, std::string& why);
}
