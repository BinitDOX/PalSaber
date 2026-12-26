#include "Core/Paths.hpp"
#include "Core/SongTags.hpp"

#include "Core/Characters.hpp"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>

#include "beatsaber-hook/shared/rapidjson/include/rapidjson/document.h"
#include "Utils/ReadFile.hpp"
#include "Utils/SafeJson.hpp"
#include "logging.hpp"

namespace PalSaber::SongTags {
namespace {

constexpr char const* kVocaloid = R"json({"voice": "high", "colour": "#39c5bb", "songs": [
  {"tag": "miku", "match": ["miku", "初音", "ミク", "hatsune"], "sing": 0.85},
  {"tag": "vocaloid", "match": ["vocaloid", "ボカロ", "ボーカロイド", "project sekai", "プロセカ", "project diva", "kagamine", "鏡音", "megurine", "巡音", "=gumi", "teto", "重音",
    "v flower", "可不", "feat. rin", "ft. rin", "feat. len", "ft. len", "feat. luka", "ft. luka", "feat. kaito", "ft. kaito", "feat. meiko", "ft. meiko",
    "feat. ia", "ft. ia", "feat. gumi", "ft. gumi", "feat. kafu", "ft. kafu", "feat. flower", "ft. flower", "rin & len", "rin and len", "deco*27", "=giga", "giga-p", "pinocchiop", "ピノキオピー",
    "kikuo", "wowaka", "supercell", "livetune", "mitchie m", "=hachi", "ハチ", "cosmo@", "暴走p", "40mp", "=neru", "syudou", "kanaria", "maretu"], "sing": 0.7}]})json";

constexpr char const* kSao = R"json({"voice": "low", "colour": "#4a78ff", "songs": [
  {"tag": "sao", "match": ["sword art online", "ソードアート", "=sao", "kirito", "キリト", "桐ヶ谷", "alicization", "アリシゼーション", "aincrad", "アインクラッド"], "sing": 0.8}]})json";

char const* BuiltIn(std::string_view list) { return list == "vocaloid" ? kVocaloid : list == "sao" ? kSao : nullptr; }

bool WordChar(std::string const& s, size_t i) { return i < s.size() && (std::isalnum((unsigned char)s[i]) || (unsigned char)s[i] >= 0x80); }

bool Has(std::string const& text, std::string const& word) {
  if (word.empty()) return false;
  if (word[0] != '=') return text.find(word) != std::string::npos;
  std::string_view w(word.data() + 1, word.size() - 1);
  if (w.empty()) return false;
  for (size_t at = text.find(w); at != std::string::npos; at = text.find(w, at + 1))
    if ((at == 0 || !WordChar(text, at - 1)) && !WordChar(text, at + w.size())) return true;
  return false;
}
}

std::string Plain(std::string const& in) {
  std::string out;
  out.reserve(in.size());
  for (size_t i = 0; i < in.size(); i++) {
    unsigned char c = in[i];
    if (c == 0xEF && i + 2 < in.size() && ((unsigned char)in[i + 1] == 0xBC || (unsigned char)in[i + 1] == 0xBD)) {
      int code = 0xF000 + (((unsigned char)in[i + 1] & 0x3F) << 6) + ((unsigned char)in[i + 2] & 0x3F);
      if (code >= 0xFF01 && code <= 0xFF5E) {
        out += (char)std::tolower(code - 0xFEE0);
        i += 2;
        continue;
      }
    }
    if (c == 0xE3 && i + 2 < in.size() && (unsigned char)in[i + 1] == 0x80 && (unsigned char)in[i + 2] == 0x80) {
      out += ' ';
      i += 2;
      continue;
    }
    out += c < 0x80 ? (char)std::tolower(c) : (char)c;
  }
  return out;
}

bool Parse(std::string const& json, Character& out) {
  rapidjson::Document d;
  SafeJson::Parse(d, json);
  if (d.HasParseError() || !d.IsObject()) return false;
  Character c;
  if (auto v = d.FindMember("voice"); v != d.MemberEnd() && v->value.IsString()) {
    std::string s = v->value.GetString();
    c.voice = s == "high" ? 1 : s == "low" ? -1 : 0;
  }
  if (auto v = d.FindMember("colour"); v != d.MemberEnd() && v->value.IsString() && v->value.GetStringLength() == 7) {
    long rgb = std::strtol(v->value.GetString() + 1, nullptr, 16);
    for (int i = 0; i < 3; i++) c.colour[i] = ((rgb >> (16 - 8 * i)) & 255) / 255.0f;
  }
  if (auto v = d.FindMember("songs"); v != d.MemberEnd() && v->value.IsArray())
    for (auto& s : v->value.GetArray()) {
      if (!s.IsObject()) continue;
      Tag t;
      if (auto m = s.FindMember("tag"); m != s.MemberEnd() && m->value.IsString()) t.name = m->value.GetString();
      if (auto m = s.FindMember("dance"); m != s.MemberEnd() && m->value.IsString()) t.dance = m->value.GetString();
      if (auto m = s.FindMember("sing"); m != s.MemberEnd() && m->value.IsNumber()) t.sing = std::clamp((float)m->value.GetDouble(), 0.0f, 1.0f);
      if (auto m = s.FindMember("match"); m != s.MemberEnd() && m->value.IsArray())
        for (auto& w : m->value.GetArray())
          if (w.IsString() && w.GetStringLength() > 0) t.match.push_back(Plain(w.GetString()));
      if (!t.match.empty()) c.tags.push_back(std::move(t));
    }
  out = std::move(c);
  return true;
}

Character const& Of(std::string const& name) {
  static std::map<std::string, Character> known;
  if (auto it = known.find(name); it != known.end()) return it->second;
  Character c;
  std::string from = "nothing";
  if (auto list = BuiltIn(Characters::For(name).songs)) Parse(list, c), from = "built in";
  if (std::string text; ReadUpTo(Paths::Assets() + "songs/" + name + ".json", 4u << 20, text) == Read::Ok) {
    if (Parse(text, c)) from = "the file on the headset";
    else WARN("SongTags: {}.json invalid: ignored", name);
  }
  return known[name] = std::move(c);
}

Tag const* Find(Character const& c, std::string const& title, std::string const& subtitle, std::string const& artist) {
  std::string text = Plain(title) + "\n" + Plain(subtitle) + "\n" + Plain(artist);
  for (auto& t : c.tags)
    for (auto& w : t.match)
      if (Has(text, w)) return &t;
  return nullptr;
}
}
