#pragma once
#include <cctype>
#include <string>

namespace PalSaber::SongName {
constexpr size_t kLongest = 200;
inline std::string Cut(std::string s, size_t most = kLongest) {
  if (s.size() <= most) return s;
  size_t at = most;
  while (at > 0 && ((unsigned char)s[at] & 0xC0) == 0x80) at--;
  s.resize(at);
  return s;
}
inline std::string NoTags(std::string s) {
  for (size_t p = 0; (p = s.find("</", p)) != std::string::npos; p += 2) {
    std::string w = s.substr(p + 2, 7);
    for (auto& c : w) c = (char)std::tolower((unsigned char)c);
    if (w == "noparse") s.replace(p, 1, "\xE2\x80\xB9");
  }
  return s;
}
}
