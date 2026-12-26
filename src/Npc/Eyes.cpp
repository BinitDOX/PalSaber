#include "Npc/Eyes.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

#include "UnityEngine/Animator.hpp"
#include "UnityEngine/HumanBodyBones.hpp"
#include "UnityEngine/Mesh.hpp"
#include "Utils/Rng.hpp"
#include "logging.hpp"

using namespace PalSaber::M;

namespace PalSaber {
namespace {
std::string Squash(std::string const& s) {
  std::string out;
  for (unsigned char c : s)
    if (c != ' ' && c != '_' && c != '.' && c != '-') out += (char)std::tolower(c);
  return out;
}
bool EndsWith(std::string const& s, char const* tail) {
  std::string t = tail;
  return s.size() >= t.size() && s.compare(s.size() - t.size(), t.size(), t) == 0;
}
V3 Cross(V3 a, V3 b) { return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
}

bool ParseEyeLookShape(std::string const& name, int& axis, float& sign) {
  std::string s = Squash(name);
  auto p = s.find("eyelook");
  if (p != std::string::npos) {
    std::string rest = s.substr(p + 7);
    bool left = EndsWith(rest, "left") || EndsWith(rest, "l");
    bool right = EndsWith(rest, "right") || EndsWith(rest, "r");
    if (rest.rfind("up", 0) == 0) return axis = 1, sign = 1, true;
    if (rest.rfind("down", 0) == 0) return axis = 1, sign = -1, true;
    bool in = rest.rfind("in", 0) == 0, out = rest.rfind("out", 0) == 0;
    if (!(in || out) || left == right) return false;
    axis = 0;
    sign = (left == in) ? 1.0f : -1.0f;
    return true;
  }
  if (s.find("look") == std::string::npos) return false;
  if (EndsWith(s, "left")) return axis = 0, sign = -1, true;
  if (EndsWith(s, "right")) return axis = 0, sign = 1, true;
  if (EndsWith(s, "up")) return axis = 1, sign = 1, true;
  if (EndsWith(s, "down")) return axis = 1, sign = -1, true;
  return false;
}

namespace {
std::vector<UnityEngine::Transform*> FindEyeBones(UnityEngine::Transform* head, UnityEngine::Transform* slot, bool left,
                                                  std::vector<std::string> const& named) {
  std::vector<UnityEngine::Transform*> out;
  static char const* const leftNames[] = {"lefteye", "eyel", "leye", "eyeleft", "eyeballl", "lefteyeball", "左目"};
  static char const* const rightNames[] = {"righteye", "eyer", "reye", "eyeright", "eyeballr", "righteyeball", "右目"};
  for (int i = 0, n = head->get_childCount(); i < n; i++) {
    auto c = head->GetChild(i);
    if (!c) continue;
    std::string name = c->get_name();
    bool hit = false;
    if (!named.empty()) {
      for (auto& w : named) hit |= name == w;
    } else {
      std::string s = Squash(name);
      for (auto w : left ? leftNames : rightNames) hit |= s == w;
    }
    if (hit) out.push_back(c);
  }
  if (out.empty() && slot) out.push_back(slot);
  return out;
}
}

void Eyes::Build(UnityEngine::GameObject* character, EyeSettings const& settings) {
  cfg = settings;
  kind = Kind::None;
  shapes.clear();
  head.clear();
  for (auto& e : eyes) {
    e.bones.clear();
    e.yaw = e.pitch = 0;
  }
  boneNames.clear();
  shapeYaw = shapePitch = 0;
  if (!character) return;
  auto root = character->get_transform();
  V3 up0 = root->get_up();
  auto anim = character->GetComponentInChildren<UnityEngine::Animator*>();
  if (anim && anim->get_isHuman()) {
    if (auto h = anim->GetBoneTransform(UnityEngine::HumanBodyBones::Head)) {
      head = h.ptr();
      Q hr = h->get_rotation();
      auto ls = FindEyeBones(h, anim->GetBoneTransform(UnityEngine::HumanBodyBones::LeftEye), true, cfg.left);
      auto rs = FindEyeBones(h, anim->GetBoneTransform(UnityEngine::HumanBodyBones::RightEye), false, cfg.right);
      UnityEngine::Transform* l = ls.empty() ? nullptr : ls[0];
      UnityEngine::Transform* r = rs.empty() ? nullptr : rs[0];
      V3 across = (l && r) ? rot(inv(hr), sub(r->get_position(), l->get_position())) : v3(0, 0, 0);
      if (len(across) > 0.005f) {
        V3 rightL = norm(across);
        V3 upL = rot(inv(hr), up0);
        headFwdL = norm(Cross(rightL, upL));
        headUpL = norm(Cross(headFwdL, rightL));
      }
      if (len(across) > 0.005f && l != r) {
        for (int i = 0; i < 2; i++)
          for (auto t : i == 0 ? ls : rs) {
            eyes[i].bones.push_back({t, qmul(inv(hr), t->get_rotation())});
            boneNames += (boneNames.empty() ? "" : ", ") + std::string(t->get_name());
          }
        kind = Kind::Bones;
      }
    }
  }
  if (kind == Kind::None) {
    for (auto smr : character->GetComponentsInChildren<UnityEngine::SkinnedMeshRenderer*>(true)) {
      auto mesh = smr->get_sharedMesh();
      if (!mesh) continue;
      int n = mesh->get_blendShapeCount();
      for (int i = 0; i < n; i++) {
        int axis = 0;
        float sign = 1;
        if (ParseEyeLookShape(std::string(mesh->GetBlendShapeName(i)), axis, sign)) shapes.push_back({smr, i, axis, sign});
      }
    }
    if (!shapes.empty()) kind = Kind::Shapes;
  }
  if (!cfg.enabled) kind = Kind::None;
}

std::string Eyes::Describe() const {
  char buf[112];
  snprintf(buf, sizeof buf, " (yaw +-%.0f, up %.0f, down %.0f, gain %.2f%s%s)", cfg.yawRange, cfg.upRange, cfg.downRange, cfg.gain,
           cfg.invertYaw ? ", yaw inverted" : "", cfg.invertPitch ? ", pitch inverted" : "");
  switch (kind) {
    case Kind::Bones: return "eye bones " + boneNames + buf;
    case Kind::Shapes: return "look blendshapes (" + std::to_string(shapes.size()) + ")" + buf;
    case Kind::None: break;
  }
  return cfg.enabled ? "none, head only" : "off by face override";
}

bool Eyes::HeadFrame(Input const& in, V3& fwd, V3& up, V3& right) const {
  if (kind == Kind::Bones) {
    if (!head) return false;
    Q hr = head->get_rotation();
    fwd = norm(rot(hr, headFwdL));
    V3 u = rot(hr, headUpL);
    u = sub(u, mul(fwd, dot(u, fwd)));
    if (len(u) < 0.1f) return false;
    up = norm(u);
  } else {
    if (!in.hasHeadFrame) return false;
    fwd = rot(in.headFrame, v3(0, 0, 1));
    up = rot(in.headFrame, v3(0, 1, 0));
  }
  right = rot(Q::LookRotation(fwd, up), v3(1, 0, 0));
  return true;
}

void Eyes::Angles(V3 from, V3 target, V3 fwd, V3 up, V3 right, float& yaw, float& pitch) const {
  V3 d = sub(target, from);
  if (len(d) < 1e-4f) {
    yaw = pitch = 0;
    return;
  }
  d = norm(d);
  float x = dot(d, right), y = dot(d, up), z = dot(d, fwd);
  yaw = std::atan2(x, z) * RAD;
  pitch = std::atan2(y, std::sqrt(x * x + z * z)) * RAD;
}

void Eyes::ClampAngles(float& yaw, float& pitch) const {
  yaw = clamp(yaw, -cfg.yawRange, cfg.yawRange);
  pitch = clamp(pitch, -cfg.downRange, cfg.upRange);
}

void Eyes::Update(Input const& in) {
  shifted = false;
  if (kind == Kind::None || in.dt <= 0) return;
  V3 fwd, up, right;
  if (!HeadFrame(in, fwd, up, right)) return;
  float dt = in.dt;
  bool bones = kind == Kind::Bones && !eyes[0].bones.empty() && !eyes[1].bones.empty() && eyes[0].bones[0].t && eyes[1].bones[0].t;
  V3 eyePos[2];
  if (bones) {
    eyePos[0] = eyes[0].bones[0].t->get_position();
    eyePos[1] = eyes[1].bones[0].t->get_position();
  } else if (head) {
    eyePos[0] = eyePos[1] = add(head->get_position(), add(mul(up, 0.07f), mul(fwd, 0.08f)));
  } else {
    return;
  }
  V3 mid = mul(add(eyePos[0], eyePos[1]), 0.5f);

  Mode mode = forced;
  V3 target = in.lookTarget;
  bool player = in.atPlayer;
  if (mode == Mode::Player) target = in.playerHead, player = true;
  if (mode == Mode::Forward) target = add(mid, mul(fwd, 3)), player = false;
  if (player) {
    fixationTimer -= dt;
    if (fixationTimer <= 0) {
      fixation = Rng::Chance(0.12f) ? 2 : (fixation == 2 ? Rng::RangeInt(0, 1) : (Rng::Chance(0.75f) ? 1 - fixation : fixation));
      fixationTimer = Rng::Range(0.6f, 2.0f) * (1.4f - 0.4f * in.alertness);
    }
    V3 toUs = flat(sub(mid, in.playerHead));
    V3 side = len(toUs) > 1e-3f ? norm(v3(toUs.z, 0, -toUs.x)) : v3(1, 0, 0);
    target = fixation == 2 ? add(in.playerHead, v3(0, -0.075f, 0))
                           : add(in.playerHead, mul(side, fixation == 0 ? 0.032f : -0.032f));
  }

  sinceJump += dt;
  if (!haveHeld) heldTarget = target, haveHeld = true;
  {
    float y0, p0, y1, p1;
    Angles(mid, heldTarget, fwd, up, right, y0, p0);
    Angles(mid, target, fwd, up, right, y1, p1);
    float dy = y1 - y0;
    if (std::hypot(dy, p1 - p0) <= 2.0f) {
      heldTarget = target;
    } else {
      int sign = dy > 0 ? 1 : -1;
      if (!(std::abs(dy) > 2.0f && sign == -jumpSign && sinceJump < 0.35f)) {
        heldTarget = target;
        if (std::abs(dy) > 2.0f) jumpSign = sign;
        sinceJump = 0;
      }
    }
  }
  target = heldTarget;

  glanceTimer -= dt;
  if (glanceLeft > 0) {
    glanceLeft -= dt;
  } else if (glanceTimer <= 0) {
    glanceTimer = Rng::Range(3.0f, 7.0f) * (1.6f - 0.6f * in.alertness) * (1.0f - 0.45f * in.shyness);
    if (Rng::Chance(player ? 0.75f : 0.55f)) {
      glanceLeft = Rng::Range(0.5f, 1.2f) * (1.0f + 0.6f * in.shyness);
      float a = Rng::Range(13.0f, 22.0f);
      if (Rng::Chance(0.25f + 0.6f * in.shyness)) {
        glanceYaw = Rng::Chance(0.5f) ? 0.55f * a : -0.55f * a;
        glancePitch = -Rng::Range(10.0f, 17.0f);
      } else {
        glanceYaw = Rng::Chance(0.5f) ? a : -a;
        glancePitch = Rng::Jitter(6.0f);
      }
    }
  }
  microTimer -= dt;
  if (microTimer <= 0) {
    microTimer = Rng::Range(0.5f, 2.0f);
    microYaw = Rng::Jitter(0.9f);
    microPitch = Rng::Jitter(0.6f);
  }
  driftTimer -= dt;
  if (driftTimer <= 0) {
    driftTimer = Rng::Range(0.3f, 0.8f);
    driftYaw = Rng::Jitter(0.5f);
    driftPitch = Rng::Jitter(0.4f);
  }
  driftYawNow += (driftYaw - driftYawNow) * damp(2.0f, dt);
  driftPitchNow += (driftPitch - driftPitchNow) * damp(2.0f, dt);
  float midYaw, midPitch;
  Angles(mid, target, fwd, up, right, midYaw, midPitch);
  bool behind = std::abs(midYaw) > 100.0f;
  if (!behind && std::abs(midYaw) > 5.0f) lastSide = midYaw > 0 ? 1 : -1;
  float addYaw = microYaw + driftYawNow + (glanceLeft > 0 ? glanceYaw : 0);
  float addPitch = microPitch + driftPitchNow + (glanceLeft > 0 ? glancePitch : 0);

  bool fixed = mode == Mode::Left || mode == Mode::Right || mode == Mode::Up || mode == Mode::Down;
  float fixedYaw = mode == Mode::Left ? -cfg.yawRange : mode == Mode::Right ? cfg.yawRange : 0;
  float fixedPitch = mode == Mode::Up ? cfg.upRange : mode == Mode::Down ? -cfg.downRange : 0;
  bool off = mode == Mode::Off;

  float k = damp(40.0f, dt);
  float sY = cfg.invertYaw ? -1.0f : 1.0f, sP = cfg.invertPitch ? -1.0f : 1.0f;
  float desiredMidYaw = 0, desiredMidPitch = 0;
  if (bones) {
    Q hr = head->get_rotation();
    Q frame = Q::LookRotation(fwd, up);
    for (int i = 0; i < 2; i++) {
      auto& e = eyes[i];
      float yaw = 0, pitch = 0;
      if (fixed) yaw = fixedYaw, pitch = fixedPitch;
      else if (behind) yaw = lastSide * cfg.yawRange, pitch = midPitch;
      else if (!off) {
        Angles(eyePos[i], target, fwd, up, right, yaw, pitch);
        yaw += addYaw;
        pitch += addPitch;
      }
      ClampAngles(yaw, pitch);
      desiredMidYaw += 0.5f * yaw;
      desiredMidPitch += 0.5f * pitch;
      e.yaw += (yaw - e.yaw) * k;
      e.pitch += (pitch - e.pitch) * k;
      float y = sY * cfg.gain * e.yaw * DEG, p = sP * cfg.gain * e.pitch * DEG;
      V3 dir = add(add(mul(fwd, std::cos(p) * std::cos(y)), mul(right, std::cos(p) * std::sin(y))), mul(up, std::sin(p)));
      Q delta = qmul(Q::LookRotation(dir, up), inv(frame));
      for (auto& b : e.bones)
        if (b.t) b.t->set_rotation(qmul(delta, qmul(hr, b.relHead)));
    }
  } else {
    float yaw = 0, pitch = 0;
    if (fixed) yaw = fixedYaw, pitch = fixedPitch;
    else if (behind) yaw = lastSide * cfg.yawRange, pitch = midPitch;
    else if (!off) {
      Angles(mid, target, fwd, up, right, yaw, pitch);
      yaw += addYaw;
      pitch += addPitch;
    }
    ClampAngles(yaw, pitch);
    desiredMidYaw = yaw;
    desiredMidPitch = pitch;
    shapeYaw += (yaw - shapeYaw) * k;
    shapePitch += (pitch - shapePitch) * k;
    for (auto& s : shapes) {
      if (!s.smr) continue;
      float a = s.axis == 0 ? sY * shapeYaw : sP * shapePitch;
      float range = s.axis == 0 ? cfg.yawRange : (s.sign > 0 ? cfg.upRange : cfg.downRange);
      float w = clamp01(s.sign * a / std::max(1.0f, range));
      if (std::abs(w - s.last) < 0.005f) continue;
      s.last = w;
      s.smr->SetBlendShapeWeight(s.index, w * 100.0f);
    }
  }
  float jump = std::hypot(desiredMidYaw - lastYaw, desiredMidPitch - lastPitch);
  if (jump > 8.0f) shifted = true;
  lastYaw = desiredMidYaw;
  lastPitch = desiredMidPitch;
}
}
