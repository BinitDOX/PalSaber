#include "Npc/SlapSound.hpp"

#include <algorithm>

#include "Config.hpp"
#include "Npc/SlapWave.hpp"
#include "UnityEngine/AudioClip.hpp"
#include "Npc/VoiceLevel.hpp"
#include "UnityEngine/AudioRolloffMode.hpp"
#include "UnityEngine/AudioSource.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/HideFlags.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/Transform.hpp"
#include "Utils/Guard.hpp"
#include "Utils/Rng.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "logging.hpp"

namespace PalSaber::SlapSound {
namespace {
constexpr int kRate = 44100, kTakes = 3;
SafePtrUnity<UnityEngine::AudioClip> clips[2][kTakes];
SafePtrUnity<UnityEngine::AudioSource> sources[2];
int last[2] = {-1, -1};

UnityEngine::AudioClip* Clip(int hard, int take) {
  auto& clip = clips[hard][take];
  if (clip) return clip.ptr();
  auto wave = SlapWave(kRate, hard ? 0.85f : 0.3f, 11 + take * 7 + hard * 101);
  ArrayW<float> data(wave.size());
  std::copy(wave.begin(), wave.end(), data.begin());
  auto made = UnityEngine::AudioClip::Create("PalSaberSlap", (int)wave.size(), 1, kRate, false).unsafePtr();
  if (!made) return nullptr;
  made->set_hideFlags(UnityEngine::HideFlags::DontUnloadUnusedAsset);
  if (!made->SetData(data, 0)) {
    UnityEngine::Object::Destroy(made);
    return nullptr;
  }
  clip = made;
  return made;
}

UnityEngine::AudioSource* Source(int palm) {
  auto& source = sources[palm];
  if (source) return source.ptr();
  auto go = UnityEngine::GameObject::New_ctor("PalSaberSlap");
  UnityEngine::Object::DontDestroyOnLoad(go);
  auto a = go->AddComponent<UnityEngine::AudioSource*>();
  a->set_playOnAwake(false);
  a->set_ignoreListenerPause(true);
  a->set_spatialBlend(1);
  a->set_dopplerLevel(0);
  a->set_rolloffMode(UnityEngine::AudioRolloffMode::Logarithmic);
  a->set_minDistance(0.8f);
  a->set_maxDistance(10);
  a->set_priority(240);
  source = a;
  return a;
}
}

void Play(M::V3 at, float strength, int palm) {
  auto& config = getPluginConfig();
  float volume = Voice::Slider(config.VoiceVolume.GetValue());
  if (!config.VoiceSounds.GetValue() || volume <= 0.001f || palm < 0 || palm > 1) return;
  Guard("Slap sound", [&] {
    strength = M::clamp01(strength);
    int hard = strength > 0.5f ? 1 : 0;
    int take = Rng::RangeInt(0, last[hard] < 0 ? kTakes - 1 : kTakes - 2);
    if (last[hard] >= 0 && take >= last[hard]) take++;
    last[hard] = take;
    auto clip = Clip(hard, take);
    auto source = clip ? Source(palm) : nullptr;
    if (!source) return;
    source->get_transform()->set_position(at);
    source->set_clip(clip);
    source->set_volume(std::min(1.0f, volume * (0.35f + 0.65f * strength)));
    source->set_pitch((1.06f - 0.10f * strength) * Rng::Range(0.96f, 1.04f));
    source->Play();
  });
}
}
