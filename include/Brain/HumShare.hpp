#pragma once
#include <chrono>
#include <cstring>

namespace PalSaber::HumShare {
constexpr float kApart = 240;
inline double Clock() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
struct Last {
  double at = -1e9;
  char const* by = "";
};
inline Last& Latest() {
  static Last l;
  return l;
}
inline void Hummed(char const* by) { Latest() = {Clock(), by}; }
inline bool Recent(char const* by) { return std::strcmp(Latest().by, by) != 0 && Clock() - Latest().at < kApart; }
}
