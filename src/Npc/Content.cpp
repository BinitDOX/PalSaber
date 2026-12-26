#include "Core/Paths.hpp"
#include "Npc/Content.hpp"
#include "Core/Characters.hpp"

#include <chrono>
#include <filesystem>

#include "Config.hpp"
#include "System/Action_1.hpp"
#include "UnityEngine/AssetBundle.hpp"
#include "UnityEngine/AssetBundleCreateRequest.hpp"
#include "UnityEngine/AsyncOperation.hpp"
#include "custom-types/shared/delegate.hpp"
#include "beatsaber-hook/shared/utils/il2cpp-utils.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "logging.hpp"

namespace PalSaber::Content {
namespace {
std::string const kBundlePath = Paths::Assets() + "palsaber";

SafePtrUnity<UnityEngine::AssetBundle> bundle;
bool triedLoad = false;
std::vector<std::string> assetPaths;
SafePtr<UnityEngine::AssetBundleCreateRequest> request;
SafePtr<UnityEngine::AssetBundleCreateRequest> keptRequest;
std::chrono::steady_clock::time_point requestAt;
std::vector<std::function<void()>> waiting;

void Took(UnityEngine::AssetBundle* b) {
  bundle = b;
  for (auto name : b->GetAllAssetNames()) assetPaths.emplace_back(static_cast<std::string>(name));
}

void Finish(char const* how) {
  if (!request) return;
  auto started = std::chrono::steady_clock::now();
  auto r = request.ptr();
  request = nullptr, triedLoad = true;
  UnityEngine::AssetBundle* b = nullptr;
  try {
    b = r->get_assetBundle().unsafePtr();
  } catch (...) {
    b = nullptr;
  }
  if (!b) {
    ERROR("Asset bundle: background load of {} failed", kBundlePath);
  } else {
    try {
      Took(b);
    } catch (...) {
      ERROR("Asset bundle: contents unreadable");
    }
    auto now = std::chrono::steady_clock::now();
  }
  auto then = std::move(waiting);
  waiting.clear();
  for (auto& f : then) {
    try {
      f();
    } catch (...) {
      ERROR("Asset bundle: callback after loading failed");
    }
  }
}

UnityEngine::AssetBundle* Bundle() {
  if (request) Finish("needed before completion, loaded synchronously");
  if (bundle) return bundle.ptr();
  if (triedLoad) return nullptr;
  triedLoad = true;
  std::error_code ec;
  if (!std::filesystem::exists(kBundlePath, ec)) {
    WARN("Asset bundle: {} not found: placeholder used", kBundlePath);
    return nullptr;
  }
  auto started = std::chrono::steady_clock::now();
  auto b = UnityEngine::AssetBundle::LoadFromFile(kBundlePath);
  if (!b) {
    ERROR("Asset bundle: load of {} failed", kBundlePath);
    return nullptr;
  }
  Took(b.ptr());
  return bundle.ptr();
}

std::string Stem(std::string const& path) { return std::filesystem::path(path).stem().string(); }

UnityEngine::GameObject* LoadPrefab(std::string const& folder, std::string const& name) {
  auto b = Bundle();
  if (!b) return nullptr;
  for (auto& p : assetPaths) {
    if (p.find(folder) == std::string::npos || p.ends_with(".prefab") == false || Stem(p) != name) continue;
    auto obj = b->LoadAsset(p, csTypeOf(UnityEngine::GameObject*));
    if (obj) return reinterpret_cast<UnityEngine::GameObject*>(obj.ptr());
  }
  WARN("Asset bundle: prefab '{}' not found", name);
  return nullptr;
}
}

std::vector<std::string> Characters() {
  std::vector<std::string> out;
  if (!Bundle()) return out;
  for (auto& p : assetPaths)
    if (p.find("/characters/") != std::string::npos && p.ends_with(".prefab")) out.push_back(Stem(p));
  return out;
}

UnityEngine::GameObject* Character(std::string const& name) { return LoadPrefab("/characters/", name); }

std::string DisplayName(std::string const& name) { return Characters::DisplayName(name); }
std::string NameForDisplay(std::string const& display) { return Characters::ModelOf(display); }
UnityEngine::GameObject* Prop(std::string const& name) { return LoadPrefab("/props/", name); }

void Preload() {
}

bool Ready() { return !request; }

void WhenReady(std::function<void()> then) {
  if (Ready()) return then();
  waiting.push_back(std::move(then));
}
}
