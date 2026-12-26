#include "Npc/SoftSounds.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>
#include <vector>

#include "Config.hpp"
#include "Core/Song.hpp"
#include "UnityEngine/AudioClip.hpp"
#include "Npc/VoiceLevel.hpp"
#include "UnityEngine/AudioRolloffMode.hpp"
#include "UnityEngine/AudioSource.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/HideFlags.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/Transform.hpp"
#include "Utils/Guard.hpp"
#include "Utils/Rng.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "logging.hpp"

namespace PalSaber::SoftSounds {
using namespace M;
namespace {
constexpr int kRate = 44100, kSources = 3;
constexpr float kTickVolume = 0.22f;
constexpr float kBeepMenu = 0.25f, kBeepMap = 0.12f, kChimeMenu = 0.22f, kChimeMap = 0.12f, kJingleMenu = 0.30f;
constexpr float kChimeChance = 0.4f, kChimeGap = 0.45f;
constexpr int kScale[] = {-5, -3, 0, 2, 4, 7, 9};

enum Kind { kStart, kStop, kChime, kJingle, kTick, kKinds };
SafePtrUnity<UnityEngine::AudioClip> clips[kKinds];
SafePtrUnity<UnityEngine::AudioSource> sources[kSources];
int nextSource = 0, lastDegree = -1;
float lastChime = -1e9f;

void Tone(float* out, int n, float hz, float gain) {
  for (int i = 0; i < n; i++) {
    float t = (float)i / kRate, env = std::min(1.0f, t / 0.004f) * std::min(1.0f, (n - i) / (0.012f * kRate));
    out[i] += gain * env * std::sin(2 * PI * hz * t);
  }
}
std::vector<float> Wave(Kind k) {
  std::vector<float> w;
  if (k == kChime) {
    int n = (int)(0.9f * kRate);
    w.assign(n, 0);
    for (int i = 0; i < n; i++) {
      float t = (float)i / kRate, attack = std::min(1.0f, t / 0.003f), hz = 1046.5f;
      w[i] = attack * (0.55f * std::sin(2 * PI * hz * t) * std::exp(-t * 4.5f) + 0.16f * std::sin(2 * PI * 2 * hz * t) * std::exp(-t * 8) +
                       0.05f * std::sin(2 * PI * 3 * hz * t) * std::exp(-t * 14));
    }
    for (int i = 0; i < 200; i++) w[n - 1 - i] *= i / 200.0f;
    return w;
  }
  if (k == kJingle) {
    int n = (int)(0.7f * kRate);
    w.assign(n, 0);
    constexpr float kAt[] = {0, 0.028f, 0.071f}, kLoud[] = {0.30f, 0.20f, 0.13f}, kHz[] = {2350, 2790, 3140};
    constexpr float kRatio[] = {1, 1.483f, 2.092f, 2.756f}, kPart[] = {1, 0.55f, 0.30f, 0.14f}, kFade[] = {7, 10, 15, 24};
    for (int b = 0; b < 3; b++)
      for (int i = (int)(kAt[b] * kRate); i < n; i++) {
        float t = (float)i / kRate - kAt[b], attack = std::min(1.0f, t / 0.0015f), v = 0;
        for (int p = 0; p < 4; p++) v += kPart[p] * std::sin(2 * PI * kHz[b] * kRatio[p] * t) * std::exp(-t * kFade[p]);
        w[i] += attack * kLoud[b] * v;
      }
    for (int i = 0; i < 400; i++) w[n - 1 - i] *= i / 400.0f;
    return w;
  }
  if (k == kTick) {
    int a = (int)(0.06f * kRate), b = (int)(0.22f * kRate);
    w.assign(a + b, 0);
    Tone(w.data(), a, 1318.5f, 0.4f);
    for (int i = 0; i < b; i++) {
      float t = (float)i / kRate;
      w[a + i] += 0.45f * std::min(1.0f, t / 0.003f) * std::sin(2 * PI * 1975.5f * t) * std::exp(-t * 11);
    }
    for (int i = 0; i < 200; i++) w[a + b - 1 - i] *= i / 200.0f;
    return w;
  }
  int tone = (int)(0.075f * kRate), gap = (int)(0.035f * kRate);
  w.assign(2 * tone + gap, 0);
  float a = k == kStart ? 880 : 1318.5f, b = k == kStart ? 1318.5f : 880;
  Tone(w.data(), tone, a, 0.5f);
  Tone(w.data() + tone + gap, tone, b, 0.5f);
  return w;
}
UnityEngine::AudioClip* Clip(Kind k) {
  if (clips[k]) return clips[k].ptr();
  auto wave = Wave(k);
  ArrayW<float> data(wave.size());
  std::copy(wave.begin(), wave.end(), data.begin());
  auto made = UnityEngine::AudioClip::Create(k == kChime ? "PalSaberChime" : k == kJingle ? "PalSaberJingle" : k == kTick ? "PalSaberTick" : "PalSaberRecBeep", (int)wave.size(), 1, kRate, false).unsafePtr();
  if (!made) return nullptr;
  made->set_hideFlags(UnityEngine::HideFlags::DontUnloadUnusedAsset);
  if (!made->SetData(data, 0)) {
    UnityEngine::Object::Destroy(made);
    return nullptr;
  }
  clips[k] = made;
  return made;
}
UnityEngine::AudioSource* Source() {
  for (int k = 0; k < kSources; k++)
    if (auto& q = sources[(nextSource + k) % kSources]; q && !q->get_isPlaying()) {
      nextSource = (nextSource + k) % kSources;
      break;
    }
  auto& s = sources[nextSource];
  nextSource = (nextSource + 1) % kSources;
  if (s) return s.ptr();
  auto go = UnityEngine::GameObject::New_ctor("PalSaberSoftSound");
  UnityEngine::Object::DontDestroyOnLoad(go);
  auto a = go->AddComponent<UnityEngine::AudioSource*>();
  a->set_playOnAwake(false);
  a->set_spatialBlend(1);
  a->set_dopplerLevel(0);
  a->set_rolloffMode(UnityEngine::AudioRolloffMode::Logarithmic);
  a->set_minDistance(0.6f);
  a->set_maxDistance(8);
  a->set_priority(245);
  s = a;
  return a;
}
float Volume() {
  auto& c = getPluginConfig();
  return c.VoiceSounds.GetValue() ? Voice::Slider(c.VoiceVolume.GetValue()) : 0.0f;
}
void Play(Kind k, V3 at, float volume, float pitch) {
  if (volume <= 0.001f) return;
  Guard("Soft sound", [&] {
    auto clip = Clip(k);
    auto s = clip ? Source() : nullptr;
    if (!s) return;
    s->get_transform()->set_position(at);
    s->set_clip(clip);
    s->set_volume(volume);
    s->set_pitch(pitch);
    s->Play();
    static bool told[kKinds] = {};
    if (!std::exchange(told[k], true))
      ((void)0);
  });
}
bool InMap() { return Song::Current().active; }
}

void Preload() {
  Guard("SoftSounds::Preload", [] {
    for (int k = 0; k < kKinds; k++) Clip((Kind)k);
    for (int i = 0; i < kSources; i++) Source();
  });
}
void RecordStart(V3 at) { Play(kStart, at, Volume() * (InMap() ? kBeepMap : kBeepMenu), 1); }
void RecordStop(V3 at) { Play(kStop, at, Volume() * (InMap() ? kBeepMap : kBeepMenu), 1); }
void Chime(V3 at) {
  float now = UnityEngine::Time::get_realtimeSinceStartup();
  if (now - lastChime < kChimeGap || !Rng::Chance(kChimeChance)) return;
  float v = Volume() * (InMap() ? kChimeMap : kChimeMenu);
  if (v <= 0.001f) return;
  lastChime = now;
  int n = (int)std::size(kScale), d = Rng::RangeInt(0, lastDegree < 0 ? n - 1 : n - 2);
  if (lastDegree >= 0 && d >= lastDegree) d++;
  lastDegree = d;
  Play(kChime, at, v * Rng::Range(0.8f, 1.0f), std::pow(2.0f, kScale[d] / 12.0f));
}
void Tick(V3 at) { Play(kTick, at, Volume() * kTickVolume, 1); }
void Jingle(V3 at, float strength, float pitch) {
  if (InMap()) return;
  Play(kJingle, at, Volume() * kJingleMenu * std::clamp(strength, 0.0f, 1.0f), pitch * Rng::Range(0.98f, 1.02f));
}
}
