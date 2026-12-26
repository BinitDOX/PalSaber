#include <array>
#include <string>
#include <vector>

#include "Npc/Body.hpp"
#include "UnityEngine/Collider.hpp"
#include "UnityEngine/Color.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Light.hpp"
#include "UnityEngine/Material.hpp"
#include "UnityEngine/MeshRenderer.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/PrimitiveType.hpp"
#include "UnityEngine/Shader.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "logging.hpp"

namespace PalSaber {
using namespace M;
using UnityEngine::Color;
using UnityEngine::PrimitiveType;
using UnityEngine::Transform;

namespace {
UnityEngine::Shader* PickShader() {
  static bool logged = false;
  UnityEngine::Shader* chosen = nullptr;
  for (auto name : {"Standard", "Legacy Shaders/Diffuse"}) {
    auto s = UnityEngine::Shader::Find(name);
    if (!logged) ((void)0);
    if (s && !chosen) chosen = s.ptr();
  }
  logged = true;
  return chosen;
}

Transform* Empty(Transform* parent, V3 pos, std::string const& name) {
  auto go = UnityEngine::GameObject::New_ctor(name);
  auto t = go->get_transform();
  t->SetParent(parent, false);
  t->set_localPosition(pos);
  return t;
}

class PlaceholderBody : public Body {
 public:
  explicit PlaceholderBody(Transform* parent) {
    const Color body{0.75f, 0.88f, 1.0f, 0}, skin{1.0f, 0.93f, 0.86f, 0}, dark{0.05f, 0.05f, 0.08f, 0},
        wood{0.80f, 0.58f, 0.38f, 0}, legs{0.50f, 0.55f, 0.80f, 0};
    auto bodyM = Mat(body), skinM = Mat(skin), darkM = Mat(dark), woodM = Mat(wood), legsM = Mat(legs);
    const Q none = euler(0, 0, 0);
    root = Empty(parent, v3(0, 0, 0), "PlaceholderBody");
    Transform* r = root.ptr();

    Prim(PrimitiveType::Cube, r, v3(0, 0.45f, 0), v3(0.46f, 0.05f, 0.46f), none, woodM, "Seat");
    Prim(PrimitiveType::Cube, r, v3(0, 0.76f, -0.21f), v3(0.46f, 0.6f, 0.04f), none, woodM, "Back");
    for (float x : {-0.2f, 0.2f})
      for (float z : {-0.2f, 0.2f}) Prim(PrimitiveType::Cube, r, v3(x, 0.21f, z), v3(0.04f, 0.42f, 0.04f), none, woodM, "Leg");

    torso = Prim(PrimitiveType::Capsule, r, v3(0, 0.79f, -0.04f), v3(0.34f, 0.31f, 0.24f), none, bodyM, "Torso");
    torsoScale = torso->get_localScale();
    for (float x : {-0.1f, 0.1f}) {
      Prim(PrimitiveType::Capsule, r, v3(x, 0.53f, 0.12f), v3(0.13f, 0.22f, 0.13f), euler(90, 0, 0), legsM, "Thigh");
      Prim(PrimitiveType::Capsule, r, v3(x, 0.27f, 0.33f), v3(0.11f, 0.24f, 0.11f), none, legsM, "Shin");
    }
    for (float x : {-0.21f, 0.21f})
      Prim(PrimitiveType::Capsule, r, v3(x, 0.8f, 0.06f), v3(0.09f, 0.26f, 0.09f), euler(-35, 0, x < 0 ? -8.f : 8.f),
           bodyM, "Arm");

    auto fill = Empty(r, v3(0.3f, 1.6f, 1.0f), "FillLight")->get_gameObject()->AddComponent<UnityEngine::Light*>();
    fill->set_color(Color{1.0f, 0.97f, 0.92f, 1});
    fill->set_intensity(1.6f);

    neck = Empty(r, v3(0, 1.08f, -0.04f), "NeckPivot");
    neckBase = neck->get_localPosition();
    Prim(PrimitiveType::Sphere, neck.ptr(), v3(0, 0.14f, 0), v3(0.24f, 0.25f, 0.24f), none, skinM, "Head");
    for (int i = 0; i < 2; i++) {
      float x = i == 0 ? -0.045f : 0.045f;
      eyes[i] = Prim(PrimitiveType::Sphere, neck.ptr(), v3(x, 0.16f, 0.105f), v3(0.035f, 0.045f, 0.02f), none, darkM, "Eye");
    }
    eyeScale = eyes[0]->get_localScale();
  }

  ~PlaceholderBody() override {
    if (root) UnityEngine::Object::Destroy(root->get_gameObject());
    for (auto& m : materials)
      if (m) UnityEngine::Object::Destroy(m.ptr());
  }

  Transform* Root() override { return root ? root.ptr() : nullptr; }
  Transform* HeadPivot() override { return neck ? neck.ptr() : nullptr; }
  bool Alive() override { return root && torso && neck && eyes[0] && eyes[1]; }
  void SetVisible(bool v) override {
    if (root) root->get_gameObject()->SetActive(v);
  }
  void ApplyHead(Q r) override {
    if (neck) neck->set_localRotation(r);
  }
  void ApplyBlink(float c) override {
    for (auto& e : eyes)
      if (e) e->set_localScale(v3(eyeScale.x, eyeScale.y * (1.0f - 0.9f * c), eyeScale.z));
  }
  void ApplyBreath(float b) override {
    if (torso)
      torso->set_localScale(
          v3(torsoScale.x * (1 + 0.012f * b), torsoScale.y * (1 + 0.015f * b), torsoScale.z * (1 + 0.02f * b)));
    if (neck) neck->set_localPosition(add(neckBase, v3(0, 0.006f * b, 0)));
  }

 private:
  UnityEngine::Material* Mat(Color c) {
    auto shader = PickShader();
    if (!shader) return nullptr;
    auto mat = UnityEngine::Material::New_ctor(shader);
    mat->set_color(c);
    materials.emplace_back(mat);
    return mat;
  }

  Transform* Prim(PrimitiveType type, Transform* parent, V3 pos, V3 scale, Q rotation, UnityEngine::Material* mat,
                  std::string const& name) {
    auto go = UnityEngine::GameObject::CreatePrimitive(type);
    go->set_name(name);
    if (auto col = go->GetComponent<UnityEngine::Collider*>()) UnityEngine::Object::DestroyImmediate(col);
    auto t = go->get_transform();
    t->SetParent(parent, false);
    t->set_localPosition(pos);
    t->set_localRotation(rotation);
    t->set_localScale(scale);
    if (mat) go->GetComponent<UnityEngine::MeshRenderer*>()->set_sharedMaterial(mat);
    return t;
  }

  SafePtrUnity<Transform> root, torso, neck;
  std::array<SafePtrUnity<Transform>, 2> eyes;
  std::vector<SafePtrUnity<UnityEngine::Material>> materials;
  V3 torsoScale, neckBase, eyeScale;
};
}

Body* CreatePlaceholderBody(Transform* parent) { return new PlaceholderBody(parent); }
}
