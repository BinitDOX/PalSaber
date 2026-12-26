#include "Npc/PropPaint.hpp"

#include <string>

#include "Npc/Content.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/Renderer.hpp"
#include "UnityEngine/Shader.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "logging.hpp"

namespace PalSaber::PropPaint {
namespace {
SafePtrUnity<UnityEngine::Shader> ours;
bool looked = false;

UnityEngine::Shader* Ours() {
  if (ours) return ours.ptr();
  if (looked) return nullptr;
  looked = true;
  if (auto paint = Content::Prop("paint"))
    if (auto r = paint->GetComponent<UnityEngine::Renderer*>())
      if (auto m = r->get_sharedMaterial()) ours = m->get_shader();
  if (ours) ((void)0);
  else WARN("PropPaint: prop shader not in the bundle: Standard shader used");
  return ours ? ours.ptr() : nullptr;
}
}

UnityEngine::Material* Make(UnityEngine::Color c, float glow) {
  if (auto s = Ours()) {
    auto m = UnityEngine::Material::New_ctor(s);
    m->set_color(c);
    m->SetFloat(StringW("_Glow"), glow);
    m->set_enableInstancing(true);
    UnityEngine::Object::DontDestroyOnLoad(m);
    return m;
  }
  for (auto name : {"Standard", "Legacy Shaders/Diffuse"}) {
    auto s = UnityEngine::Shader::Find(name);
    if (!s) continue;
    auto m = UnityEngine::Material::New_ctor(s);
    m->set_color(c);
    m->EnableKeyword(StringW("_EMISSION"));
    m->SetColor(StringW("_EmissionColor"), UnityEngine::Color(c.r * 0.2f, c.g * 0.2f, c.b * 0.2f, 1));
    m->set_enableInstancing(true);
    UnityEngine::Object::DontDestroyOnLoad(m);
    return m;
  }
  return nullptr;
}
}
