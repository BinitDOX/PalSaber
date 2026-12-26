#include "Interop/TriickSaber.hpp"

#include <dlfcn.h>

#include "logging.hpp"
#include "scotland2/shared/modloader.h"

namespace PalSaber::Interop::TriickSaber {
namespace {
constexpr int kMinApiVersion = 1;
constexpr int kStateNone = -1;
using ApiVersionFn = int (*)();
using IsEnabledFn = bool (*)();
using GetSaberStateFn = int (*)(int hand);
using IsSpinActiveFn = bool (*)(int hand);
using GetThrownSaberFn = bool (*)(int hand, float* pos3, float* vel3);
using SetSuppressedFn = void (*)(int hand, bool suppressed);
using IsSuppressedFn = bool (*)(int hand);
using ClaimThrownSaberFn = bool (*)(int hand);

struct Api {
  bool loaded = false;
  int version = 0;
  IsEnabledFn isEnabled = nullptr;
  GetSaberStateFn getSaberState = nullptr;
  IsSpinActiveFn isSpinActive = nullptr;
  GetThrownSaberFn getThrownSaber = nullptr;
  SetSuppressedFn setSuppressed = nullptr;
  IsSuppressedFn isSuppressed = nullptr;
  ClaimThrownSaberFn claimThrownSaber = nullptr;
};

bool ourSuppression[2] = {false, false};

void* FindViaModloader() {
  void* sl2 = dlopen("libsl2.so", RTLD_NOLOAD | RTLD_NOW);
  if (!sl2) return nullptr;
  using GetModFn = CModResult (*)(CModInfo*, CMatchType);
  auto getMod = reinterpret_cast<GetModFn>(dlsym(sl2, "modloader_get_mod"));
  if (!getMod) return nullptr;
  CModInfo info{.id = "TriickSaber", .version = nullptr, .version_long = 0};
  return getMod(&info, MatchType_IdOnly).handle;
}

template <typename T>
T Sym(void* lib, char const* name) {
  return reinterpret_cast<T>(dlsym(lib, name));
}

Api Lookup() {
  Api api;
  void* lib = dlopen("libTriickSaber.so", RTLD_NOLOAD | RTLD_NOW);
  if (!lib) lib = FindViaModloader();
  if (!lib) {
    return api;
  }
  api.loaded = true;

  auto apiVersion = Sym<ApiVersionFn>(lib, "triicksaber_api_version");
  if (!apiVersion) {
    WARN("TriickSaber: no interop API: saber stealing disabled");
    return api;
  }
  int version = apiVersion();
  if (version < kMinApiVersion) {
    WARN("TriickSaber: API v{} older than v{}: saber stealing disabled", version, kMinApiVersion);
    return api;
  }
  api.isEnabled = Sym<IsEnabledFn>(lib, "triicksaber_is_enabled");
  api.getSaberState = Sym<GetSaberStateFn>(lib, "triicksaber_get_saber_state");
  api.isSpinActive = Sym<IsSpinActiveFn>(lib, "triicksaber_is_spin_active");
  api.getThrownSaber = Sym<GetThrownSaberFn>(lib, "triicksaber_get_thrown_saber");
  api.setSuppressed = Sym<SetSuppressedFn>(lib, "triicksaber_set_suppressed");
  api.isSuppressed = Sym<IsSuppressedFn>(lib, "triicksaber_is_suppressed");
  api.claimThrownSaber = Sym<ClaimThrownSaberFn>(lib, "triicksaber_claim_thrown_saber");
  if (!api.isEnabled || !api.getSaberState || !api.isSpinActive || !api.getThrownSaber || !api.setSuppressed ||
      !api.isSuppressed || !api.claimThrownSaber) {
    WARN("TriickSaber: API v{} incomplete: saber stealing disabled", version);
    return Api{.loaded = true};
  }
  api.version = version;
  return api;
}

Api const& Get() {
  static Api const api = Lookup();
  return api;
}

bool Ok() { return Get().version > 0; }
bool ValidHand(Hand hand) { return hand == Hand::Left || hand == Hand::Right; }
}

bool Available() { return Ok(); }
bool LoadedWithoutApi() { return Get().loaded && !Ok(); }
int ApiVersion() { return Get().version; }
bool Enabled() { return Ok() && Get().isEnabled(); }

SaberState State(Hand hand) {
  if (!Ok()) return SaberState::None;
  int s = Get().getSaberState(static_cast<int>(hand));
  return (s >= kStateNone && s <= static_cast<int>(SaberState::Claimed)) ? static_cast<SaberState>(s)
                                                                        : SaberState::None;
}

bool Spinning(Hand hand) { return Ok() && Get().isSpinActive(static_cast<int>(hand)); }

bool Busy(Hand hand) {
  if (!Ok()) return false;
  SaberState s = State(hand);
  return s == SaberState::Thrown || s == SaberState::Returning || Spinning(hand);
}

bool InFlight(Hand hand, UnityEngine::Vector3* pos, UnityEngine::Vector3* vel) {
  if (!Ok()) return false;
  float p[3], v[3];
  if (!Get().getThrownSaber(static_cast<int>(hand), p, v)) return false;
  if (pos) *pos = UnityEngine::Vector3(p[0], p[1], p[2]);
  if (vel) *vel = UnityEngine::Vector3(v[0], v[1], v[2]);
  return true;
}

void SetSuppressed(Hand hand, bool suppressed) {
  if (!Ok() || !ValidHand(hand)) return;
  Get().setSuppressed(static_cast<int>(hand), suppressed);
  ourSuppression[static_cast<int>(hand)] = suppressed;
}

bool Suppressed(Hand hand) { return Ok() && Get().isSuppressed(static_cast<int>(hand)); }

bool ClaimThrown(Hand hand) {
  if (!Ok() || !ValidHand(hand) || !Get().claimThrownSaber(static_cast<int>(hand))) return false;
  ourSuppression[static_cast<int>(hand)] = true;
  return true;
}

void ReleaseAll() {
  for (Hand hand : {Hand::Left, Hand::Right})
    if (ourSuppression[static_cast<int>(hand)]) SetSuppressed(hand, false);
}
}
