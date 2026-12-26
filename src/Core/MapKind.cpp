#include "Core/MapKind.hpp"

#include <initializer_list>
#include <set>
#include <string_view>

#include "Utils/SafeJson.hpp"
#include "beatsaber-hook/shared/rapidjson/include/rapidjson/document.h"

namespace PalSaber::MapKind {
namespace {
using Value = rapidjson::Value;
std::string_view Str(Value const& v) { return {v.GetString(), v.GetStringLength()}; }
bool In(std::string_view s, std::initializer_list<std::string_view> list) {
  for (auto x : list)
    if (x == s) return true;
  return false;
}
Value const* Get(Value const& o, std::initializer_list<char const*> names) {
  if (!o.IsObject()) return nullptr;
  for (auto n : names)
    if (auto it = o.FindMember(n); it != o.MemberEnd()) return &it->value;
  return nullptr;
}
bool Parse(std::string const& json, rapidjson::Document& d) {
  return SafeJson::Parse<rapidjson::kParseNanAndInfFlag | rapidjson::kParseStopWhenDoneFlag>(d, json) && d.IsObject();
}
std::string Short(std::string_view s) {
  std::string out(s.substr(0, 40));
  for (char& c : out)
    if (c < ' ' || c > '~') c = '?';
  return s.size() > out.size() ? out + "..." : out;
}
bool ListsGeometryMod(Value const* list) {
  if (!list || !list->IsArray()) return false;
  for (auto const& m : list->GetArray())
    if (m.IsString() && In(Str(m), {"Noodle Extensions", "Mapping Extensions"})) return true;
  return false;
}
void AddTracks(Value const* v, std::set<std::string_view>& out) {
  if (!v) return;
  if (v->IsString()) out.insert(Str(*v));
  else if (v->IsArray())
    for (auto const& t : v->GetArray())
      if (t.IsString()) out.insert(Str(t));
}
bool OnlyColour(Value const& animation) {
  if (!animation.IsObject()) return false;
  for (auto const& m : animation.GetObject())
    if (!In(Str(m.name), {"color", "_color"})) return false;
  return true;
}
}

bool PlainName(std::string_view name) {
  if (name.empty() || name.size() > 255 || name == "." || name == "..") return false;
  for (char c : name)
    if (c == '/' || c == '\\' || (unsigned char)c < ' ') return false;
  return true;
}

bool Crowded(std::vector<float> const& times, float window, size_t most) {
  for (size_t i = most; i < times.size(); i++)
    if (times[i] - times[i - most] < window) return true;
  return false;
}

bool ReadInfo(std::string const& infoJson, std::string const& characteristic, int difficulty, Difficulty& out) {
  static constexpr std::string_view kNames[] = {"Easy", "Normal", "Hard", "Expert", "ExpertPlus"};
  rapidjson::Document d;
  if (difficulty < 0 || difficulty > 4 || !Parse(infoJson, d)) return false;
  auto take = [&](Value const& diff, std::initializer_list<char const*> file) {
    auto f = Get(diff, file);
    if (!f || !f->IsString()) return false;
    out.file = PlainName(Str(*f)) ? std::string(Str(*f)) : "";
    if (auto custom = Get(diff, {"_customData", "customData"})) {
      out.required = ListsGeometryMod(Get(*custom, {"_requirements", "requirements"}));
      out.suggested = ListsGeometryMod(Get(*custom, {"_suggestions", "suggestions"}));
    }
    return true;
  };
  auto named = [&](Value const* v) { return v && v->IsString() && Str(*v) == kNames[difficulty]; };
  if (auto sets = Get(d, {"_difficultyBeatmapSets"}); sets && sets->IsArray()) {
    for (auto const& set : sets->GetArray()) {
      auto name = Get(set, {"_beatmapCharacteristicName"});
      auto maps = Get(set, {"_difficultyBeatmaps"});
      if (!name || !name->IsString() || Str(*name) != characteristic || !maps || !maps->IsArray()) continue;
      for (auto const& m : maps->GetArray())
        if (named(Get(m, {"_difficulty"}))) return take(m, {"_beatmapFilename"});
    }
  }
  if (auto maps = Get(d, {"difficultyBeatmaps"}); maps && maps->IsArray())
    for (auto const& m : maps->GetArray()) {
      auto name = Get(m, {"characteristic"});
      if (name && name->IsString() && Str(*name) == characteristic && named(Get(m, {"difficulty"})))
        return take(m, {"beatmapDataFilename"});
    }
  return false;
}

bool MovesThings(std::string const& json, std::string& why) {
  rapidjson::Document d;
  if (!Parse(json, d)) return why = "unreadable", true;
  std::set<std::string_view> tracks;
  for (auto name : {"_notes", "_obstacles", "_sliders", "colorNotes", "bombNotes", "obstacles", "sliders", "burstSliders"}) {
    auto list = Get(d, {name});
    if (!list || !list->IsArray()) continue;
    for (auto const& o : list->GetArray()) {
      auto custom = Get(o, {"_customData", "customData"});
      if (!custom || !custom->IsObject()) continue;
      for (auto const& m : custom->GetObject()) {
        auto key = Str(m.name);
        if (In(key, {"_track", "track"})) AddTracks(&m.value, tracks);
        else if (In(key, {"_animation", "animation"}) && OnlyColour(m.value)) continue;
        else if (!In(key, {"_color", "color", "_disableSpawnEffect", "disableSpawnEffect", "spawnEffect", "disableDebris"}))
          return why = std::string(name) + " with " + Short(key), true;
      }
    }
  }
  auto custom = Get(d, {"_customData", "customData"});
  if (!custom) return why = "no custom data", false;
  for (auto fake : {"fakeColorNotes", "fakeBombNotes", "fakeObstacles", "fakeBurstSliders"})
    if (auto list = Get(*custom, {fake}); list && list->IsArray() && !list->Empty()) return why = fake, true;
  auto events = Get(*custom, {"_customEvents", "customEvents"});
  if (!events || !events->IsArray()) return why = "only colours", false;
  for (auto const& e : events->GetArray()) {
    auto type = Get(e, {"_type", "t"}), data = Get(e, {"_data", "d"});
    if (!type || !type->IsString()) return why = "an event without a type", true;
    auto t = Str(*type);
    if (In(t, {"AnimateComponent", "AssignFogTrack"})) continue;
    if (!In(t, {"AnimateTrack", "AssignPathAnimation", "AssignTrackParent"})) return why = Short(t), true;
    if (!data || !data->IsObject()) continue;
    std::set<std::string_view> used;
    AddTracks(Get(*data, {"_track", "track"}), used);
    AddTracks(Get(*data, {"_childrenTracks", "childrenTracks"}), used);
    AddTracks(Get(*data, {"_parentTrack", "parentTrack"}), used);
    bool onNotes = false, moves = t == "AssignTrackParent";
    for (auto u : used) onNotes = onNotes || tracks.count(u);
    for (auto const& m : data->GetObject())
      if (!In(Str(m.name), {"_track", "track", "_duration", "duration", "_easing", "easing", "repeat", "_color", "color"}))
        moves = true;
    if (onNotes && moves) return why = std::string(t) + " on a note or wall track", true;
  }
  return why = "only colours and scenery", false;
}
}
