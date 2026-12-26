#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "beatsaber-hook/shared/rapidjson/include/rapidjson/document.h"

namespace PalSaber::Updates {
inline constexpr size_t kMaxAnswer = 512 * 1024;
inline constexpr size_t kMaxReleases = 100;
inline constexpr size_t kMaxEntries = 2000;
inline constexpr size_t kMaxNotes = 6000;
inline constexpr size_t kMaxNoteLines = 150;
inline constexpr size_t kMaxGames = 8;
inline constexpr uint64_t kMaxFile = 200ull << 20;
inline constexpr int kBase = 1;

inline bool PlainName(std::string_view s) {
  if (s.size() < 6 || s.size() > 80 || s[0] == '.' || s[0] == '-' || s.substr(s.size() - 5) != ".qmod") return false;
  return std::all_of(s.begin(), s.end(), [](char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '.' || c == '-' || c == '_';
  }) && s.find("..") == std::string_view::npos;
}
inline bool IsHash(std::string_view s) {
  return s.size() == 64 && std::all_of(s.begin(), s.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

struct Version {
  std::array<int, 4> part{};
  int parts = 0;

  static std::optional<Version> Parse(std::string_view s) {
    Version v;
    size_t i = 0;
    while (true) {
      size_t from = i;
      int n = 0;
      while (i < s.size() && s[i] >= '0' && s[i] <= '9' && i - from < 5) n = n * 10 + (s[i++] - '0');
      if (i == from || v.parts == 4) return std::nullopt;
      v.part[v.parts++] = n;
      if (i == s.size()) break;
      if (s[i++] != '.') return std::nullopt;
    }
    if (v.parts < 2) return std::nullopt;
    return v;
  }
  static std::optional<Version> OfGame(std::string_view s) { return Parse(s.substr(0, s.find('_'))); }

  std::string Text() const {
    std::string s;
    for (int i = 0; i < parts; i++) s += (i ? "." : "") + std::to_string(part[i]);
    return s;
  }
  std::string Id() const {
    std::string s = std::to_string(part[0]) + "." + std::to_string(part[1]) + "." + std::to_string(part[2]);
    return part[3] ? s + "." + std::to_string(part[3]) : s;
  }
  friend bool operator==(Version const& a, Version const& b) { return a.part == b.part; }
  friend bool operator<(Version const& a, Version const& b) { return a.part < b.part; }
};

struct Package {
  Version game;
  std::string file, sha256;
  uint64_t size = 0;
  int base = 0;
};

struct Release {
  Version version;
  std::vector<Package> files;
  std::string date;
  std::vector<Version> games;
  std::string notes;
  bool readsDiary = false;

  bool Fits(Version const& game) const { return std::find(games.begin(), games.end(), game) != games.end(); }
};

inline std::string NiceDate(std::string_view s) {
  if (s.size() != 10 || s[4] != '-' || s[7] != '-') return "";
  for (int i : {0, 1, 2, 3, 5, 6, 8, 9})
    if (s[i] < '0' || s[i] > '9') return "";
  static constexpr char const* kMonth[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                           "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  int month = (s[5] - '0') * 10 + s[6] - '0', day = (s[8] - '0') * 10 + s[9] - '0';
  if (month < 1 || month > 12 || day < 1 || day > 31) return "";
  return std::to_string(day) + " " + kMonth[month - 1] + " " + std::string(s.substr(0, 4));
}

inline std::string CleanNotes(std::string_view in) {
  constexpr size_t kTag = 130;
  bool cut = false;
  std::string out;
  size_t lines = 0;
  bool lineStart = true;
  auto trimLine = [&] {
    while (!out.empty() && out.back() == ' ') out.pop_back();
  };
  for (size_t i = 0; i < in.size();) {
    if (out.size() >= kMaxNotes || lines >= kMaxNoteLines) {
      cut = true;
      break;
    }
    unsigned char c = in[i];
    if (c >= 0x80) {
      size_t n = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2;
      if (i + n > in.size()) break;
      uint32_t u = c & (0xFF >> (n + 1));
      for (size_t k = 1; k < n; k++) u = u << 6 | (static_cast<unsigned char>(in[i + k]) & 0x3F);
      bool hidden = u < 0xA0 || (u >= 0x200B && u <= 0x200F) || (u >= 0x2028 && u <= 0x202E) ||
                    (u >= 0x2060 && u <= 0x206F) || u == 0xFEFF || (u >= 0xE000 && u <= 0xF8FF) || u >= 0xE0000;
      if (!hidden) {
        out.append(in.substr(i, n));
        lineStart = false;
      }
      i += n;
      continue;
    }
    i++;
    if (c == '\n') {
      trimLine();
      if (!out.empty() && !(out.size() >= 2 && out[out.size() - 1] == '\n' && out[out.size() - 2] == '\n')) {
        out += '\n';
        lines++;
      }
      lineStart = true;
      continue;
    }
    if (c == '\t') c = ' ';
    if (c < 0x20 || c == 0x7F || c == '`') continue;
    if (c == '\\') c = '/';
    if (lineStart && c == '#') continue;
    if (lineStart && c == ' ' && (out.empty() || out.back() == '\n') && i >= 2 && in[i - 2] == '#') continue;
    if (c == '*' && i < in.size() && in[i] == '*') {
      i++;
      continue;
    }
    if (c == '>') {
      size_t from = out.size() > kTag ? out.size() - kTag : 0;
      size_t open = out.size();
      while (open > from && out[open - 1] != '<') open--;
      open = open > from ? open - 1 : std::string::npos;
      if (open != std::string::npos && open + 1 < out.size() && out[open + 1] != ' ' &&
          out.find('\n', open) == std::string::npos) {
        out.resize(open);
        continue;
      }
    }
    out += static_cast<char>(c);
    lineStart = false;
  }
  while (!out.empty() && (out.back() == '\n' || out.back() == ' ')) out.pop_back();
  if (cut) out += "\n...";
  return out;
}

inline std::optional<std::vector<Release>> ParseReleases(std::string_view answer) {
  if (answer.size() > kMaxAnswer) return std::nullopt;
  rapidjson::Document d;
  d.Parse<rapidjson::kParseIterativeFlag | rapidjson::kParseValidateEncodingFlag>(answer.data(), answer.size());
  if (d.HasParseError() || !d.IsObject()) return std::nullopt;
  auto list = d.FindMember("releases");
  if (list == d.MemberEnd() || !list->value.IsArray()) return std::nullopt;
  auto text = [](rapidjson::Value const& o, char const* name) -> std::string_view {
    auto m = o.FindMember(name);
    if (m == o.MemberEnd() || !m->value.IsString()) return {};
    return {m->value.GetString(), m->value.GetStringLength()};
  };
  std::vector<Release> out;
  size_t looked = 0;
  for (auto const& e : list->value.GetArray()) {
    if (++looked > kMaxEntries) break;
    if (!e.IsObject()) continue;
    auto version = Version::Parse(text(e, "version"));
    auto games = e.FindMember("games");
    if (!version || games == e.MemberEnd() || !games->value.IsArray()) continue;
    if (std::any_of(out.begin(), out.end(), [&](Release const& r) { return r.version == *version; })) continue;
    Release r;
    r.version = *version;
    for (auto const& g : games->value.GetArray()) {
      if (r.games.size() == kMaxGames) break;
      if (!g.IsString()) continue;
      if (auto v = Version::OfGame({g.GetString(), g.GetStringLength()})) r.games.push_back(*v);
    }
    if (r.games.empty()) continue;
    r.date = NiceDate(text(e, "date"));
    r.notes = CleanNotes(text(e, "notes"));
    auto reads = e.FindMember("readsDiary");
    r.readsDiary = reads != e.MemberEnd() && reads->value.IsTrue();
    if (auto files = e.FindMember("files"); files != e.MemberEnd() && files->value.IsArray())
      for (auto const& f : files->value.GetArray()) {
        if (r.files.size() == kMaxGames) break;
        if (!f.IsObject()) continue;
        Package p;
        auto game = Version::OfGame(text(f, "game"));
        p.file = text(f, "file"), p.sha256 = text(f, "sha256");
        auto size = f.FindMember("size"), base = f.FindMember("base");
        if (!game || !PlainName(p.file) || !IsHash(p.sha256) || size == f.MemberEnd() || !size->value.IsUint64() || base == f.MemberEnd() || !base->value.IsInt()) continue;
        p.game = *game, p.size = size->value.GetUint64(), p.base = base->value.GetInt();
        if (p.size == 0 || p.size > kMaxFile || std::any_of(r.files.begin(), r.files.end(), [&](Package const& o) { return o.game == p.game; })) continue;
        r.files.push_back(std::move(p));
      }
    out.push_back(std::move(r));
  }
  if (out.empty() && !list->value.Empty()) return std::nullopt;
  std::sort(out.begin(), out.end(), [](Release const& a, Release const& b) { return b.version < a.version; });
  if (out.size() > kMaxReleases) out.resize(kMaxReleases);
  return out;
}
}
