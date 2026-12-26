#include "Core/Paths.hpp"
#include "Core/PrivateLog.hpp"

#include <cctype>
#include <cstdio>
#include <filesystem>
#include <random>

namespace PalSaber::PrivateLog {
namespace {
struct State {
  bool full = false;
  unsigned long long salt = 0;
  State() {
    std::random_device rd;
    salt = ((unsigned long long)rd() << 32) ^ rd();
  }
};
State const& Get() {
  static State const s;
  return s;
}
}

std::string Tag(std::string_view text, unsigned long long s) {
  unsigned long long h = 1469598103934665603ull;
  for (int i = 0; i < 8; i++) h = (h ^ ((s >> (8 * i)) & 0xff)) * 1099511628211ull;
  for (unsigned char ch : text) h = (h ^ ch) * 1099511628211ull;
  char buf[16];
  std::snprintf(buf, sizeof buf, "song %06llx", (h ^ (h >> 29)) & 0xffffffull);
  return buf;
}
bool Full() { return Get().full; }
std::string Song(std::string_view t) { return t.empty() ? std::string() : Get().full ? std::string(t) : Tag(t, Get().salt); }
std::string Num(float v) {
  if (!Full()) return "-";
  char buf[24];
  std::snprintf(buf, sizeof buf, "%.2f", v);
  return buf;
}
std::string Count(long long n) { return Full() ? std::to_string(n) : "-"; }
std::string Secs(double s) {
  if (!Full()) return "-";
  char buf[32];
  std::snprintf(buf, sizeof buf, "%.0f s", s);
  return buf;
}
std::string ScrubAlways(std::string s) {
  for (size_t at = 0; (at = s.find("custom_level_", at)) != std::string::npos;) {
    size_t end = at + 13;
    while (end < s.size() && std::isalnum((unsigned char)s[end])) end++;
    s.replace(at, end - at, "custom_level_<song>"), at += 19;
  }
  for (char const* folder : {"CustomLevels/", "CustomWIPLevels/", "/Playlists/", "SongCore/"}) {
    for (size_t at = 0; (at = s.find(folder, at)) != std::string::npos;) {
      size_t from = at + std::char_traits<char>::length(folder), end = from;
      while (end < s.size() && s[end] != '"' && s[end] != '\n') end++;
      s.replace(from, end - from, "<song>"), at = from + 6;
    }
  }
  return s;
}
std::string Scrub(std::string s) { return Full() ? s : ScrubAlways(std::move(s)); }
}
