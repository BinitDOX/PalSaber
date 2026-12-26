#include "Core/SealedFiles.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

#include "Core/Seal.hpp"
#include "Utils/ReadFile.hpp"
#include "Utils/SyncedFile.hpp"
#include "Utils/Thread.hpp"
#include "logging.hpp"

namespace PalSaber::SealedFiles {
namespace {
struct Shared {
  std::mutex m;
  std::condition_variable work;
  std::vector<std::string> wanted;
  std::map<std::string, Seal::Loaded> got;
  std::deque<std::function<void()>> jobs;
  std::map<std::string, std::string> newest;
  std::map<std::string, bool> blocked;
  int busy = 0;
  std::condition_variable idle;
  std::map<std::string, int> generation;
  std::map<std::string, std::function<void()>> retake;
  std::map<std::string, int> retaken;
  bool started = false;
  bool plain = false;
  bool sealedFolder = false;
};
Shared& S() {
  static auto* s = new Shared;
  return *s;
}

Seal::Loaded ReadPlain(std::string const& p) {
  std::error_code ec;
  if (SealedFolder() || std::filesystem::exists(p + ".sealed", ec)) return {Seal::State::ReadOnly, ""};
  std::string text;
  Read r = ReadUpTo(p, Seal::kMostRead, text);
  if (r == Read::Missing) return {Seal::State::Fresh, ""};
  if (r != Read::Ok) return WARN("SealedFiles: {} {}: read-only this session", p.substr(p.rfind('/') + 1), Why(r)), Seal::Loaded{Seal::State::ReadOnly, ""};
  return {Seal::State::Loaded, std::move(text)};
}
void ReadAll() {
  std::vector<std::string> paths;
  bool plain;
  {
    std::lock_guard l(S().m);
    paths = S().wanted, plain = S().plain;
  }
  for (auto const& p : paths) {
    Seal::Loaded r = plain ? ReadPlain(p) : Seal::Load(p);
    std::lock_guard l(S().m);
    S().got[p] = r;
  }
}
std::vector<std::string> rereading;
void ReadAgain() {
  std::vector<std::string> paths;
  {
    std::lock_guard l(S().m);
    paths = rereading;
  }
  for (auto const& p : paths) {
    Seal::Loaded r = Seal::Load(p);
    std::lock_guard l(S().m);
    if (r.state == Seal::State::Locked) continue;
    S().got[p] = r, S().generation[p]++;
  }
  std::lock_guard l(S().m);
  rereading.clear();
}
void Worker() {
  for (;;) {
    std::function<void()> job;
    {
      std::unique_lock l(S().m);
      S().work.wait(l, [] { return !S().jobs.empty(); });
      job = std::move(S().jobs.front()), S().jobs.pop_front(), S().busy++;
    }
    try {
      job();
    } catch (...) {
      WARN("SealedFiles: write failed");
    }
    {
      std::lock_guard l(S().m);
      S().busy--;
    }
    S().idle.notify_all();
  }
}
void Queue(std::function<void()> f) {
  {
    std::lock_guard l(S().m);
    S().jobs.push_back(std::move(f));
  }
  S().work.notify_all();
}
}

void Preload(std::string const& path, std::function<void()> retake) {
  std::lock_guard l(S().m);
  if (retake) S().retake[path] = std::move(retake);
  for (auto const& p : S().wanted)
    if (p == path) return;
  S().wanted.push_back(path);
}

void Start(std::string const& dir, std::string const& keyName, bool testFolder) {
  {
    std::lock_guard l(S().m);
    if (S().started) return;
    S().started = true;
  }
  Seal::Start(dir, keyName);
  Detached("SealedFiles read", [] {
    Seal::Wait();
    ReadAll();
    Seal::WhenOpen([] {
      {
        std::lock_guard l(S().m);
        for (auto& [p, r] : S().got)
          if (r.state == Seal::State::Locked) rereading.push_back(p);
        if (rereading.empty()) return;
        S().jobs.push_back(ReadAgain);
      }
      S().work.notify_all();
    });
  });
  Detached("SealedFiles writer", Worker);
}
bool Plain() {
  std::lock_guard l(S().m);
  return S().plain;
}
bool SealedFolder() {
  std::lock_guard l(S().m);
  return S().sealedFolder;
}
void WhenOpen(std::function<void()> f) {
  if (SealedFolder()) return;
  if (Plain()) return (void)Detached("SealedFiles open", std::move(f));
  Seal::WhenOpen(std::move(f));
}
bool Started() {
  std::lock_guard l(S().m);
  return S().started;
}

bool Take(std::string const& path, Seal::Loaded& out, int* gen) {
  std::lock_guard l(S().m);
  auto it = S().got.find(path);
  if (it == S().got.end()) return false;
  out = it->second;
  if (gen) *gen = S().generation.count(path) ? S().generation[path] : 0;
  return true;
}

std::vector<std::string> Wanted() {
  std::lock_guard l(S().m);
  return S().wanted;
}

void RunPending() {
  std::vector<std::function<void()>> due;
  {
    std::lock_guard l(S().m);
    for (auto& [p, g] : S().generation)
      if (S().retaken[p] != g && S().retake.count(p)) S().retaken[p] = g, due.push_back(S().retake[p]);
  }
  for (auto& f : due) f();
}

void Write(std::string const& path, std::string text) {
  {
    std::lock_guard l(S().m);
    auto it = S().got.find(path);
    if (it == S().got.end() || it->second.state == Seal::State::Locked || it->second.state == Seal::State::ReadOnly)
      return;
    it->second = {Seal::State::Loaded, text};
    bool queued = S().newest.count(path) != 0;
    S().newest[path] = std::move(text);
    if (queued) return;
  }
  Queue([path] {
    std::string t;
    {
      std::lock_guard l(S().m);
      t = std::move(S().newest[path]);
      S().newest.erase(path);
      if (S().blocked.count(path)) return;
    }
    std::string why;
    bool saved = Plain() ? SyncedFile::Replace(path, t, &why) : Seal::Save(path, t, &why);
    if (!saved) WARN("SealedFiles: {} not saved ({}): previous version kept", path.substr(path.rfind('/') + 1), why);
  });
}

bool Update(std::string const& path, std::function<std::string(std::string const&)> merge) {
  {
    std::lock_guard l(S().m);
    for (auto const& p : rereading)
      if (p == path) return false;
    auto it = S().got.find(path);
    if (it == S().got.end() || it->second.state != Seal::State::Locked) return false;
    S().jobs.push_back([path, merge = std::move(merge)] {
      if (!Seal::Update(path, merge)) ((void)0);
    });
  }
  S().work.notify_all();
  return true;
}

void SetAside(std::string const& path) {
  {
    std::lock_guard l(S().m);
    if (auto it = S().got.find(path); it != S().got.end()) it->second = {Seal::State::Fresh, ""};
  }
  Queue([path] {
    std::string bad, why;
    if (Plain() ? SyncedFile::SetAside(path, &bad, &why) : Seal::SetAside(path, &bad)) WARN("SealedFiles: {} corrupt: moved to {}, reset", path.substr(path.rfind('/') + 1), bad);
    else {
      WARN("SealedFiles: {} corrupt and not movable: read-only this session", path.substr(path.rfind('/') + 1));
      std::lock_guard l(S().m);
      S().blocked[path] = true, S().got[path] = {Seal::State::ReadOnly, ""};
    }
  });
}

int Generation(std::string const& path) {
  std::lock_guard l(S().m);
  auto it = S().generation.find(path);
  return it == S().generation.end() ? 0 : it->second;
}

bool Flush(int ms) {
  std::unique_lock l(S().m);
  return S().idle.wait_for(l, std::chrono::milliseconds(ms), [] { return S().jobs.empty() && S().busy == 0; });
}
}
