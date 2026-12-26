#pragma once
#include <string>
#include <unordered_set>
#include <vector>

#include "UnityEngine/Animator.hpp"
#include "UnityEngine/Transform.hpp"
#include "Utils/Math.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"

namespace PalSaber {
class SpringBones {
 public:
  void Build(UnityEngine::Animator* animator, UnityEngine::Transform* character);
  void Update(float dt, float groundY);
  struct Box {
    M::V3 center;
    M::Q rotation;
    M::V3 half;
  };
  void SetBoxes(std::vector<Box> boxes) { this->boxes = std::move(boxes); }
  void SetGrips(UnityEngine::Transform* at, M::V3 left, M::V3 right, float weight) {
    gripAt = at, grip[0] = left, grip[1] = right, gripW = weight;
  }
  void Reset() { needsReset = true; }
  float SkirtHalf(M::V3 mid, M::V3 right, float top, float low) const;
  size_t ParticleCount() const { return particles.size(); }
  size_t ChainCount() const { return chains; }
  static bool Tune(std::string const& category, float damping, float elasticity, float stiffness, float gravity);
  static inline bool allowMath = true;

 private:
  struct Particle {
    SafePtrUnity<UnityEngine::Transform> t;
    int parent = -1;
    std::vector<int> children;
    M::Q restLocalRot;
    float restLength = 0;
    M::V3 pos, prev;
    int category = 0;
    int depth = 0;
    float along = 0;
    bool anchored = false;
    int chainRoot = 0;
    M::V3 carry;
    int anchor = 0;
    M::V3 restOffset;
    bool turns = false;
  };
  struct Anchor {
    SafePtrUnity<UnityEngine::Transform> t;
    float buildScale = 1;
    M::V3 pos;
    M::Q rot;
    float ratio = 1;
  };
  struct Collider {
    SafePtrUnity<UnityEngine::Transform> bone;
    M::V3 offset;
    float radius;
    bool torso = false;
  };
  struct Sphere {
    M::V3 c;
    float r;
    bool torso;
  };

  void AddChain(UnityEngine::Transform* root, int category);
  void Collide(M::V3& p, float radius, float torsoScale, bool onBust, float groundY);
  bool PoseFromAnchors();
  void PoseFromUnity();

  std::vector<Particle> particles;
  std::vector<Collider> colliders;
  std::vector<Sphere> spheres;
  std::vector<int> bustTips;
  std::vector<M::V3> animPos, curPos;
  std::vector<M::Q> applied, animRot;
  std::vector<Anchor> anchors;
  bool mathPose = true, fellBack = false;
  int frames = 0;
  std::vector<Box> boxes;
  SafePtrUnity<UnityEngine::Transform> gripAt;
  M::V3 grip[2]{};
  float gripW = 0;
  std::unordered_set<UnityEngine::Transform*> inChain;
  size_t chains = 0;
  bool needsReset = true;
};
}
