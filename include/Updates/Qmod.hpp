#pragma once
#include <zlib.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Updates/Files.hpp"
#include "Updates/Releases.hpp"
#include "beatsaber-hook/shared/rapidjson/include/rapidjson/document.h"

namespace PalSaber::Updates {
inline constexpr char const* kStopped = "stopped";
inline constexpr char const* kLib = "libPalSaber.so";
inline constexpr char const* kArt = "palsaber";
inline constexpr char const* kVoices = "voices/";
inline constexpr char const* kShipped = "shipped.txt";
inline constexpr char const* kPlace = "/Mods/PalSaber/";

struct Expected {
  char const* name;
  uint64_t most;
  bool must, out;
};
inline constexpr Expected kInside[] = {{"mod.json", 1u << 20, true, true},      {"cover.png", 16u << 20, true, false}, {kLib, 64u << 20, true, true},
                                       {kArt, 256u << 20, true, true},          {kShipped, 1u << 20, false, true},     {"LICENSE", 1u << 20, false, false},
                                       {"CREDITS.md", 1u << 20, false, false}, {"THIRD_PARTY_NOTICES.txt", 4u << 20, false, false}};
inline constexpr uint64_t kMostVoice = 2u << 20;
inline constexpr size_t kMostFiles = 4000;
inline constexpr uint64_t kMostUnpacked = 600ull << 20;

inline bool IsClip(std::string_view s) {
  size_t slash = s.find('/');
  if (slash == std::string_view::npos || slash == 0 || slash > 40 || s.size() > 120 || s.size() < slash + 6 || s.substr(s.size() - 4) != ".ogg") return false;
  auto small = [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); };
  auto who = s.substr(0, slash), what = s.substr(slash + 1, s.size() - slash - 5);
  return std::all_of(who.begin(), who.end(), [&](char c) { return small(c) || (c >= 'A' && c <= 'Z'); }) &&
         std::all_of(what.begin(), what.end(), [&](char c) { return small(c) || c == '_'; });
}
inline std::string ClipOf(std::string_view s) {
  constexpr std::string_view kHead = "voice_";
  if (s.substr(0, kHead.size()) != kHead) return "";
  std::string c(s.substr(kHead.size()));
  size_t at = c.find('_');
  if (at == std::string::npos) return "";
  c[at] = '/';
  return IsClip(c) ? c : "";
}
struct Clip {
  uint64_t size = 0;
  uint32_t crc = 0;
  bool operator==(Clip const& o) const { return size == o.size && crc == o.crc; }
};
inline bool ReadShipped(std::string const& path, std::map<std::string, Clip>& clips) {
  std::string text;
  clips.clear();
  if (!ReadAll(path, 1u << 20, text)) return false;
  for (size_t at = 0; at < text.size();) {
    size_t end = std::min(text.find('\n', at), text.size());
    std::string const one = text.substr(at, end - at);
    size_t a = one.find(' '), b = one.rfind(' ');
    if (a == std::string::npos || a == b || !IsClip(one.substr(0, a)) || b - a < 2 || b - a > 10 || one.size() - b != 9) return clips.clear(), false;
    std::string const size = one.substr(a + 1, b - a - 1), crc = one.substr(b + 1);
    if (size.find_first_not_of("0123456789") != std::string::npos || crc.find_first_not_of("0123456789abcdef") != std::string::npos) return clips.clear(), false;
    if (!clips.insert({one.substr(0, a), {std::strtoull(size.c_str(), nullptr, 10), (uint32_t)std::strtoul(crc.c_str(), nullptr, 16)}}).second) return clips.clear(), false;
    at = end + 1;
  }
  return true;
}

namespace detail {
struct Entry {
  int which = -1;
  std::string name;
  std::string clip;
  uint64_t Most() const { return which < 0 ? kMostVoice : kInside[which].most; }
  uint32_t crc = 0;
  uint64_t packed = 0, size = 0, at = 0;
  uint16_t method = 0;
};
struct File {
  std::FILE* f;
  explicit File(std::string const& path) : f(std::fopen(path.c_str(), "rbe")) {}
  ~File() {
    if (f) std::fclose(f);
  }
  File(File const&) = delete;
  bool Read(uint64_t at, void* to, size_t n) { return f && std::fseek(f, (long)at, SEEK_SET) == 0 && std::fread(to, 1, n, f) == n; }
};
inline uint32_t Get(unsigned char const* p, int n) {
  uint32_t v = 0;
  for (int i = n - 1; i >= 0; i--) v = v << 8 | p[i];
  return v;
}
}

inline bool Unpack(std::string const& zip, std::string const& folder, std::set<std::pair<std::string, std::string>>& copies, std::function<bool()> const& go, std::string& why) {
  using namespace detail;
  File in(zip);
  if (!in.f || std::fseek(in.f, 0, SEEK_END) != 0) return why = "mod file not readable", false;
  uint64_t const total = (uint64_t)std::ftell(in.f);
  auto no = [&](char const* w) { return why = std::string("the mod file is refused: ") + w, false; };
  unsigned char end[22];
  if (total < sizeof end || total > (512ull << 20) || !in.Read(total - sizeof end, end, sizeof end) || Get(end, 4) != 0x06054b50) return no("not a plain zip");
  uint32_t count = Get(end + 10, 2), listSize = Get(end + 12, 4), listAt = Get(end + 16, 4);
  if (Get(end + 4, 4) != 0 || Get(end + 8, 2) != count || Get(end + 20, 2) != 0) return no("not a plain zip");
  if (count > kMostFiles) return no("unexpected set of files");
  if ((uint64_t)listAt + listSize != total - sizeof end || listSize > (2u << 20)) return no("damaged file list");
  std::vector<unsigned char> list(listSize);
  if (!in.Read(listAt, list.data(), listSize)) return no("unreadable file list");

  std::vector<Entry> entries;
  std::set<std::string> names;
  uint64_t sum = 0;
  size_t p = 0;
  for (uint32_t i = 0; i < count; i++) {
    if (p + 46 > listSize || Get(&list[p], 4) != 0x02014b50) return no("damaged file list");
    unsigned char const* e = &list[p];
    size_t name = Get(e + 28, 2), extra = Get(e + 30, 2), comment = Get(e + 32, 2);
    if (p + 46 + name + extra + comment > listSize) return no("damaged file list");
    std::string_view called(reinterpret_cast<char const*>(e) + 46, name);
    Entry n;
    for (size_t k = 0; k < std::size(kInside); k++)
      if (called == kInside[k].name) n.which = (int)k;
    n.name = called;
    if (n.which < 0 && (n.clip = ClipOf(called)).empty()) return no("unexpected set of files");
    if (!names.insert(n.name).second) return no("duplicate file");
    if (Get(e + 8, 2) & 0x2041) return no("encrypted");
    n.method = (uint16_t)Get(e + 10, 2), n.crc = Get(e + 16, 4), n.packed = Get(e + 20, 4), n.size = Get(e + 24, 4), n.at = Get(e + 42, 4);
    uint32_t type = Get(e + 38, 4) >> 16 & 0xF000;
    if (type != 0 && type != 0x8000) return no("link or folder entry");
    if (Get(e + 38, 4) & 0x10) return no("folder entry");
    if (Get(e + 34, 2) != 0 || (n.method != 0 && n.method != 8) || (n.method == 0 && n.packed != n.size)) return no("unsupported compression");
    if (n.size == 0 || n.size > n.Most()) return no("invalid file size");
    if ((sum += n.size) > kMostUnpacked) return no("too big");
    entries.push_back(n);
    p += 46 + name + extra + comment;
  }
  if (p != listSize) return no("damaged file list");
  bool voices = false;
  for (auto const& n : entries) voices |= n.which < 0;
  for (auto const& k : kInside)
    if ((k.must || (voices && k.name == std::string_view(kShipped))) && !names.count(k.name)) return no("unexpected set of files");

  std::sort(entries.begin(), entries.end(), [](Entry const& a, Entry const& b) { return a.at < b.at; });
  uint64_t free = 0;
  for (auto& n : entries) {
    unsigned char h[30];
    char name[160];
    size_t len = n.name.size();
    if (n.at < free || n.at + sizeof h > listAt || !in.Read(n.at, h, sizeof h) || Get(h, 4) != 0x04034b50) return no("damaged");
    if (len > sizeof name || Get(h + 26, 2) != len || !in.Read(n.at + sizeof h, name, len) || std::memcmp(name, n.name.data(), len) != 0) return no("mismatched file names");
    if (Get(h + 8, 2) != n.method) return no("damaged");
    n.at += sizeof h + len + Get(h + 28, 2);
    free = n.at + n.packed;
    if (free > listAt) return no("damaged");
  }

  std::map<std::string, Clip> clips, listed;
  for (auto const& n : entries) {
    if (n.which >= 0 && !kInside[n.which].out) continue;
    if (!go()) return why = kStopped, false;
    bool list = n.which >= 0 && n.name == kShipped, voice = n.which < 0;
    std::string place = voice ? kVoices + n.clip : list ? std::string(kVoices) + kShipped : n.name;
    if (voice) clips[n.clip] = {n.size, n.crc};
    if (voice || list || n.name == kArt) copies.insert({n.name, place});
    if ((voice || list) && !MakeFolder(std::filesystem::path(folder + place).parent_path().string())) return why = "voices folder not available", false;
    Out out(folder + place);
    std::vector<unsigned char> from(65536), to(65536);
    z_stream z{};
    if (n.method == 8 && inflateInit2(&z, -MAX_WBITS) != Z_OK) return no("decompression setup failed");
    uint64_t left = n.packed, at = n.at, made = 0;
    uLong crc = crc32(0, nullptr, 0);
    bool ok = true, ended = n.method == 0;
    while (ok && left > 0) {
      size_t take = (size_t)std::min<uint64_t>(left, from.size());
      ok = in.Read(at, from.data(), take);
      at += take, left -= take;
      if (!ok) break;
      if (n.method == 0) {
        crc = crc32(crc, from.data(), (uInt)take), made += take;
        ok = out.Write(reinterpret_cast<char*>(from.data()), take);
        continue;
      }
      z.next_in = from.data(), z.avail_in = (uInt)take;
      while (ok && !ended && (z.avail_in > 0 || z.avail_out == 0)) {
        z.next_out = to.data(), z.avail_out = (uInt)to.size();
        int r = inflate(&z, Z_NO_FLUSH);
        size_t got = to.size() - z.avail_out;
        made += got;
        crc = crc32(crc, to.data(), (uInt)got);
        ok = (r == Z_OK || r == Z_STREAM_END || r == Z_BUF_ERROR) && made <= n.size && out.Write(reinterpret_cast<char*>(to.data()), got);
        ended = r == Z_STREAM_END;
        if (r == Z_BUF_ERROR && got == 0) break;
      }
      if (ended && (z.avail_in > 0 || left > 0)) ok = false;
    }
    if (n.method == 8) inflateEnd(&z);
    if (!out.why.empty()) return why = out.why, false;
    if (!ok || !ended || made != n.size || crc != n.crc) return no("damaged file content");
    if (!out.Done()) return why = out.why, false;
  }
  if (voices && (!ReadShipped(folder + kVoices + kShipped, listed) || listed != clips)) return no("voice list mismatch");
  return true;
}

inline bool RightManifest(std::string const& path, Version const& version, Version const& game, std::set<std::pair<std::string, std::string>> const& copies, std::string& why) {
  std::string text;
  auto no = [&](char const* w) { return why = std::string("the mod file is refused: ") + w, false; };
  if (!ReadAll(path, 1u << 20, text)) return no("mod.json not readable");
  rapidjson::Document d;
  d.Parse<rapidjson::kParseIterativeFlag>(text.data(), text.size());
  if (d.HasParseError() || !d.IsObject()) return no("mod.json is damaged");
  auto is = [&](char const* k, std::string_view v) { return d.HasMember(k) && d[k].IsString() && std::string_view(d[k].GetString(), d[k].GetStringLength()) == v; };
  auto textOf = [&](char const* k) { return d.HasMember(k) && d[k].IsString() ? std::string_view(d[k].GetString(), d[k].GetStringLength()) : std::string_view(); };
  auto empty = [&](char const* k) { return !d.HasMember(k) || (d[k].IsArray() && d[k].Empty()); };
  if (!is("id", "PalSaber") || !is("modloader", "Scotland2") || !is("packageId", "com.beatgames.beatsaber")) return no("not the PalSaber mod");
  auto v = Version::Parse(textOf("version")), g = Version::OfGame(textOf("packageVersion"));
  if (!v || !(*v == version)) return no("version mismatch");
  if (!g || !(*g == game)) return no("for another game version");
  if (!empty("modFiles") || !empty("libraryFiles")) return no("unsupported file entries");
  auto one = [&](char const* k) { return d.HasMember(k) && d[k].IsArray() && d[k].Size() == 1; };
  if (!one("lateModFiles") || !d["lateModFiles"][0].IsString() || std::string_view(d["lateModFiles"][0].GetString()) != kLib) return no("not the PalSaber mod");
  if (!d.HasMember("fileCopies") || !d["fileCopies"].IsArray() || d["fileCopies"].Size() != copies.size()) return no("unsupported file entries");
  std::set<std::pair<std::string, std::string>> said;
  for (auto const& c : d["fileCopies"].GetArray()) {
    if (!c.IsObject() || !c.HasMember("name") || !c["name"].IsString() || !c.HasMember("destination") || !c["destination"].IsString()) return no("unsupported file entries");
    std::string to = c["destination"].GetString();
    size_t at = to.find(kPlace);
    if (at == std::string::npos) return no("unsupported file entries");
    said.insert({c["name"].GetString(), to.substr(at + std::strlen(kPlace))});
  }
  if (said != copies) return no("unsupported file entries");
  return true;
}

struct Wants {
  std::set<std::string> libraries, functions;
};
inline bool Needs(std::string const& path, Wants& out) {
  using detail::Get;
  detail::File in(path);
  unsigned char h[64];
  if (!in.Read(0, h, sizeof h) || std::memcmp(h, "\x7f" "ELF\2\1", 6) != 0 || Get(h + 16, 2) != 3 || Get(h + 18, 2) != 183) return false;
  auto get8 = [](unsigned char const* p) { return (uint64_t)Get(p + 4, 4) << 32 | Get(p, 4); };
  uint64_t at = get8(h + 32);
  uint32_t size = Get(h + 54, 2), n = Get(h + 56, 2);
  if (size != 56 || n == 0 || n > 64 || at > (1u << 20)) return false;
  struct Part {
    uint32_t type;
    uint64_t offset, address, bytes;
  };
  std::vector<Part> parts;
  for (uint32_t i = 0; i < n; i++) {
    unsigned char p[56];
    if (!in.Read(at + i * 56, p, sizeof p)) return false;
    parts.push_back({Get(p, 4), get8(p + 8), get8(p + 16), get8(p + 32)});
  }
  std::vector<uint64_t> names;
  uint64_t strings = 0, stringsSize = 0, symbols = 0, hash = 0, gnuHash = 0;
  for (auto const& d : parts) {
    if (d.type != 2) continue;
    if (d.bytes > (1u << 16) || d.offset > (512ull << 20)) return false;
    std::vector<unsigned char> dyn(d.bytes);
    if (!in.Read(d.offset, dyn.data(), dyn.size())) return false;
    for (size_t k = 0; k + 16 <= dyn.size(); k += 16) {
      uint64_t tag = get8(&dyn[k]), v = get8(&dyn[k + 8]);
      if (tag == 0) break;
      if (tag == 1) names.push_back(v);
      if (tag == 5) strings = v;
      if (tag == 10) stringsSize = v;
      if (tag == 6) symbols = v;
      if (tag == 4) hash = v;
      if (tag == 0x6ffffef5) gnuHash = v;
    }
  }
  if (!strings || !stringsSize || stringsSize > (32u << 20)) return false;
  auto place = [&](uint64_t address) -> uint64_t {
    for (auto const& p : parts)
      if (p.type == 1 && address >= p.address && address - p.address < p.bytes) return p.offset + (address - p.address);
    return 0;
  };
  uint64_t const where = place(strings);
  if (!where || where > (512ull << 20)) return false;
  std::string text(stringsSize, '\0');
  if (!in.Read(where, text.data(), text.size())) return false;
  text += '\0';
  for (uint64_t v : names) {
    if (v >= stringsSize) return false;
    out.libraries.insert(text.c_str() + v);
  }
  uint32_t count = 0;
  unsigned char w[16];
  if (hash) {
    if (!place(hash) || !in.Read(place(hash), w, 8)) return false;
    count = Get(w + 4, 4);
  } else {
    uint64_t const g = gnuHash ? place(gnuHash) : 0;
    if (!g || !in.Read(g, w, 16)) return false;
    uint32_t const buckets = Get(w, 4), first = Get(w + 4, 4), bloom = Get(w + 8, 4);
    if (buckets == 0 || buckets > (1u << 20) || bloom > (1u << 20) || first > (1u << 20)) return false;
    uint64_t const from = g + 16 + (uint64_t)bloom * 8, chain = from + (uint64_t)buckets * 4;
    std::vector<unsigned char> b((size_t)buckets * 4);
    if (!in.Read(from, b.data(), b.size())) return false;
    uint32_t most = 0;
    for (uint32_t i = 0; i < buckets; i++) most = std::max(most, Get(&b[(size_t)i * 4], 4));
    count = first;
    if (most >= first)
      for (count = most;; count++) {
        if (count > (1u << 20) || !in.Read(chain + (uint64_t)(count - first) * 4, w, 4)) return false;
        if (Get(w, 4) & 1) break;
      }
    count += most >= first;
  }
  if (count > (1u << 20) || (count && (!symbols || !place(symbols)))) return false;
  std::vector<unsigned char> all((size_t)count * 24);
  if (count && !in.Read(place(symbols), all.data(), all.size())) return false;
  int entries = 0;
  for (uint32_t i = 1; i < count; i++) {
    unsigned char const* y = &all[(size_t)i * 24];
    uint32_t name = Get(y, 4), bind = y[4] >> 4, section = Get(y + 6, 2);
    if (name >= stringsSize) return false;
    if (section != 0) entries += text.c_str() + name == std::string_view("setup") || text.c_str() + name == std::string_view("late_load");
    if (section != 0 || bind != 1) continue;
    out.functions.insert(text.c_str() + name);
  }
  return entries == 2;
}
}
