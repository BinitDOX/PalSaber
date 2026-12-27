#include "Core/Lines.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>

#include "Core/Characters.hpp"
#include "Npc/VoiceLines.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

namespace PalSaber::Lines {
namespace {
struct File {
  char const* who;
  char const* text;
};
constexpr File kFiles[] = {
    {"",
#include "Lines/base.lines"
    },
    {"miku",
#include "Lines/miku.lines"
    },
    {"kirito",
#include "Lines/kirito.lines"
    },
};
constexpr int kCount = sizeof(kFiles) / sizeof(kFiles[0]);

std::vector<std::string> errors;
std::vector<Entry> files[kCount];
bool read = false;
int own = 0;

std::string_view Trim(std::string_view s) {
  while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
  return s;
}
std::string_view Word(std::string_view& s) {
  s = Trim(s);
  size_t n = std::min(s.find(' '), s.size());
  auto w = s.substr(0, n);
  s = Trim(s.substr(n));
  return w;
}
bool ClipOf(std::string_view name, Clip& out) {
  size_t dot = name.find('.');
  out = {};
  if (dot != name.npos && (out.take = std::atoi(std::string(name.substr(dot + 1)).c_str())) < 1) return false;
  Voice::Sound s;
  if (!Voice::Parse(std::string(name.substr(0, dot)), s)) return false;
  return out.sound = (int)s, true;
}

void Read(int f) {
  auto wrong = [&](int line, std::string const& what) { errors.push_back((f ? kFiles[f].who : "base") + (".lines:" + std::to_string(line)) + ": " + what); };
  auto& out = files[f];
  std::string_view rest = kFiles[f].text;
  for (int n = 1; !rest.empty(); n++) {
    size_t end = std::min(rest.find('\n'), rest.size());
    auto row = Trim(rest.substr(0, end));
    rest.remove_prefix(std::min(end + 1, rest.size()));
    if (row.empty() || row[0] == '#') continue;
    if (row[0] == '[') {
      size_t close = row.find(']');
      if (close == row.npos) {
        wrong(n, "no ]");
        continue;
      }
      Entry e;
      e.key = row.substr(1, close - 1);
      if (std::any_of(out.begin(), out.end(), [&](Entry const& o) { return o.key == e.key; })) wrong(n, e.key + " is defined twice");
      for (auto more = row.substr(close + 1); !(more = Trim(more)).empty();) {
        auto w = Word(more);
        if (w == "any") e.any = true;
        else if (w.substr(0, 6) == "first=")
          for (w.remove_prefix(6); !w.empty();) {
            size_t to = std::min(w.find('>'), w.size());
            Clip s;
            if (!ClipOf(w.substr(0, to), s)) wrong(n, "unknown sound " + std::string(w.substr(0, to)));
            else e.first.push_back(s);
            w.remove_prefix(std::min(to + 1, w.size()));
          }
        else wrong(n, "unknown option " + std::string(w));
      }
      out.push_back(std::move(e));
      continue;
    }
    size_t bar = row.find('|');
    if (bar == row.npos || out.empty()) {
      wrong(n, "neither a key nor \"clip | words\"");
      continue;
    }
    Entry::Line l;
    l.text = Trim(row.substr(bar + 1));
    auto left = row.substr(0, bar);
    auto clip = Word(left);
    if (!clip.empty() && clip[0] >= '1' && clip[0] <= '9') l.weight = std::atoi(std::string(clip).c_str()), clip = Word(left);
    if (!clip.empty() && clip.back() == '!') l.always = true, clip.remove_suffix(1);
    if (clip == "joy") l.clip.sound = (int)Voice::Sound::Yay, l.small = true;
    else if (clip != "-" && !ClipOf(clip, l.clip)) wrong(n, "unknown sound \"" + std::string(clip) + "\"");
    if (l.text.empty() || !left.empty()) wrong(n, "neither a key nor \"clip | words\"");
    out.back().lines.push_back(std::move(l));
  }
  for (auto const& e : out)
    if (e.lines.empty()) wrong(0, e.key + " has no lines");
}
void ReadAll() {
  if (read) return;
  read = true;
  for (int f = 0; f < kCount; f++) Read(f);
  for (int f = 1; f < kCount; f++)
    for (auto const& e : files[f])
      if (std::none_of(files[0].begin(), files[0].end(), [&](Entry const& b) { return b.key == e.key; }))
        errors.push_back(std::string(kFiles[f].who) + ".lines: " + e.key + " has no neutral lines in base.lines");
  for (auto const& e : errors) WARN("Lines: {}", e);
}
Entry* Find(std::string_view key) {
  ReadAll();
  for (int f : {own, 0})
    for (auto& e : files[f])
      if (e.key == key && !e.lines.empty()) return &e;
  return nullptr;
}
int Choose(Entry& e) {
  int n = (int)e.lines.size(), sum = 0;
  bool fresh = !e.any && n > 1 && e.last >= 0;
  for (int i = 0; i < n; i++)
    if (!fresh || i != e.last) sum += e.lines[i].weight;
  int r = Rng::RangeInt(0, sum - 1);
  for (int i = 0; i < n; i++)
    if ((!fresh || i != e.last) && (r -= e.lines[i].weight) < 0) return e.last = i;
  return e.last = 0;
}
}

void SetCharacter(std::string const& model) {
  std::string who = Characters::For(model).also, low = Voice::Lower(model);
  own = 0;
  for (int f = 1; f < kCount; f++)
    if (who == kFiles[f].who || (who.empty() && low.find(kFiles[f].who) != low.npos)) own = f;
  ReadAll();
}
bool Has(std::string_view key) { return Find(key) != nullptr; }
bool Next(std::string_view key, Said& out, Vars const& vars) {
  auto e = Find(key);
  if (!e) return WARN("Lines: key \"{}\" not found", std::string(key)), false;
  auto const& l = e->lines[Choose(*e)];
  out = {l.text, l.clip, l.small, l.always, e->first};
  for (size_t at = 0; (at = out.text.find('{', at)) != std::string::npos;) {
    size_t close = out.text.find('}', at);
    if (close == std::string::npos) break;
    std::string name = out.text.substr(at + 1, close - at - 1);
    bool capital = std::isupper((unsigned char)name[0]);
    if (capital) name[0] = (char)std::tolower((unsigned char)name[0]);
    auto v = std::find_if(vars.begin(), vars.end(), [&](auto const& x) { return x.first == name || (x.first[0] == '@' && x.first.substr(1) == name); });
    if (v == vars.end()) {
      WARN("Lines: \"{}\": value for {} missing", std::string(key), name);
      at = close + 1;
      continue;
    }
    std::string with = v->second;
    if (Said s; v->first[0] == '@' && Next(v->second, s, vars)) with = s.text;
    if (capital && !with.empty()) with[0] = (char)std::toupper((unsigned char)with[0]);
    out.text.replace(at, close + 1 - at, with);
    at += with.size();
  }
  return true;
}
bool OfClip(int sound, int take, std::string& out) {
  if (sound < 0 || sound >= Voice::kSounds) return false;
  auto e = Find(std::string("clip.") + Voice::kInfo[sound].name);
  if (!e) return false;
  Entry::Line const* best = nullptr;
  for (auto const& l : e->lines)
    if (l.clip.take == take || (!best && !l.clip.take)) best = &l;
  if (!best) best = &e->lines[0];
  return out = best->text, true;
}
bool OwnClips() {
  ReadAll();
  return own && std::any_of(files[own].begin(), files[own].end(), [](Entry const& e) { return e.key.rfind("clip.", 0) == 0; });
}
std::vector<Entry> const& All(std::string_view who) {
  ReadAll();
  for (int f = 0; f < kCount; f++)
    if (who == kFiles[f].who) return files[f];
  return files[0];
}
std::vector<std::string> const& Errors() { return ReadAll(), errors; }
}
