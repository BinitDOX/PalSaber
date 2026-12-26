#pragma once
#include <cstddef>
#include <string_view>

#include "beatsaber-hook/shared/rapidjson/include/rapidjson/document.h"

namespace PalSaber::SafeJson {
constexpr int kDeepest = 256;
constexpr size_t kMostValues = 8'000'000;

inline bool Reasonable(std::string_view s, int deepest = kDeepest, size_t most = kMostValues) {
  int depth = 0;
  size_t values = 0;
  bool text = false;
  for (size_t i = 0; i < s.size(); i++) {
    char c = s[i];
    if (text) {
      if (c == '\\') i++;
      else if (c == '"') text = false;
      continue;
    }
    if (c == '"') text = true;
    else if (c == '[' || c == '{') {
      if (++depth > deepest || ++values > most) return false;
    } else if (c == ']' || c == '}') depth--;
    else if ((c == ',' || c == ':') && ++values > most) return false;
  }
  return true;
}

template <unsigned kFlags = rapidjson::kParseDefaultFlags>
bool Parse(rapidjson::Document& d, std::string_view s) {
  if (s.substr(0, 3) == "\xEF\xBB\xBF") s.remove_prefix(3);
  if (!Reasonable(s)) s = {};
  d.Parse<kFlags | rapidjson::kParseIterativeFlag>(s.empty() ? "" : s.data(), s.size());
  return !d.HasParseError();
}
}
