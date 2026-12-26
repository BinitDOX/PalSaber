#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "Npc/Eyes.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/SkinnedMeshRenderer.hpp"
#include "Utils/Math.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"

namespace PalSaber {
enum class Expression {
  Neutral, Joy, Angry, Sad, Surprised, Relaxed, Wink, HalfLidded, Yawn,
  Shy, Scared, Smug, Disgusted, Sleepy, Cry,
  Pout,
  Scrunch,
  Quirk
};
const char* ToString(Expression e);
bool ParseExpression(std::string const& name, Expression& out);

enum class FaceChannel { Brows, Eyes, Mouth };
enum class MicroKind { BrowFlash, Twitch, Smirk, Frown, Squint, Pout };
const char* ToString(MicroKind m);

struct FaceInput {
  float valence = 0.6f, arousal = 0.45f, energy = 0.7f, affection = 0.5f, mischief = 0.35f, nightFactor = 0;
  bool mutualGaze = false;
  M::V3 lookTarget{0, 1.4f, 3.0f};
  bool lookingAtPlayer = false;
  M::V3 playerHead{0, 1.7f, 0};
  M::Q headFrame{0, 0, 0, 1};
  bool hasHeadFrame = false;
};

class Face {
 public:
  void Build(UnityEngine::GameObject* character);
  void Set(Expression e, float weight = 1.0f, float easeSeconds = 0.35f);
  void SetRest(Expression e, float weight, float easeSeconds) { Set(e, weight, easeSeconds), mainRest = true; }
  void SetChannel(FaceChannel c, Expression e, float weight, float seconds, float easeSeconds = 0.25f);
  void Lips(float open, int vowel);
  bool HasLips() const { return !lipShapes[0].empty(); }
  void Micro(MicroKind m, float strength = 1.0f);
  bool HasBlush() const;
  void SetBlush(float weight, float easeSeconds = 0.6f);
  void SetTears(float weight, float easeSeconds = 1.5f);
  void Update(float dt, FaceInput const& in);
  void Update(float dt) { Update(dt, last); }
  bool Has(Expression e) const;
  Expression Current() const { return mainE; }
  size_t QuirkCount() const { return quirks.size(); }
  std::string const& ModelKey() const { return modelKey; }
  float LidClosure() const { return lidClosure; }
  bool EyesShifted() const { return eyes.ShiftedThisFrame(); }
  std::string Describe() const;

  enum class Region : uint8_t { Brows, Eyes, Mouth, Cheeks, Tears, Whole, Count };
  enum class Fam : uint8_t {
    Joy, Angry, Sad, Surprised, Relaxed, Wink, HalfLidded, OpenMouth, Shy, Scared, Smug, Disgust, Sleepy,
    Serious, BrowUp, BrowDown, Tears, Cry, Blush, Quirk,
    Extra,
    Count
  };
  struct Contrib {
    int shape;
    float value;
  };
  using Contribs = std::vector<Contrib>;

 private:
  struct Shape {
    SafePtrUnity<UnityEngine::SkinnedMeshRenderer> smr;
    int index = -1;
    std::string name;
    Fam fam = Fam::Quirk;
    Region region = Region::Whole;
    bool sided = false;
    float scale = 1;
    float closes[2] = {-1, -1};
    float weight = 0, target = 0, ease = 0.35f;
  };
  struct Channel {
    Expression e = Expression::Neutral;
    float weight = 0, left = 0, ease = 0.25f;
    bool on = false;
    Contribs c;
  };
  struct MicroState {
    int kind = -1;
    float t = 0, attack = 0.1f, hold = 0.2f, release = 0.3f;
    Contribs c;
  };
  Contribs Resolve(Expression e) const;
  Contribs Filter(Contribs const& c, FaceChannel ch) const;
  void Layer(Contribs const& c, float weight, float alpha, float ease);
  void FindLips();
  void AutoMicro(float dt, FaceInput const& in);
  bool ApplyModelFile(std::string const& json, std::string const& source, EyeSettings& eyeCfg);
  Contribs ByName(std::vector<std::pair<std::string, float>> const& weights) const;

  std::vector<Shape> shapes;
  std::vector<Shape> ignored;
  std::vector<std::vector<int>> byFam = std::vector<std::vector<int>>((size_t)Fam::Count);
  std::vector<Contribs> recipes;
  Contribs bigJoy;
  float bigJoyLeft = 0;
  Contribs microOwn[6];
  std::vector<std::pair<std::string, std::vector<std::pair<std::string, float>>>> ownFaces, ownMicros;
  float lidClosure = 0;
  std::vector<int> quirks;
  std::vector<int> famNames;
  std::string modelKey, overrideNote;
  Expression mainE = Expression::Neutral;
  float mainW = 0, mainEase = 0.35f;
  bool mainRest = false;
  Contribs mainC;
  Channel chans[3];
  MicroState micro;
  std::vector<int> lipShapes[5], lipSmile;
  float lipOpen = 0, lipFresh = 0, lipW = 0;
  int lipVowel = 0;
  float drowsy = 0, drowsyForced = -1, nodTimer = 12, nodLeft = 0, nodLength = 1;
  float blushTarget = 0, blushEase = 0.6f, tearsTarget = 0, tearsEase = 1.5f;
  float microTimer = 6;
  bool lastMutual = false;
  float sadHeld = 0, tearsLeft = 0;
  bool tearsRolled = false;
  double clock = 0, lastTearsAt = -1e9, lastBrowFlash = -1e9;
  std::vector<float> val, eas, tmp;
  Eyes eyes;
  FaceInput last;
};
}
