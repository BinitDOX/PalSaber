#include <dlfcn.h>

#include <atomic>
#include <condition_variable>
#include <ctime>
#include <deque>
#include <mutex>
#include <optional>
#include <thread>

#include "Config.hpp"
#include "Core/Context.hpp"
#include "Core/Paths.hpp"
#include "Core/PrivateLog.hpp"
#include "UnityEngine/Application.hpp"
#include "Updates/Fetch.hpp"
#include "Updates/Https.hpp"
#include "Updates/Installer.hpp"
#include "Updates/Source.hpp"
#include "Updates/Where.hpp"
#include "Utils/Guard.hpp"
#include "Utils/Thread.hpp"
#include "bsml/shared/BSML/MainThreadScheduler.hpp"
#include "logging.hpp"

namespace PalSaber::Updates {
namespace {
constexpr float kGoodAfter = 180;
constexpr float kFirstLook = 60;
constexpr int64_t kLookEvery = 6 * 3600;
constexpr int kTries = 5;

struct Shared {
  std::mutex m;
  std::condition_variable wake;
  std::deque<std::function<void()>> jobs;
  Progress progress;
  std::set<std::string> faulty;
  std::vector<Release> known;
  std::string text;
};
Shared& S() {
  static auto* s = new Shared;
  return *s;
}
Installer* installer = nullptr;
bool standsDown = false, working = false;
Version running, gameVersion;
std::atomic<bool> calm{false};
std::atomic<bool> autoOn{false};
std::atomic<bool> again{false};
float menuSeconds = 0, sinceTry = 0;
int tries = 0;
bool looked = false, menuSeen = false, good = false;

void Post(std::function<void()> job) {
  if (!working) return;
  {
    std::lock_guard l(S().m);
    S().jobs.push_back(std::move(job));
  }
  S().wake.notify_one();
}
void Set(Progress p) {
  std::lock_guard l(S().m);
  S().progress = p;
}
void Work() {
  for (;;) {
    std::function<void()> job;
    {
      std::unique_lock l(S().m);
      S().wake.wait(l, [] { return !S().jobs.empty(); });
      job = std::move(S().jobs.front()), S().jobs.pop_front();
    }
    try {
      job();
    } catch (std::exception const& e) {
      WARN("Updates: task failed: {}", PrivateLog::Scrub(e.what()));
    } catch (...) {
      WARN("Updates: task failed");
    }
  }
}

std::string Test() { return std::string(Where::kPlainHttp); }
std::string Base() { return std::string(Where::kRepo) + "/releases/"; }
std::string ListAddress() { return Base() + "latest/download/updates.json"; }
std::string FileAddress(Version const& v, Package const& p) { return Base() + "download/v" + v.Text() + "/" + p.file; }
bool Ask(std::string const& url, Sink const& sink, Reply& r, std::string& why) {
  return url.rfind("http://", 0) == 0 ? Where::PlainRequest(url, sink, r, why) : HttpsRequest(url, sink, r, why);
}

Answer GetList(std::function<bool()> const& go) {
  Answer a;
  if (!Where::kAsks) return a.kind = Answer::Kind::NoAddress, a;
  std::string text;
  Fetched f = Fetch(Ask, ListAddress(), Test(), kMaxAnswer, go, [&](char const* p, size_t n) { return text.append(p, n), true; });
  if (f.ok && !Where::kPublicKey.empty()) {
    std::string sig;
    Fetched s = Fetch(Ask, ListAddress() + ".sig", Test(), 2048, go, [&](char const* p, size_t n) { return sig.append(p, n), true; });
    bool plain = std::all_of(sig.begin(), sig.end(), [](unsigned char c) { return c == '\n' || c == '\r' || (c > 0x20 && c < 0x7F); });
    if (!s.ok || !plain || !SignedBy(Where::kPublicKey, text, sig)) f = {.why = "signature missing or invalid"};
  }
  if (!f.ok) {
    Where::Tell("no release list: " + f.why);
    a.kind = f.offline ? Answer::Kind::Offline : Answer::Kind::Failed;
    return a;
  }
  if (auto list = ParseReleases(text)) {
    S().known = std::move(*list);
    std::lock_guard l(S().m);
    S().text = text;
  }
  a.kind = Answer::Kind::Text, a.text = std::move(text);
  return a;
}

bool Install(Version const& v, std::function<bool()> const& go, std::string& why) {
  auto const& known = S().known;
  auto r = std::find_if(known.begin(), known.end(), [&](Release const& x) { return x.version == v; });
  Package const* p = r == known.end() ? nullptr : For(*r, gameVersion);
  if (!p) return why = "no mod file for this game version", false;
  Where::Tell("downloading " + v.Text() + ", " + std::to_string(p->size >> 20) + " MB");
  Set({Progress::Phase::Downloading, v, 0});
  bool ok = installer->Install(v, *p, [&](std::string const& to, std::string& w) {
    Out out(to);
    uint64_t got = 0;
    int last = 0;
    Fetched f = Fetch(Ask, FileAddress(v, *p), Test(), p->size, go, [&](char const* d, size_t n) {
      got += n;
      if (int percent = (int)(got * 100 / p->size); percent != last) Set({Progress::Phase::Downloading, v, last = std::min(percent, 99)});
      return out.Write(d, n);
    });
    if (!out.why.empty()) return w = out.why, false;
    if (!f.ok) return w = f.why, false;
    return out.Done() || (w = out.why, false);
  }, go, why);
  Set(ok ? Progress{Progress::Phase::Ready, v, 100} : Progress{Progress::Phase::Failed, v, 0, why == kStopped, Installer::ByHand(why)});
  if (!ok) Where::Tell(v.Text() + " not installed: " + why);
  return ok;
}

void LookByItself() {
  auto go = [] { return calm && autoOn; };
  if (!go() || !Where::kAsks || !installer->Waiting().empty() || installer->OnTrial()) return;
  int64_t now = (int64_t)std::time(nullptr), since = now - installer->state.looked;
  if (since >= 0 && since < kLookEvery && !again && Where::kPlainHttp.empty()) return;
  again = false;
  Answer a = GetList(go);
  if (a.kind != Answer::Kind::Text) {
    if (!go()) again = true;
    return;
  }
  Release const* r = Newer(S().known, gameVersion, running, installer->state, now);
  if (r) {
    Version v = r->version;
    std::string why;
    if (!Install(v, go, why)) {
      Set({});
      if (!go()) return again = true, void();
    }
  } else {
    Where::Tell("no newer version for this game");
  }
  installer->state.looked = now;
  installer->Save();
}

std::string Missing(Wants const& then, Wants const& now) {
  std::vector<void*> in;
  for (auto const& l : then.libraries)
    if (void* h = dlopen(l.c_str(), RTLD_NOW | RTLD_NOLOAD)) in.push_back(h);
  std::string missing;
  for (auto const& f : then.functions)
    if (!now.functions.count(f) && std::none_of(in.begin(), in.end(), [&](void* h) { return dlsym(h, f.c_str()) != nullptr; })) {
      missing = f.substr(0, 120);
      break;
    }
  for (void* h : in) dlclose(h);
  return missing;
}
}

void AtSetup() {
  Guard("Updates setup", [] {
    running = Version::Parse(VERSION).value_or(Version{});
    Dl_info self{};
    if (!dladdr((void*)&AtSetup, &self) || !self.dli_fname || running == Version{}) return WARN("Updates: disabled: installed file or version unknown");
    installer = new Installer({Paths::LoaderMods(), Paths::Assets(), self.dli_fname}, running, Where::Tell, Missing);
    standsDown = installer->Start();
    S().faulty = installer->state.faulty;
    if (installer->OnTrial()) Where::Tell("version " + running.Text() + " is on trial");
  });
}
bool StandsDown() { return standsDown; }

void Starting() {
  if (installer) installer->Phase("starting");
  Where::Tell("starting up");
}
void Started() {
  if (!installer || standsDown) return;
  installer->Phase("started");
  working = Detached("Updates", Work);
}

void Tick(float dt) {
  if (!working) return;
  bool menu = Context::Current() == GameContext::Menu;
  calm = menu;
  autoOn = getPluginConfig().AutoUpdate.GetValue();
  if (!menu) return void(sinceTry = 0);
  if (!menuSeen) {
    menuSeen = true;
    gameVersion = Version::OfGame(static_cast<std::string>(UnityEngine::Application::get_version())).value_or(Version{});
    installer->Phase("menu");
    Post([] { installer->Tidy(); });
  }
  dt = std::min(dt, 1.0f);
  menuSeconds += dt, sinceTry += dt;
  if (!good && menuSeconds > kGoodAfter) good = true, Post([] { installer->Good(); });
  if (autoOn && menuSeconds > kFirstLook && (!looked || (again && sinceTry > 30 && tries < kTries))) {
    looked = true, sinceTry = 0, tries++;
    Post(LookByItself);
  }
}
void Paused(bool paused) {
  if (!working) return;
  if (paused) calm = false;
  installer->Phase(paused ? "away" : menuSeen ? "menu" : "started");
}

void AskReleases(std::function<void(Answer const&)> answer) {
  if (!working) return answer({Answer::Kind::NoAddress, ""});
  std::string text;
  {
    std::lock_guard l(S().m);
    if (S().progress.phase == Progress::Phase::Downloading) text = S().text;
  }
  if (!text.empty()) return answer({Answer::Kind::Text, text});
  Post([answer = std::move(answer)] {
    Answer a = GetList([] { return calm.load(); });
    BSML::MainThreadScheduler::Schedule([answer, a = std::move(a)] { Guard("Releases answer", [&] { answer(a); }); });
  });
}
bool CanInstall() { return installer && !standsDown; }
Begin BeginInstall(Version const& version) {
  if (!working) return Begin::NotBuilt;
  Set({Progress::Phase::Downloading, version, 0});
  Post([version] {
    std::string why;
    Install(version, [] { return calm.load(); }, why);
  });
  return Begin::Started;
}
Progress GetProgress() {
  std::lock_guard l(S().m);
  return S().progress;
}
bool HadTrouble(Version const& version) {
  std::lock_guard l(S().m);
  return S().faulty.count(version.Id());
}
}
