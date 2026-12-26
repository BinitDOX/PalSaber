#include "Core/SongVoice.hpp"

#include <sys/resource.h>
#include <unistd.h>

#include <chrono>
#include <condition_variable>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>

#include "Core/VoiceAnalyzer.hpp"
#include "UnityEngine/AudioSettings.hpp"
#include "UnityEngine/Time.hpp"
#include "Utils/Guard.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "logging.hpp"

namespace PalSaber::SongVoice {
float const kSure = VoiceAnalyzer::kSure;
namespace {
using Clock = std::chrono::steady_clock;
constexpr int kSize = VoiceAnalyzer::kSize;
constexpr float kEvery = 1.0f / VoiceAnalyzer::kPerSecond;

float Micros(Clock::time_point since) { return std::chrono::duration<float, std::micro>(Clock::now() - since).count(); }

std::mutex lock;
std::condition_variable wake;
std::unique_ptr<float[]> left, right;
bool fresh = false, restart = false, started = false;
float rate = 48000;
Now result;
float workTotal = 0, workMost = 0;
int worked = 0;

void Work() {
  setpriority(PRIO_PROCESS, gettid(), 10);
  auto l = std::make_unique<float[]>(kSize), r = std::make_unique<float[]>(kSize);
  std::unique_ptr<VoiceAnalyzer> analyzer;
  float madeFor = 0;
  while (true) {
    bool again;
    float rateNow;
    {
      std::unique_lock guard(lock);
      wake.wait(guard, [] { return fresh; });
      fresh = false;
      again = restart;
      restart = false;
      rateNow = rate;
      std::swap(l, left);
      std::swap(r, right);
    }
    auto t = Clock::now();
    if (!analyzer || madeFor != rateNow) analyzer = std::make_unique<VoiceAnalyzer>(madeFor = rateNow);
    else if (again) analyzer->Reset();
    analyzer->Feed(l.get(), r.get());
    float us = Micros(t);
    std::scoped_lock guard(lock);
    if (restart) continue;
    result.on = true;
    result.heard += kEvery;
    result.score = analyzer->Score();
    result.voice = analyzer->Now();
    result.high = analyzer->High();
    result.mouth = analyzer->Mouth();
    result.bright = analyzer->Bright();
    workTotal += us, workMost = std::max(workMost, us), worked++;
  }
}

SafePtr<Array<float>> samples[2];
int song = -1;
float next = 0, asked = -10, copyTotal = 0, copyMost = 0;
int copies = 0;

void Report() {
  std::scoped_lock guard(lock);
  if (copies > 0 && worked > 0)
    ((void)0);
  copyTotal = copyMost = workTotal = workMost = 0;
  copies = worked = 0;
}
}

void Listen(UnityEngine::AudioSource* source, int which) {
  float now = UnityEngine::Time::get_realtimeSinceStartup();
  bool gap = now - asked > 1;
  asked = now;
  if (which != song || gap) {
    Report();
    song = which;
    std::scoped_lock guard(lock);
    restart = true;
    fresh = false;
    result = {};
  }
  if (now < next || !source) return;
  next = std::max(next + kEvery, now);
  Guard("SongVoice", [&] {
    if (!source->get_isPlaying()) return;
    auto t = Clock::now();
    for (auto& s : samples)
      if (!s) s = Array<float>::NewLength(kSize);
    for (int c : {0, 1}) source->GetOutputData(ArrayW<float, Array<float>*>(samples[c].ptr()), c);
    {
      std::scoped_lock guard(lock);
      if (!started) {
        started = true;
        left = std::make_unique<float[]>(kSize), right = std::make_unique<float[]>(kSize);
        rate = (float)UnityEngine::AudioSettings::get_outputSampleRate();
        std::thread(Work).detach();
      }
      std::memcpy(left.get(), samples[0]->_values, kSize * sizeof(float));
      std::memcpy(right.get(), samples[1]->_values, kSize * sizeof(float));
      fresh = true;
    }
    wake.notify_one();
    float us = Micros(t);
    copyTotal += us, copyMost = std::max(copyMost, us), copies++;
  });
}

Now Current() {
  if (UnityEngine::Time::get_realtimeSinceStartup() - asked > 0.5f) return {};
  std::scoped_lock guard(lock);
  return result;
}
}
