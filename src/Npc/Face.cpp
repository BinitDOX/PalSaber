#include "Core/Paths.hpp"
#include "Npc/Face.hpp"
#include "Npc/FaceModels.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <set>
#include <sstream>

#include "UnityEngine/Mesh.hpp"
#include "Utils/Rng.hpp"
#include "beatsaber-hook/shared/rapidjson/include/rapidjson/document.h"
#include "Utils/ReadFile.hpp"
#include "Utils/SafeJson.hpp"
#include "logging.hpp"

namespace PalSaber {
using Fam = Face::Fam;
using Region = Face::Region;

namespace {

std::string Lower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
  return s;
}
bool HasAny(std::string const& lower, std::initializer_list<char const*> keys) {
  for (auto k : keys)
    if (lower.find(k) != std::string::npos) return true;
  return false;
}
bool IsAny(std::string const& s, std::initializer_list<char const*> keys) {
  for (auto k : keys)
    if (s == k) return true;
  return false;
}

constexpr uint32_t Bit(Region r) { return 1u << (uint32_t)r; }
constexpr uint32_t kB = Bit(Region::Brows), kE = Bit(Region::Eyes), kM = Bit(Region::Mouth), kC = Bit(Region::Cheeks),
                   kT = Bit(Region::Tears), kW = Bit(Region::Whole), kAny = kB | kE | kM | kC | kT | kW;

char const* FamName(Fam f) {
  static char const* const names[] = {"joy",    "angry", "sad",     "surprised", "relaxed", "wink",    "halflidded",
                                      "mouth-open", "shy", "scared", "smug",     "disgust", "sleepy",  "serious",
                                      "brows-up", "brows-down", "tears", "cry",   "blush",   "quirk",   "extra"};
  return (size_t)f < sizeof(names) / sizeof(names[0]) ? names[(size_t)f] : "?";
}
char const* RegionName(Region r) {
  static char const* const names[] = {"brows", "eyes", "mouth", "cheeks", "tears", "whole"};
  return (size_t)r < 6 ? names[(size_t)r] : "?";
}
bool ParseFam(std::string const& s, Fam& out) {
  std::string l = Lower(s);
  if (l == "halflidded" || l == "half-lidded") return out = Fam::HalfLidded, true;
  if (l == "mouth-open" || l == "openmouth" || l == "yawn") return out = Fam::OpenMouth, true;
  if (l == "brows-up" || l == "browup") return out = Fam::BrowUp, true;
  if (l == "brows-down" || l == "browdown") return out = Fam::BrowDown, true;
  if (l == "disgusted") return out = Fam::Disgust, true;
  for (int f = 0; f < (int)Fam::Count; f++)
    if (l == FamName((Fam)f)) return out = (Fam)f, true;
  return false;
}
bool ParseRegion(std::string const& s, Region& out) {
  std::string l = Lower(s);
  for (int r = 0; r < (int)Region::Count; r++)
    if (l == RegionName((Region)r)) return out = (Region)r, true;
  return false;
}

struct Class {
  bool ignore = false;
  bool technical = false;
  Fam fam = Fam::Quirk;
  Region region = Region::Whole;
  bool sided = false;
};

Class Classify(std::string const& name) {
  Class c;
  std::string l = Lower(name);
  std::string base = l;
  if (auto dot = base.rfind('.'); dot != std::string::npos && dot + 4 == base.size() &&
                                  std::isdigit((unsigned char)base[dot + 1]))
    base = base.substr(0, dot);
  auto ignore = [&] {
    c.ignore = true;
    return c;
  };
  if (HasAny(l, {"blink", "まばたき", "eye_close", "eyeclose", "eyes_closed", "eyesclosed"}) && !HasAny(l, {"happy", "smile", "笑"}))
    return ignore();
  {
    int axis;
    float sign;
    if (ParseEyeLookShape(name, axis, sign)) return ignore();
  }
  c.sided = HasAny(l, {"left", "right", "左", "右"}) ||
            (base.size() > 2 && (base.ends_with("_l") || base.ends_with("_r") || base.ends_with(" l") || base.ends_with(" r")));
  bool notBlush = HasAny(l, {"off", "hide", "none", "noblush", "no_blush", "no blush", "笑", "smile"});
  if (!notBlush && (HasAny(l, {"blush", "照れ", "赤面", "てれ", "頬染", "ほほ染", "cheek_red"}) || l == "tere" || l == "hoho")) {
    c.fam = Fam::Blush, c.region = Region::Cheeks;
    return c;
  }
  if (HasAny(l, {"tear", "涙", "namida", "なみだ"}) && !HasAny(l, {"hide", "off", "none"})) {
    c.fam = Fam::Tears, c.region = Region::Tears;
    return c;
  }
  if (HasAny(l, {"cry", "泣"})) {
    c.fam = Fam::Cry, c.region = Region::Whole;
    return c;
  }
  if (IsAny(l, {"あ", "お", "ah", "oh", "a", "o", "mouth_a"})) {
    c.fam = Fam::OpenMouth, c.region = Region::Mouth;
    return c;
  }
  if (IsAny(l, {"い", "う", "え", "e", "ch", "u", "i", "ah ah", "ワ", "▲"})) return ignore();
  if (HasAny(l, {"vrc.v_", "viseme", "歯", "teeth", "tongue", "舌", "mouth_"})) return ignore();
  if (IsAny(base, {"u", "u e e", "△", "∧", "mouth wo upper", "ki the", "call b", "grow ー", "well ~"})) return ignore();
  if (HasAny(l, {"big mouth"})) return ignore();
  if (base == "瞳小") {
    c.fam = Fam::Scared, c.region = Region::Eyes;
    return c;
  }
  if (HasAny(l, {"hide", "none", "highlight", "iris", "fcl_ha_", "body", "toe", "breast", "glss", "light", "nose",
                 "line", "pupil", "瞳"})) {
    c.technical = true;
    return ignore();
  }

  bool brows = HasAny(l, {"brow", "眉", "まゆ", "fcl_brw"}) ||
               IsAny(base, {"真面目", "困る", "にこり", "怒り", "上", "下", "serious", "troubled", "sadness", "cheerful",
                            "anger", "up", "up2", "down", "lower", "mad left", "mad right"});
  bool eyesR = HasAny(l, {"eye", "目", "fcl_eye", "wink", "ウィンク", "じと", "jitome", "まぶた", "lid", "はぅ", "キリッ",
                          "ｷﾘｯ", "コッチミンナ", "なごみ", "びっくり", "笑い", "happy blink", "blink happy"});
  bool mouth = HasAny(l, {"mouth", "口", "fcl_mth", "lip", "にやり", "grin", "smirk", "ω", "laugh"});
  c.region = brows ? Region::Brows : eyesR ? Region::Eyes : mouth ? Region::Mouth : Region::Whole;
  if (HasAny(l, {"fcl_all_"})) c.region = Region::Whole;

  if (HasAny(l, {"wink", "ウィンク"})) c.fam = Fam::Wink;
  else if (HasAny(l, {"shy", "恥", "はずかし", "コッチミンナ"})) c.fam = Fam::Shy;
  else if (HasAny(l, {"fear", "scared", "afraid", "怯", "恐", "はぅ"})) c.fam = Fam::Scared;
  else if (HasAny(l, {"smug", "にやり", "grin", "smirk", "ドヤ", "キリッ", "ｷﾘｯ", "sly"})) c.fam = Fam::Smug;
  else if (HasAny(l, {"disgust", "嫌"})) c.fam = Fam::Disgust;
  else if (HasAny(l, {"sleep", "眠", "drows"})) c.fam = Fam::Sleepy;
  else if (HasAny(l, {"serious", "真面目"})) c.fam = Fam::Serious;
  else if (IsAny(base, {"上", "up", "up2"}) || HasAny(l, {"brow_up", "browup", "brows up", "眉上", "browinnerup"}))
    c.fam = Fam::BrowUp;
  else if (IsAny(base, {"下", "down", "lower"}) || HasAny(l, {"brow_down", "browdown", "brows down", "眉下"}))
    c.fam = Fam::BrowDown;
  else if (HasAny(l, {"joy", "smile", "happy", "にこり", "にっこり", "笑", "cheerful", "laugh", "口角上げ"}) || l == "fun" ||
           l.ends_with("_fun") || l.ends_with(" fun") || HasAny(l, {"_fun_", "fun_"}))
    c.fam = Fam::Joy;
  else if (HasAny(l, {"anger", "angry", "怒", "mad"})) c.fam = Fam::Angry;
  else if (HasAny(l, {"sad", "sorrow", "worry", "困", "悲", "troubled", "口角下げ"})) c.fam = Fam::Sad;
  else if (HasAny(l, {"surpris", "shock", "びっくり", "驚"})) c.fam = Fam::Surprised;
  else if (HasAny(l, {"relax", "calm", "なごみ"})) c.fam = Fam::Relaxed;
  else if (HasAny(l, {"じと", "jitome", "half"})) c.fam = Fam::HalfLidded;
  if (c.fam == Fam::Wink) c.region = Region::Eyes;
  return c;
}

struct Part {
  std::array<Fam, 3> alts;
  int n;
  uint32_t regions;
  float scale;
};
Part P(std::initializer_list<Fam> alts, uint32_t regions, float scale) {
  Part p{{Fam::Quirk, Fam::Quirk, Fam::Quirk}, 0, regions, scale};
  for (auto f : alts)
    if (p.n < 3) p.alts[p.n++] = f;
  return p;
}
using Option = std::vector<Part>;

std::vector<Option> RecipeFor(Expression e) {
  switch (e) {
    case Expression::Joy: return {{P({Fam::Joy}, kAny, 1)}};
    case Expression::Angry:
      return {{P({Fam::Angry}, kAny, 1)}, {P({Fam::Serious, Fam::BrowDown}, kB, 0.8f), P({Fam::HalfLidded}, kE, 0.3f)}};
    case Expression::Sad: return {{P({Fam::Sad}, kAny, 1)}};
    case Expression::Surprised: return {{P({Fam::Surprised}, kAny, 1), P({Fam::BrowUp}, kB, 0.6f)}, {P({Fam::BrowUp}, kB, 1)}};
    case Expression::Relaxed: return {{P({Fam::Relaxed}, kAny, 1)}, {P({Fam::HalfLidded}, kE, 0.35f)}};
    case Expression::Wink: return {{P({Fam::Wink}, kAny, 1), P({Fam::Joy, Fam::Smug}, kM, 0.4f)}};
    case Expression::HalfLidded: return {{P({Fam::HalfLidded}, kAny, 1)}, {P({Fam::Sleepy, Fam::Relaxed}, kE, 0.7f)}};
    case Expression::Yawn:
      return {{P({Fam::OpenMouth}, kM | kW, 1), P({Fam::HalfLidded, Fam::Sleepy, Fam::Relaxed}, kE, 0.7f),
               P({Fam::Sad, Fam::BrowUp}, kB, 0.3f)}};
    case Expression::Shy:
      return {{P({Fam::Shy}, kAny, 1), P({Fam::Blush}, kC, 0.9f), P({Fam::HalfLidded}, kE, 0.4f), P({Fam::Sad}, kB, 0.7f)},
              {P({Fam::Blush}, kC, 1), P({Fam::HalfLidded, Fam::Relaxed}, kE, 0.5f), P({Fam::Joy}, kM, 0.6f),
               P({Fam::Sad}, kB, 0.8f)},
              {P({Fam::Joy}, kM | kW, 0.6f), P({Fam::Sad}, kB, 0.8f), P({Fam::HalfLidded}, kE, 0.5f)},
              {P({Fam::Relaxed}, kAny, 0.5f)},
              {P({Fam::Joy}, kAny, 0.5f)}};
    case Expression::Scared:
      return {{P({Fam::Scared}, kAny, 1), P({Fam::Sad}, kB, 0.7f), P({Fam::Sad, Fam::Surprised}, kM, 0.4f)},
              {P({Fam::Surprised}, kE | kW, 0.8f), P({Fam::Sad}, kB, 0.9f), P({Fam::Sad, Fam::Surprised}, kM, 0.4f)},
              {P({Fam::Sad}, kAny, 0.8f)}};
    case Expression::Smug:
      return {{P({Fam::Smug}, kAny, 1), P({Fam::Joy}, kM, 0.5f), P({Fam::HalfLidded}, kE, 0.7f)},
              {P({Fam::HalfLidded}, kE, 0.8f), P({Fam::Joy}, kM, 0.7f), P({Fam::Serious, Fam::Angry}, kB, 0.4f)},
              {P({Fam::Joy}, kAny, 0.5f)}};
    case Expression::Disgusted:
      return {{P({Fam::Disgust}, kAny, 1), P({Fam::Serious, Fam::Angry}, kB, 0.5f), P({Fam::HalfLidded}, kE, 0.35f)},
              {P({Fam::Serious, Fam::Angry, Fam::BrowDown}, kB, 0.6f), P({Fam::HalfLidded}, kE, 0.45f),
               P({Fam::Sad}, kM, 0.5f)},
              {P({Fam::Angry}, kAny, 0.5f)}};
    case Expression::Sleepy:
      return {{P({Fam::Sleepy}, kAny, 1)}, {P({Fam::Relaxed, Fam::HalfLidded}, kE, 0.85f), P({Fam::Relaxed, Fam::Sad}, kB, 0.5f)},
              {P({Fam::HalfLidded}, kAny, 1)}};
    case Expression::Cry:
      return {{P({Fam::Cry}, kAny, 1), P({Fam::Tears}, kT, 1)}, {P({Fam::Sad}, kAny, 1), P({Fam::Tears}, kT, 1)}};
    case Expression::Pout:
      return {{P({Fam::Angry, Fam::Serious, Fam::BrowDown}, kB, 0.35f), P({Fam::Disgust, Fam::Sad}, kM, 0.9f), P({Fam::Sad}, kB, 0.4f)},
              {P({Fam::Sad}, kAny, 0.6f)}};
    case Expression::Scrunch:
      return {{P({Fam::Sleepy, Fam::HalfLidded, Fam::Relaxed}, kE, 0.9f), P({Fam::Angry, Fam::Serious, Fam::BrowDown}, kB, 1), P({Fam::Disgust, Fam::Sad}, kM, 0.9f)},
              {P({Fam::Disgust, Fam::Angry}, kAny, 0.8f)}};
    default: return {};
  }
}

struct MicroDef {
  std::vector<Part> parts;
  bool preferSided;
  float attack, hold, release;
};
MicroDef MicroFor(MicroKind m) {
  switch (m) {
    case MicroKind::BrowFlash: return {{P({Fam::BrowUp, Fam::Surprised}, kB, 1)}, false, 0.1f, 0.45f, 0.4f};
    case MicroKind::Twitch: return {{P({Fam::Smug, Fam::Joy}, kM, 0.7f)}, true, 0.08f, 0.3f, 0.3f};
    case MicroKind::Smirk:
      return {{P({Fam::Smug, Fam::Joy}, kM, 1), P({Fam::HalfLidded}, kE, 0.5f)}, true, 0.15f, 1.2f, 0.5f};
    case MicroKind::Frown: return {{P({Fam::Angry, Fam::Serious, Fam::BrowDown}, kB, 0.9f)}, false, 0.15f, 0.8f, 0.5f};
    case MicroKind::Squint: return {{P({Fam::HalfLidded, Fam::Relaxed}, kE, 0.6f)}, false, 0.12f, 0.7f, 0.4f};
    case MicroKind::Pout: return {{P({Fam::Disgust, Fam::Sad}, kM, 0.8f)}, false, 0.15f, 0.9f, 0.5f};
  }
  return {};
}
}

const char* ToString(Expression e) {
  switch (e) {
    case Expression::Neutral: return "neutral";
    case Expression::Joy: return "joy";
    case Expression::Angry: return "angry";
    case Expression::Sad: return "sad";
    case Expression::Surprised: return "surprised";
    case Expression::Relaxed: return "relaxed";
    case Expression::Wink: return "wink";
    case Expression::HalfLidded: return "half-lidded";
    case Expression::Yawn: return "yawn";
    case Expression::Shy: return "shy";
    case Expression::Scared: return "scared";
    case Expression::Smug: return "smug";
    case Expression::Disgusted: return "disgusted";
    case Expression::Sleepy: return "sleepy";
    case Expression::Cry: return "cry";
    case Expression::Pout: return "pout";
    case Expression::Scrunch: return "scrunch";
    case Expression::Quirk: return "quirk";
  }
  return "?";
}
bool ParseExpression(std::string const& name, Expression& out) {
  std::string l = Lower(name);
  if (l == "halflidded") return out = Expression::HalfLidded, true;
  if (l == "happy") return out = Expression::Joy, true;
  if (l == "crying") return out = Expression::Cry, true;
  if (l == "disgust") return out = Expression::Disgusted, true;
  for (int e = 0; e <= (int)Expression::Quirk; e++)
    if (l == ToString((Expression)e)) return out = (Expression)e, true;
  return false;
}
const char* ToString(MicroKind m) {
  switch (m) {
    case MicroKind::BrowFlash: return "browflash";
    case MicroKind::Twitch: return "twitch";
    case MicroKind::Smirk: return "smirk";
    case MicroKind::Frown: return "frown";
    case MicroKind::Squint: return "squint";
    case MicroKind::Pout: return "pout";
  }
  return "?";
}

void Face::Build(UnityEngine::GameObject* character) {
  shapes.clear();
  ignored.clear();
  quirks.clear();
  byFam.assign((size_t)Fam::Count, {});
  recipes.clear();
  mainE = Expression::Neutral, mainW = 0, mainC.clear();
  for (auto& ch : chans) ch = Channel{};
  micro = MicroState{};
  blushTarget = tearsTarget = 0;
  overrideNote.clear();
  bigJoy.clear(), bigJoyLeft = 0, lidClosure = 0;
  for (auto& m : microOwn) m.clear();
  ownFaces.clear(), ownMicros.clear();
  if (!character) return;
  modelKey = Lower(character->get_name());
  if (auto p = modelKey.find("(clone)"); p != std::string::npos) modelKey.erase(p);
  while (!modelKey.empty() && modelKey.back() == ' ') modelKey.pop_back();

  std::string cleared;
  for (auto smr : character->GetComponentsInChildren<UnityEngine::SkinnedMeshRenderer*>(true)) {
    auto mesh = smr->get_sharedMesh();
    if (!mesh) continue;
    int n = mesh->get_blendShapeCount();
    for (int i = 0; i < n; i++) {
      std::string name = mesh->GetBlendShapeName(i);
      Class c = Classify(name);
      if (float w = smr->GetBlendShapeWeight(i); w != 0 && !c.technical) {
        smr->SetBlendShapeWeight(i, 0);
        cleared += (cleared.empty() ? "" : ", ") + name + " " + std::to_string((int)w);
      }
      Shape s;
      s.smr = smr;
      s.index = i;
      s.name = name;
      s.fam = c.fam;
      s.region = c.region;
      s.sided = c.sided;
      (c.ignore ? ignored : shapes).push_back(std::move(s));
    }
  }
  if (!cleared.empty()) ((void)0);
  EyeSettings eyeCfg;
  if (auto own = BuiltInFaceFile(modelKey)) ApplyModelFile(own, "built-in file", eyeCfg);
  std::string path = Paths::Assets() + "faces/" + modelKey + ".json";
  std::string text;
  if (auto r = ReadUpTo(path, 4u << 20, text); r == Read::Ok) ApplyModelFile(text, path, eyeCfg);
  else if (r != Read::Missing) WARN("Face: model file ignored: {}", Why(r));
  FindLips();
  for (int i = 0; i < (int)shapes.size(); i++) {
    auto& s = shapes[i];
    bool quirk = s.fam == Fam::Quirk ? (s.region != Region::Mouth || s.name == "ω")
                                     : s.fam == Fam::Serious || s.fam == Fam::BrowUp || s.fam == Fam::BrowDown ||
                                           s.fam == Fam::Smug || s.fam == Fam::Shy ||
                                           (s.sided && s.fam != Fam::Extra && s.fam != Fam::Wink && s.fam != Fam::Blush && s.fam != Fam::Tears);
    if (quirk) quirks.push_back(i);
    if (s.closes[0] < 0) {
      float c = s.region != Region::Eyes ? 0.0f : s.fam == Fam::Wink || s.fam == Fam::Relaxed ? 1.0f : s.fam == Fam::Sleepy || s.fam == Fam::Joy ? 0.9f
                : s.fam == Fam::HalfLidded ? 0.35f : 0.0f;
      std::string l = Lower(s.name);
      bool r = l.find("right") != std::string::npos || l.find("右") != std::string::npos || l.ends_with("_r") || l.ends_with(" r");
      s.closes[0] = s.fam != Fam::Wink || !r ? c : 0;
      s.closes[1] = s.fam != Fam::Wink || r ? c : 0;
    }
    byFam[(size_t)s.fam].push_back(i);
  }
  famNames.assign((size_t)Fam::Count, 0);
  for (int f = 0; f < (int)Fam::Count; f++) {
    std::set<std::string> names;
    for (int i : byFam[f])
      if (!shapes[i].sided) names.insert(shapes[i].name);
    famNames[f] = (int)names.size();
  }
  for (int e = 0; e <= (int)Expression::Quirk; e++) recipes.push_back(Resolve((Expression)e));
  for (auto& [name, weights] : ownFaces) {
    Expression e;
    Contribs own = ByName(weights);
    if (own.empty()) continue;
    if (name == "joy!") bigJoy = own;
    else if (ParseExpression(name, e) && e != Expression::Neutral && e != Expression::Quirk) recipes[(size_t)e] = own;
    else WARN("Face: model file: unknown expression '{}'", name);
  }
  for (auto& [name, weights] : ownMicros) {
    bool known = false;
    for (int m = 0; m <= (int)MicroKind::Pout; m++)
      if (name == ToString((MicroKind)m)) {
        known = true;
        if (auto own = ByName(weights); !own.empty()) microOwn[m] = own;
      }
    if (!known) WARN("Face: model file: unknown micro '{}'", name);
  }
  eyes.Build(character, eyeCfg);
}

void Face::FindLips() {
  static std::vector<std::string> const kNames[5] = {{"あ", "ah", "a", "vrc.v_aa", "fcl_mth_a", "mouth_a"},
                                                     {"い", "ch", "i", "vrc.v_ih", "fcl_mth_i"},
                                                     {"う", "u", "vrc.v_ou", "fcl_mth_u"},
                                                     {"え", "e", "vrc.v_e", "fcl_mth_e"},
                                                     {"お", "oh", "o", "vrc.v_oh", "fcl_mth_o"}};
  auto find = [&](std::vector<std::string> const& names, std::vector<int>& out) {
    out.clear();
    for (auto& want : names) {
      auto is = [&](std::string const& name) {
        std::string l = Lower(name);
        if (l.size() > 4 && l[l.size() - 4] == '.' && l.find_first_not_of("0123456789", l.size() - 3) == std::string::npos) l.resize(l.size() - 4);
        return l == want;
      };
      for (auto it = ignored.begin(); it != ignored.end(); ++it) {
        bool already = false;
        for (auto& s : shapes) already |= s.name == it->name && s.index == it->index && s.smr.ptr() == it->smr.ptr();
        if (already || !is(it->name)) continue;
        shapes.push_back(*it);
        shapes.back().fam = Fam::Extra, shapes.back().region = Region::Mouth;
      }
      for (int i = 0; i < (int)shapes.size(); i++)
        if (shapes[i].region == Region::Mouth && is(shapes[i].name)) out.push_back(i);
      if (!out.empty()) return;
    }
  };
  for (int v = 0; v < 5; v++) find(kNames[v], lipShapes[v]);
  for (auto& l : lipShapes)
    if (l.empty()) l = lipShapes[0];
  find({"にっこり", "smile", "口角上げ"}, lipSmile);
}

Face::Contribs Face::ByName(std::vector<std::pair<std::string, float>> const& weights) const {
  Contribs out;
  for (auto& [name, w] : weights) {
    bool any = false;
    for (int i = 0; i < (int)shapes.size(); i++)
      if (shapes[i].name == name) out.push_back({i, w}), any = true;
    if (!any) WARN("Face: model file: no usable shape '{}'", name);
  }
  return out;
}

bool Face::ApplyModelFile(std::string const& text, std::string const& source, EyeSettings& eyeCfg) {
  rapidjson::Document doc;
  if (!SafeJson::Parse(doc, text) || !doc.IsObject()) {
    overrideNote += (overrideNote.empty() ? "" : "; ") + source + ": not valid JSON, ignored";
    WARN("Face: {}", overrideNote);
    return false;
  }
  int changed = 0, dropped = 0, unknown = 0;
  if (auto it = doc.FindMember("shapes"); it != doc.MemberEnd() && it->value.IsObject()) {
    for (auto& m : it->value.GetObject()) {
      std::string name = m.name.GetString();
      bool any = false;
      bool present = false;
      for (auto& s : shapes) present |= s.name == name;
      if (m.value.IsObject() && !present)
        for (auto& ig : ignored)
          if (ig.name == name) shapes.push_back(ig), shapes.back().fam = Fam::Quirk, shapes.back().region = Region::Whole;
      for (size_t i = 0; i < shapes.size(); i++) {
        if (shapes[i].name != name) continue;
        any = true;
        auto& s = shapes[i];
        if (m.value.IsString() && Lower(m.value.GetString()) == "ignore") {
          s.fam = Fam::Count;
          continue;
        }
        if (!m.value.IsObject()) continue;
        Fam f;
        Region r;
        if (auto v = m.value.FindMember("emotion"); v != m.value.MemberEnd() && v->value.IsString() && ParseFam(v->value.GetString(), f))
          s.fam = f;
        if (auto v = m.value.FindMember("region"); v != m.value.MemberEnd() && v->value.IsString() && ParseRegion(v->value.GetString(), r))
          s.region = r;
        if (auto v = m.value.FindMember("weight"); v != m.value.MemberEnd() && v->value.IsNumber())
          s.scale = std::clamp((float)v->value.GetDouble(), 0.0f, 2.0f);
        if (auto v = m.value.FindMember("sided"); v != m.value.MemberEnd() && v->value.IsBool()) s.sided = v->value.GetBool();
        if (auto v = m.value.FindMember("closes"); v != m.value.MemberEnd() && v->value.IsNumber())
          s.closes[0] = s.closes[1] = std::clamp((float)v->value.GetDouble(), 0.0f, 1.0f);
      }
      if (!any && m.value.IsString())
        for (auto& ig : ignored) any |= ig.name == name;
      if (!any) unknown++;
      else if (m.value.IsString()) dropped++;
      else changed++;
    }
    std::vector<Shape> kept;
    for (auto& s : shapes)
      if (s.fam != Fam::Count) kept.push_back(s);
    shapes.swap(kept);
  }
  if (auto it = doc.FindMember("eyes"); it != doc.MemberEnd() && it->value.IsObject()) {
    auto& e = it->value;
    auto num = [&](char const* k, float& out) {
      if (auto v = e.FindMember(k); v != e.MemberEnd() && v->value.IsNumber()) out = std::clamp((float)v->value.GetDouble(), 0.0f, 45.0f);
    };
    auto flag = [&](char const* k, bool& out) {
      if (auto v = e.FindMember(k); v != e.MemberEnd() && v->value.IsBool()) out = v->value.GetBool();
    };
    flag("enabled", eyeCfg.enabled);
    num("yawRange", eyeCfg.yawRange);
    num("upRange", eyeCfg.upRange);
    num("downRange", eyeCfg.downRange);
    flag("invertYaw", eyeCfg.invertYaw);
    flag("invertPitch", eyeCfg.invertPitch);
    if (auto v = e.FindMember("gain"); v != e.MemberEnd() && v->value.IsNumber())
      eyeCfg.gain = std::clamp((float)v->value.GetDouble(), 0.0f, 4.0f);
    auto names = [&](char const* k, std::vector<std::string>& out) {
      if (auto v = e.FindMember(k); v != e.MemberEnd() && v->value.IsArray()) {
        out.clear();
        for (auto& x : v->value.GetArray())
          if (x.IsString()) out.push_back(x.GetString());
      }
    };
    names("leftBones", eyeCfg.left);
    names("rightBones", eyeCfg.right);
  }
  auto faces = [&](char const* k, auto& out) {
    auto it = doc.FindMember(k);
    if (it == doc.MemberEnd() || !it->value.IsObject()) return 0;
    for (auto& f : it->value.GetObject()) {
      if (!f.value.IsObject()) continue;
      std::vector<std::pair<std::string, float>> w;
      for (auto& s : f.value.GetObject())
        if (s.value.IsNumber()) w.push_back({s.name.GetString(), std::clamp((float)s.value.GetDouble(), 0.0f, 1.5f)});
      out.push_back({Lower(f.name.GetString()), std::move(w)});
    }
    return (int)it->value.MemberCount();
  };
  int own = faces("expressions", ownFaces), micros = faces("micros", ownMicros);
  std::string note = source + ": " + std::to_string(own) + " faces, " + std::to_string(micros) + " micros, " +
                 std::to_string(changed) + " shapes re-mapped, " +
                 std::to_string(dropped) + " ignored" + (unknown ? ", " + std::to_string(unknown) + " names not found" : "");
  overrideNote += (overrideNote.empty() ? "" : "; ") + note;
  return true;
}

Face::Contribs Face::Resolve(Expression e) const {
  Contribs out;
  if (e == Expression::Neutral || e == Expression::Quirk) return out;
  auto pick = [&](Part const& p, std::vector<int>& sel) {
    sel.clear();
    for (int a = 0; a < p.n && sel.empty(); a++) {
      Fam f = p.alts[a];
      std::vector<int> both, sided;
      for (int i : byFam[(size_t)f]) {
        if (!(p.regions & Bit(shapes[i].region))) continue;
        (shapes[i].sided ? sided : both).push_back(i);
      }
      if (both.empty() && !sided.empty()) {
        if (f == Fam::Wink) both.push_back(sided[0]);
        else both = sided;
      }
      bool specific = false;
      for (int i : both) specific |= shapes[i].region != Region::Whole;
      for (int i : both)
        if (!(specific && shapes[i].region == Region::Whole)) sel.push_back(i);
      if (f == Fam::Wink && sel.size() > 1) {
        std::string first = shapes[sel[0]].name;
        std::erase_if(sel, [&](int i) { return shapes[i].name != first; });
      }
    }
  };
  auto add = [&](std::vector<int> const& sel, float scale) {
    for (int r = 0; r < (int)Region::Count; r++) {
      std::set<std::string> names;
      for (int i : sel)
        if ((int)shapes[i].region == r) names.insert(shapes[i].name);
      float each = names.size() > 1 ? scale * 0.75f : scale;
      for (int i : sel)
        if ((int)shapes[i].region == r) out.push_back({i, each});
    }
  };
  std::vector<int> sel;
  for (auto const& option : RecipeFor(e)) {
    if (option.empty()) continue;
    pick(option[0], sel);
    if (sel.empty()) continue;
    add(sel, option[0].scale);
    for (size_t k = 1; k < option.size(); k++) {
      pick(option[k], sel);
      add(sel, option[k].scale);
    }
    break;
  }
  return out;
}

Face::Contribs Face::Filter(Contribs const& c, FaceChannel ch) const {
  Region r = ch == FaceChannel::Brows ? Region::Brows : ch == FaceChannel::Eyes ? Region::Eyes : Region::Mouth;
  Contribs out;
  for (auto& x : c)
    if (shapes[x.shape].region == r) out.push_back(x);
  return out;
}

bool Face::Has(Expression e) const {
  if (e == Expression::Neutral) return true;
  if (e == Expression::Quirk) return !quirks.empty();
  return (size_t)e < recipes.size() && !recipes[(size_t)e].empty();
}

bool Face::HasBlush() const { return !byFam[(size_t)Fam::Blush].empty(); }

float Visible(Expression e, float w) {
  if (w <= 0.01f) return 0;
  float lo = 0.25f;
  switch (e) {
    case Expression::Wink: return 1;
    case Expression::Sleepy: lo = 0.1f; break;
    case Expression::Joy: case Expression::Surprised: case Expression::Angry: lo = 0.2f; break;
    case Expression::Shy: case Expression::Yawn: lo = 0.4f; break;
    case Expression::Scared: lo = 0.35f; break;
    case Expression::Neutral: case Expression::Quirk: lo = 0; break;
    default: lo = 0.3f; break;
  }
  return std::min(1.0f, lo + (1 - lo) * w);
}

void Face::Set(Expression e, float weight, float easeSeconds) {
  if (!Has(e)) e = Expression::Neutral;
  mainE = e;
  mainRest = false;
  mainW = Visible(e, std::clamp(weight, 0.0f, 1.0f));
  bigJoyLeft = e == Expression::Joy && weight > 0.97f && !bigJoy.empty() ? 1.8f : 0.0f;
  if (bigJoyLeft > 0) micro.kind = -1;
  mainEase = std::max(0.05f, easeSeconds);
  mainC.clear();
  if (e == Expression::Quirk) mainC.push_back({quirks[Rng::RangeInt(0, (int)quirks.size() - 1)], Rng::Range(0.6f, 1.0f)});
  else if (e != Expression::Neutral) mainC = recipes[(size_t)e];
}

void Face::SetChannel(FaceChannel c, Expression e, float weight, float seconds, float easeSeconds) {
  auto& ch = chans[(int)c];
  ch.e = e;
  ch.weight = std::clamp(weight, 0.0f, 1.0f);
  ch.left = seconds > 0 ? seconds : 1e9f;
  ch.ease = std::max(0.05f, easeSeconds);
  ch.c = (e == Expression::Neutral || e == Expression::Quirk || !Has(e)) ? Contribs{} : Filter(recipes[(size_t)e], c);
  ch.on = weight > 0 && !ch.c.empty();
}

void Face::Micro(MicroKind m, float strength) {
  if (micro.kind >= 0 || shapes.empty() || bigJoyLeft > 0) return;
  if (m == MicroKind::BrowFlash) {
    if (clock - lastBrowFlash < 8) return;
    lastBrowFlash = clock;
  }
  MicroDef def = MicroFor(m);
  Contribs c = microOwn[(int)m];
  if (c.empty()) for (auto& p : def.parts) {
    for (int a = 0; a < p.n; a++) {
      std::vector<int> both, sided;
      for (int i : byFam[(size_t)p.alts[a]]) {
        if (!(p.regions & Bit(shapes[i].region))) continue;
        (shapes[i].sided ? sided : both).push_back(i);
      }
      if (both.empty() && sided.empty()) continue;
      bool useSided = !sided.empty() && (def.preferSided || both.empty()) && Rng::Chance(def.preferSided ? 0.8f : 0.5f);
      if (useSided || both.empty()) c.push_back({sided[Rng::RangeInt(0, (int)sided.size() - 1)], p.scale});
      else
        for (int i : both) c.push_back({i, p.scale * (both.size() > 1 ? 0.75f : 1.0f)});
      break;
    }
  }
  if (c.empty()) return;
  float s = std::clamp(strength, 0.0f, 1.5f);
  for (auto& x : c) x.value *= s;
  micro.kind = (int)m;
  micro.t = 0;
  micro.attack = def.attack;
  micro.hold = def.hold * Rng::Range(0.8f, 1.3f);
  micro.release = def.release;
  micro.c = std::move(c);
}

constexpr float kVowelWidth[5] = {1, 1, 1, 0.9f, 1};
void Face::Lips(float open, int vowel) {
  lipOpen = std::clamp(open, 0.0f, 1.0f);
  lipVowel = std::clamp(vowel, 0, 4);
  lipFresh = 0.25f;
}

void Face::SetBlush(float weight, float easeSeconds) {
  blushTarget = std::clamp(weight, 0.0f, 1.0f);
  blushEase = std::max(0.05f, easeSeconds);
}

void Face::SetTears(float weight, float easeSeconds) {
  tearsTarget = std::clamp(weight, 0.0f, 1.0f);
  tearsEase = std::max(0.05f, easeSeconds);
}

void Face::Layer(Contribs const& c, float weight, float alpha, float ease) {
  if (alpha <= 0.001f || c.empty()) return;
  uint32_t mask = 0;
  for (auto& x : c) mask |= Bit(shapes[x.shape].region);
  std::fill(tmp.begin(), tmp.end(), 0.0f);
  for (auto& x : c) tmp[x.shape] = std::max(tmp[x.shape], x.value * weight);
  for (size_t s = 0; s < shapes.size(); s++) {
    if (!(mask & Bit(shapes[s].region))) continue;
    val[s] += (tmp[s] - val[s]) * std::min(alpha, 1.0f);
    eas[s] = ease;
  }
}

void Face::AutoMicro(float dt, FaceInput const& in) {
  bool rise = in.mutualGaze && !lastMutual;
  lastMutual = in.mutualGaze;
  microTimer -= dt;
  bool calm = micro.kind < 0 &&
              (mainE == Expression::Neutral || mainE == Expression::Relaxed || mainE == Expression::Quirk ||
               (mainE == Expression::Joy && mainW < 0.7f) || mainW < 0.4f || mainRest);
  if (!calm) return;
  if (rise && in.valence > 0.35f && clock - lastBrowFlash > 25 && Rng::Chance(0.45f + 0.3f * in.affection)) {
    Micro(MicroKind::BrowFlash, 0.8f + 0.2f * in.arousal);
    lastBrowFlash = clock;
    microTimer = std::max(microTimer, 3.0f);
    return;
  }
  if (microTimer > 0) return;
  microTimer = Rng::Range(4.0f, 11.0f) / (0.6f + 0.8f * in.arousal);
  if (!Rng::Chance(0.6f)) return;
  MicroKind k;
  if (in.valence > 0.6f) k = in.mischief > 0.5f && Rng::Chance(0.6f) ? MicroKind::Smirk : (Rng::Chance(0.5f) ? MicroKind::Twitch : MicroKind::Smirk);
  else if (in.valence < 0.35f) k = Rng::Chance(0.5f) ? MicroKind::Frown : MicroKind::Pout;
  else if (in.energy < 0.3f) k = MicroKind::Squint;
  else k = Rng::Chance(0.5f) ? MicroKind::Twitch : MicroKind::Squint;
  bool warm = mainE == Expression::Joy || mainE == Expression::Relaxed || mainE == Expression::Smug || mainE == Expression::Shy;
  bool cool = mainE == Expression::Sad || mainE == Expression::Angry || mainE == Expression::Pout || mainE == Expression::Disgusted;
  if (warm && (k == MicroKind::Frown || k == MicroKind::Pout)) k = MicroKind::Squint;
  if (cool && (k == MicroKind::Smirk || k == MicroKind::Twitch)) k = MicroKind::Frown;
  Micro(k, Rng::Range(0.8f, 1.0f));
}

void Face::Update(float dt, FaceInput const& in) {
  last = in;
  if (dt <= 0) return;
  clock += dt;
  {
    Eyes::Input ei;
    ei.lookTarget = in.lookTarget;
    ei.atPlayer = in.lookingAtPlayer;
    ei.playerHead = in.playerHead;
    ei.shyness = std::clamp((mainE == Expression::Shy ? 0.8f : 0.0f) + (0.4f - in.valence) + 0.3f * blushTarget, 0.0f, 1.0f);
    ei.alertness = 1.0f - 0.8f * drowsy;
    ei.headFrame = in.headFrame;
    ei.hasHeadFrame = in.hasHeadFrame;
    ei.dt = dt;
    eyes.Update(ei);
  }
  if (shapes.empty()) return;
  size_t n = shapes.size();
  val.assign(n, 0.0f);
  eas.assign(n, mainEase);
  tmp.assign(n, 0.0f);

  float want = drowsyForced >= 0 ? drowsyForced
                                 : M::clamp01((0.42f - in.energy) / 0.32f) * (0.5f + 0.2f * in.nightFactor);
  drowsy += (want - drowsy) * M::damp(drowsyForced >= 0 ? 2.0f : 0.1f, dt);
  float nod = 0;
  if (drowsy > 0.25f) {
    if (nodLeft > 0) {
      nodLeft -= dt;
      float t = 1.0f - nodLeft / nodLength;
      nod = 0.35f * (t < 0.8f ? M::smoothstep(t / 0.8f) : 1.0f - (t - 0.8f) / 0.2f);
    } else if ((nodTimer -= dt) <= 0) {
      nodTimer = Rng::Range(8.0f, 20.0f);
      nodLength = nodLeft = Rng::Range(1.2f, 2.5f);
    }
  }
  float drowsyW = M::clamp01(drowsy + nod);
  if (drowsyW > 0.01f) Layer(recipes[(size_t)Expression::Sleepy], drowsyW, 1, 1.2f);

  Layer(mainC, mainW, 1, mainEase);
  if (mainRest && drowsyW > 0.01f)
    for (auto& x : recipes[(size_t)Expression::Sleepy])
      if (shapes[x.shape].region == Region::Eyes && x.value * drowsyW > val[x.shape]) val[x.shape] = x.value * drowsyW, eas[x.shape] = 1.2f;
  if (bigJoyLeft > 0) {
    bigJoyLeft -= dt;
    Layer(bigJoy, 1, 1, 0.25f);
  }
  for (auto& ch : chans) {
    if (!ch.on) continue;
    if ((ch.left -= dt) <= 0) ch.on = false;
    else Layer(ch.c, ch.weight, 1, ch.ease);
  }
  AutoMicro(dt, in);
  if (micro.kind >= 0) {
    micro.t += dt;
    float t = micro.t, env;
    if (t < micro.attack) env = t / micro.attack;
    else if (t < micro.attack + micro.hold) env = 1;
    else env = 1.0f - (t - micro.attack - micro.hold) / micro.release;
    if (env <= 0) micro.kind = -1;
    else Layer(micro.c, 1, env, 0.05f);
  }
  lipFresh -= dt;
  lipW = std::clamp(lipW + (lipFresh > 0 && HasLips() ? dt : -dt) / 0.2f, 0.0f, 1.0f);
  if (lipW > 0) {
    std::fill(tmp.begin(), tmp.end(), 0.0f);
    for (int i : lipSmile) tmp[i] = 0.7f * (1 - lipOpen);
    for (int i : lipShapes[lipVowel]) tmp[i] = lipOpen * kVowelWidth[lipVowel];
    for (size_t s = 0; s < n; s++) {
      if (shapes[s].region != Region::Mouth) continue;
      val[s] += (tmp[s] - val[s]) * lipW;
      eas[s] = 0.11f;
    }
  }

  bool verySad = (mainE == Expression::Sad || mainE == Expression::Cry) && mainW >= 0.8f;
  sadHeld = verySad ? sadHeld + dt : 0;
  if (!verySad) tearsRolled = false;
  if (sadHeld > 2.5f && !tearsRolled && in.valence < 0.2f) {
    tearsRolled = true;
    if (clock - lastTearsAt > 600 && Rng::Chance(0.35f) && !byFam[(size_t)Fam::Tears].empty()) {
      lastTearsAt = clock;
      tearsLeft = Rng::Range(5.0f, 9.0f);
    }
  }
  float tearsNow = tearsTarget;
  if (tearsLeft > 0) {
    tearsLeft -= dt;
    if (in.valence > 0.35f) tearsLeft = 0;
    else tearsNow = std::max(tearsNow, 0.8f);
  }
  auto overlay = [&](Fam f, float w, float ease) {
    auto& list = byFam[(size_t)f];
    if (list.empty()) return;
    float each = famNames[(size_t)f] > 1 ? w * 0.8f : w;
    for (int i : list) {
      if (shapes[i].sided) continue;
      if (each >= val[i]) eas[i] = ease;
      val[i] = std::max(val[i], each);
    }
  };
  overlay(Fam::Blush, blushTarget, blushEase);
  overlay(Fam::Tears, tearsNow, tearsEase);

  for (size_t s = 0; s < n; s++) {
    auto& sh = shapes[s];
    sh.target = std::clamp(val[s] * sh.scale, 0.0f, 1.0f);
    if (sh.weight == sh.target) continue;
    float k = 1.0f - std::exp(-dt / (std::max(0.05f, eas[s]) * 0.4f));
    sh.weight += (sh.target - sh.weight) * k;
    if (std::abs(sh.target - sh.weight) < 0.002f) sh.weight = sh.target;
    if (sh.smr) sh.smr->SetBlendShapeWeight(sh.index, sh.weight * 100.0f);
  }
  float closed[2] = {0, 0};
  for (auto& sh : shapes)
    for (int i = 0; i < 2; i++) closed[i] = std::max(closed[i], sh.weight * sh.closes[i]);
  lidClosure = M::clamp01(std::min(closed[0], closed[1]));
}

std::string Face::Describe() const {
  std::string out;
  for (int f = 0; f < (int)Fam::Count; f++) {
    auto& list = byFam[f];
    if (list.empty() || (Fam)f == Fam::Quirk) continue;
    int sided = 0;
    for (int i : list) sided += shapes[i].sided;
    out += std::string(FamName((Fam)f)) + "(" + std::to_string(list.size()) + (sided ? "," + std::to_string(sided) + " sided" : "") + ") ";
  }
  out += "quirks(" + std::to_string(quirks.size()) + "); expressions:";
  for (int e = 1; e < (int)Expression::Quirk; e++) out += std::string(" ") + ToString((Expression)e) + (Has((Expression)e) ? "" : "(-)");
  out += std::string("; lips: ") + (HasLips() ? "yes" : "none") + "; eyes: " + eyes.Describe();
  if (!overrideNote.empty()) out += "; " + overrideNote;
  return out;
}

}
