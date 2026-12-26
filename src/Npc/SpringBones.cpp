#include "Npc/SpringBones.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <unordered_set>

#include "UnityEngine/HumanBodyBones.hpp"
#include "UnityEngine/Renderer.hpp"
#include "logging.hpp"

namespace PalSaber {
using namespace M;
using UnityEngine::HumanBodyBones;
using UnityEngine::Transform;

namespace {
std::string Lower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
  return s;
}
bool Has(std::string const& s, char const* part) { return s.find(part) != std::string::npos; }

struct Category {
  char const* id;
  std::array<char const*, 6> keys;
  float damping, elasticity, stiffness, gravity, radius;
  float tipFade;
  float torsoScale = 1.0f;
  bool onBust = false;
};
Category kCategories[] = {
    {"skirt", {"skirt", "スカート", "dress", "coat", "cape", "frill"}, 0.28f, 0.10f, 0.60f, 5.0f, 0.04f, 0.6f},
    {"breast", {"breast", "bust", "胸", nullptr, nullptr, nullptr}, 0.35f, 0.35f, 0.85f, 0.3f, 0.0f, 0.3f},
    {"tie", {"necktie", "ネクタイ", nullptr, nullptr, nullptr, nullptr}, 0.25f, 0.08f, 0.45f, 6.0f, 0.015f, 0.85f, 0.7f,
     true},
    {"ribbon", {"ribbon", "リボン", "bow", "tie", nullptr, nullptr}, 0.25f, 0.06f, 0.40f, 7.0f, 0.02f, 0.95f},
    {"sleeve", {"sleeve", "袖", nullptr, nullptr, nullptr, nullptr}, 0.35f, 0.45f, 0.90f, 1.0f, 0.03f, 0.1f},
    {"hair", {"hair", "髪", "strand", "antenna", "tail", "ahoge"}, 0.26f, 0.06f, 0.45f, 7.0f, 0.02f, 0.95f},
};
constexpr float kBustRadius = 0.045f;

constexpr char const* kExcludedPrefix[] = {"eye", "mouth", "jaw", "tongue", "cheek", "brow", "lid", "finger", "thumb",
                                           "teeth"};
constexpr char const* kExcludedEqual[] = {"cap"};
constexpr char const* kExcludedContains[] = {"twist", "elbow", "knee", "detail"};

std::vector<std::string> Tokens(std::string const& lowerName) {
  std::vector<std::string> out;
  std::string cur;
  for (unsigned char c : lowerName) {
    if (std::isalpha(c) || c >= 0x80) cur += (char)c;
    else if (!cur.empty()) out.push_back(std::move(cur)), cur.clear();
  }
  if (!cur.empty()) out.push_back(cur);
  return out;
}

int CategoryOf(std::string const& lowerName) {
  for (auto& tok : Tokens(lowerName)) {
    for (auto ex : kExcludedPrefix)
      if (tok.rfind(ex, 0) == 0) return -1;
    for (auto ex : kExcludedEqual)
      if (tok == ex) return -1;
    for (auto ex : kExcludedContains)
      if (Has(tok, ex)) return -1;
  }
  for (int i = 0; i < (int)std::size(kCategories); i++)
    for (auto k : kCategories[i].keys)
      if (k && Has(lowerName, k)) return i;
  return -1;
}

bool HasRenderer(Transform* t) { return t->GetComponent<UnityEngine::Renderer*>() != nullptr; }

V3 Cross(V3 a, V3 b) { return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
Q FromTo(V3 a, V3 b) {
  a = norm(a);
  b = norm(b);
  float d = dot(a, b);
  if (d < -0.99999f) {
    V3 axis = Cross(v3(1, 0, 0), a);
    if (len(axis) < 1e-4f) axis = Cross(v3(0, 1, 0), a);
    axis = norm(axis);
    return Q(axis.x, axis.y, axis.z, 0);
  }
  V3 c = Cross(a, b);
  float w = 1 + d;
  float n = std::sqrt(c.x * c.x + c.y * c.y + c.z * c.z + w * w);
  return Q(c.x / n, c.y / n, c.z / n, w / n);
}
}

bool SpringBones::Tune(std::string const& category, float damping, float elasticity, float stiffness, float gravity) {
  for (auto& c : kCategories) {
    if (category != c.id) continue;
    c.damping = std::clamp(damping, 0.0f, 1.0f);
    c.elasticity = std::clamp(elasticity, 0.0f, 1.0f);
    c.stiffness = std::clamp(stiffness, 0.0f, 1.0f);
    c.gravity = std::clamp(gravity, -20.0f, 20.0f);
    return true;
  }
  return false;
}

void SpringBones::Build(UnityEngine::Animator* animator, Transform* character) {
  for (auto& p : particles)
    if (p.t) p.t->set_localRotation(p.restLocalRot);
  particles.clear();
  colliders.clear();
  anchors.clear();
  mathPose = allowMath, fellBack = false;
  chains = 0;
  needsReset = true;

  std::unordered_set<Transform*> humanoid;
  for (int b = 0; b < (int)HumanBodyBones::LastBone.value__; b++)
    if (auto t = animator->GetBoneTransform(HumanBodyBones(b))) humanoid.insert(t.ptr());

  inChain.clear();
  for (auto t : character->GetComponentsInChildren<Transform*>(true)) {
    if (humanoid.contains(t) || inChain.contains(t) || HasRenderer(t)) continue;
    auto name = Lower(t->get_name());
    int cat = CategoryOf(name);
    if (cat < 0) continue;
    auto parent = t->get_parent();
    if (parent && !humanoid.contains(parent.ptr()) && CategoryOf(Lower(parent->get_name())) >= 0) continue;
    if (t->get_childCount() == 0) continue;
    if (!parent) continue;
    size_t before = particles.size();
    AddChain(t, cat);
  }

  auto add = [&](HumanBodyBones b, V3 off, float r, bool torso = false) {
    if (auto t = animator->GetBoneTransform(b)) colliders.push_back({t.ptr(), off, r, torso});
  };
  add(HumanBodyBones::Head, v3(0, 0.08f, 0.01f), 0.095f);
  add(HumanBodyBones::Neck, v3(0, 0.03f, 0), 0.05f);
  add(HumanBodyBones::UpperChest, v3(0, 0.02f, 0.01f), 0.11f, true);
  add(HumanBodyBones::Chest, v3(0, 0.05f, 0.01f), 0.12f, true);
  add(HumanBodyBones::Spine, v3(0, 0.05f, 0), 0.115f, true);
  add(HumanBodyBones::Hips, v3(0, 0.02f, 0), 0.13f, true);
  for (auto leg : {HumanBodyBones::LeftUpperLeg, HumanBodyBones::RightUpperLeg}) {
    add(leg, v3(0, -0.08f, 0), 0.085f);
    add(leg, v3(0, -0.25f, 0), 0.07f);
  }
  for (auto arm : {HumanBodyBones::LeftUpperArm, HumanBodyBones::RightUpperArm}) add(arm, v3(0, 0, 0), 0.05f);
  for (auto arm : {HumanBodyBones::LeftLowerArm, HumanBodyBones::RightLowerArm}) add(arm, v3(0, 0, 0), 0.04f);
  bustTips.clear();
  for (size_t i = 0; i < particles.size(); i++)
    if (std::string(kCategories[particles[i].category].id) == "breast" && particles[i].children.empty() &&
        particles[i].parent >= 0)
      bustTips.push_back((int)i);
  for (auto& a : anchors)
    for (auto t = a.t ? a.t->get_parent() : nullptr; t && !fellBack; t = t->get_parent())
      if (inChain.contains(t.ptr()) || inChain.contains(a.t.ptr())) {
        fellBack = true, mathPose = false;
      }
  int turning = 0;
  for (auto& p : particles) turning += p.turns;
}

float SpringBones::SkirtHalf(V3 mid, V3 right, float top, float low) const {
  float most = 0;
  for (auto const& p : particles) {
    if (p.parent < 0 || std::string(kCategories[p.category].id) != "skirt" || !p.t || !particles[p.parent].t) continue;
    V3 a = particles[p.parent].t->get_position(), b = p.t->get_position();
    for (int i = 0; i <= 8; i++) {
      V3 v = lerp(a, b, i / 8.0f);
      if (v.y <= top && v.y >= low) most = std::max(most, std::abs(dot(sub(v, mid), right)));
    }
  }
  return most;
}

void SpringBones::AddChain(Transform* root, int category) {
  chains++;
  size_t first = particles.size();
  Transform* holder = root->get_parent().ptr();
  int anchor = -1;
  for (int a = 0; a < (int)anchors.size(); a++)
    if (anchors[a].t.ptr() == holder) anchor = a;
  if (anchor < 0) {
    anchor = (int)anchors.size();
    Anchor a;
    a.t = holder;
    a.buildScale = std::max(1e-4f, std::abs(holder->get_lossyScale().x));
    anchors.push_back(std::move(a));
  }
  V3 holderPos = holder->get_position();
  Q holderRot = holder->get_rotation();
  std::vector<std::pair<Transform*, int>> queue{{root, -1}};
  for (size_t q = 0; q < queue.size(); q++) {
    auto [t, parent] = queue[q];
    inChain.insert(t);
    Particle p;
    p.t = t;
    p.parent = parent;
    p.chainRoot = (int)first;
    p.restLocalRot = t->get_localRotation();
    p.category = category;
    p.anchor = anchor;
    V3 at = t->get_position();
    if (parent >= 0) {
      auto& pt = particles[parent].t;
      p.restLength = len(sub(at, pt->get_position()));
      p.restOffset = rot(inv(pt->get_rotation()), sub(at, pt->get_position()));
    } else {
      p.restOffset = rot(inv(holderRot), sub(at, holderPos));
    }
    int index = (int)particles.size();
    particles.push_back(std::move(p));
    if (parent >= 0) {
      particles[parent].children.push_back(index);
      particles[index].depth = particles[parent].depth + 1;
    }
    int n = t->get_childCount();
    for (int c = 0; c < n; c++) {
      auto child = t->GetChild(c);
      if (child && !HasRenderer(child.ptr())) queue.push_back({child.ptr(), index});
    }
  }
  for (size_t i = first; i < particles.size(); i++)
    if (particles[i].children.size() > 1) particles[i].anchored = true;
  for (size_t i = first; i < particles.size(); i++)
    particles[i].turns = particles[i].children.size() == 1 && !particles[i].anchored;
  int maxDepth = 1;
  for (size_t i = first; i < particles.size(); i++) maxDepth = std::max(maxDepth, particles[i].depth);
  for (size_t i = first; i < particles.size(); i++) particles[i].along = (float)particles[i].depth / maxDepth;
}

void SpringBones::Collide(V3& p, float radius, float torsoScale, bool onBust, float groundY) {
  auto push = [&](V3 c, float r) {
    V3 d = sub(p, c);
    float dist = len(d);
    float minDist = r + radius;
    if (dist < minDist && dist > 1e-5f) p = add(c, mul(d, minDist / dist));
  };
  for (auto& s : spheres) push(s.c, s.torso ? s.r * torsoScale : s.r);
  if (onBust)
    for (int i : bustTips) push(particles[i].pos, kBustRadius);
  for (auto& b : boxes) {
    V3 local = rot(inv(b.rotation), sub(p, b.center));
    V3 h = add(b.half, v3(radius, radius, radius));
    float dx = h.x - std::abs(local.x), dy = h.y - std::abs(local.y), dz = h.z - std::abs(local.z);
    if (dx <= 0 || dy <= 0 || dz <= 0) continue;
    if (dx < dy && dx < dz) local.x = local.x < 0 ? -h.x : h.x;
    else if (dy < dz) local.y = local.y < 0 ? -h.y : h.y;
    else local.z = local.z < 0 ? -h.z : h.z;
    p = add(b.center, rot(b.rotation, local));
  }
  if (p.y < groundY + radius) p.y = groundY + radius;
}

bool SpringBones::PoseFromAnchors() {
  for (auto& a : anchors) {
    if (!a.t) return false;
    a.pos = a.t->get_position();
    a.rot = a.t->get_rotation();
    a.ratio = std::abs(a.t->get_lossyScale().x) / a.buildScale;
  }
  for (size_t i = 0; i < particles.size(); i++) {
    auto const& p = particles[i];
    auto const& a = anchors[p.anchor];
    V3 at = p.parent < 0 ? a.pos : animPos[p.parent];
    Q r = p.parent < 0 ? a.rot : animRot[p.parent];
    animRot[i] = qmul(r, p.restLocalRot);
    animPos[i] = add(at, rot(r, mul(p.restOffset, a.ratio)));
  }
  return true;
}

void SpringBones::PoseFromUnity() {
  for (auto& p : particles) p.t->set_localRotation(p.restLocalRot);
  for (size_t i = 0; i < particles.size(); i++) animPos[i] = particles[i].t->get_position();
}

void SpringBones::Update(float dt, float groundY) {
  if (particles.empty() || dt <= 0) return;
  dt = std::min(dt, 1.0f / 30.0f);
  for (auto& p : particles)
    if (!p.t) return;

  spheres.clear();
  for (auto& c : colliders)
    if (c.bone)
      spheres.push_back({add(c.bone->get_position(), rot(c.bone->get_rotation(), c.offset)), c.radius, c.torso});

  size_t n = particles.size();
  animPos.resize(n);
  animRot.resize(n);
  if (mathPose != allowMath && (!allowMath || !fellBack)) mathPose = allowMath, needsReset = true;
  if (mathPose && !PoseFromAnchors()) return;
  if (needsReset) {
    std::vector<V3> mathPos = animPos;
    PoseFromUnity();
    float worst = 0;
    for (size_t i = 0; i < n; i++) worst = std::max(worst, len(sub(mathPos[i], animPos[i])));
    if (mathPose && worst > 0.005f) {
      mathPose = false, fellBack = true;
      WARN("Spring bones: anchor pose off by {:.1f} mm: per-bone reading used", worst * 1000);
    } else if (mathPose && frames == 0) {
    }
    for (size_t i = 0; i < n; i++) particles[i].pos = particles[i].prev = animPos[i];
    needsReset = false;
    frames++;
    return;
  }
  if (!mathPose) PoseFromUnity();
  if (mathPose && ++frames % 600 == 0) {
    size_t i = (frames / 600) % n;
    while (particles[i].parent >= 0) i = particles[i].parent;
    float off = len(sub(V3(particles[i].t->get_position()), animPos[i]));
    if (off > 0.005f) {
      mathPose = false, fellBack = true;
      needsReset = true;
      WARN("Spring bones: chain root off by {:.1f} mm: per-bone reading used", off * 1000);
      return;
    }
  }

  constexpr float kInert = 0.55f;
  for (size_t i = 0; i < n; i++) {
    auto& p = particles[i];
    if (p.parent >= 0) continue;
    p.carry = mul(sub(animPos[i], p.pos), kInert);
  }
  for (auto& p : particles) {
    if (p.parent < 0 || p.anchored) continue;
    V3 c = particles[p.chainRoot].carry;
    p.pos = add(p.pos, c);
    p.prev = add(p.prev, c);
  }

  V3 gripNow[2]{};
  float gripOn = gripW > 0 && gripAt ? gripW : 0;
  if (gripOn > 0) {
    V3 hp = gripAt->get_position();
    Q hr = gripAt->get_rotation();
    for (int g = 0; g < 2; g++) gripNow[g] = add(hp, rot(hr, grip[g]));
  }
  float k = dt * 60.0f;
  for (size_t i = 0; i < n; i++) {
    auto& p = particles[i];
    if (p.parent < 0 || p.anchored) {
      p.pos = p.prev = animPos[i];
      continue;
    }
    auto& parentP = particles[p.parent];
    V3 target = add(parentP.pos, sub(animPos[i], animPos[p.parent]));
    auto const& pr = kCategories[p.category];
    float elasticity = pr.elasticity * (1.0f - pr.tipFade * p.along);
    float stiffness = pr.stiffness * (1.0f - pr.tipFade * p.along);
    V3 velocity = mul(sub(p.pos, p.prev), std::pow(1.0f - pr.damping, k));
    float vmax = 4.0f * dt, vl = len(velocity);
    if (vl > vmax) velocity = mul(velocity, vmax / vl);
    p.prev = p.pos;
    p.pos = add(p.pos, add(velocity, v3(0, -pr.gravity * dt * dt, 0)));
    p.pos = add(p.pos, mul(sub(target, p.pos), 1.0f - std::pow(1.0f - elasticity, k)));
    float maxDev = p.restLength * (1.0f - stiffness) * 1.5f;
    V3 dev = sub(p.pos, target);
    float devLen = len(dev);
    if (devLen > maxDev && devLen > 1e-6f) p.pos = add(target, mul(dev, maxDev / devLen));
    if (gripOn > 0 && p.category == 0)
      for (V3 g : gripNow) {
        float f = gripOn * smoothstep(1 - len(sub(animPos[i], g)) / 0.26f) * p.along;
        if (f > 0) p.pos = add(p.pos, mul(sub(g, p.pos), 0.8f * f));
      }
    V3 d = sub(p.pos, parentP.pos);
    float dl = len(d);
    if (dl > 1e-6f) p.pos = add(parentP.pos, mul(d, p.restLength / dl));
    if (p.depth > 1) {
      V3 before = p.pos;
      Collide(p.pos, pr.radius, pr.torsoScale, pr.onBust, groundY);
      p.prev = add(p.prev, sub(p.pos, before));
    } else if (float low = groundY + pr.radius; p.category == 0 && p.pos.y < low && parentP.pos.y > low) {
      V3 before = p.pos, out = flat(sub(p.pos, parentP.pos));
      float drop = parentP.pos.y - low, wide = std::sqrt(std::max(0.0f, p.restLength * p.restLength - drop * drop));
      if (len(out) > 1e-4f) p.pos = add(parentP.pos, add(mul(norm(out), wide), v3(0, -drop, 0)));
      p.prev = add(p.prev, sub(p.pos, before));
    }
  }

  for (auto& p : particles)
    if (!std::isfinite(p.pos.x) || !std::isfinite(p.pos.y) || !std::isfinite(p.pos.z)) {
      needsReset = true;
      return;
    }

  curPos.resize(n);
  applied.resize(n);
  for (size_t i = 0; i < n; i++) {
    auto& p = particles[i];
    Q inherited = Q(0, 0, 0, 1);
    if (p.parent < 0) {
      curPos[i] = animPos[i];
    } else {
      inherited = applied[p.parent];
      curPos[i] = add(curPos[p.parent], rot(inherited, sub(animPos[i], animPos[p.parent])));
    }
    applied[i] = inherited;
    if (!p.turns) continue;
    int c = p.children[0];
    V3 from = rot(inherited, sub(animPos[c], animPos[i]));
    V3 to = sub(particles[c].pos, curPos[i]);
    bool turned = len(from) > 1e-6f && len(to) > 1e-6f;
    Q turn = turned ? FromTo(from, to) : Q(0, 0, 0, 1);
    applied[i] = qmul(turn, inherited);
    if (mathPose) {
      Q parentNow = p.parent < 0 ? anchors[p.anchor].rot : qmul(applied[p.parent], animRot[p.parent]);
      p.t->set_localRotation(qmul(inv(parentNow), qmul(applied[i], animRot[i])));
    } else if (turned) {
      p.t->set_rotation(qmul(turn, p.t->get_rotation()));
    }
  }
}
}
