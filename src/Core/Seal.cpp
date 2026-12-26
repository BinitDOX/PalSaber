#include "Core/Seal.hpp"

#include <chrono>
#include <condition_variable>
#include <deque>
#include <map>
#include <set>
#include <memory>
#include <thread>

#include "Core/PrivateLog.hpp"
#include "logging.hpp"
#include "Utils/Thread.hpp"

namespace PalSaber::Seal {
namespace {
using Task = std::function<void(Backend&)>;
constexpr auto kCall = std::chrono::seconds(10);

struct Shared {
  std::mutex m;
  std::condition_variable work, changed;
  std::deque<Task> tasks;
  std::vector<std::function<void()>> open;
  bool anew = false, wake = false;
  bool fresh = false;
  bool started = false, settled = false, stopped = false;
  Mode mode = Mode::Plain;
  std::thread::id java;
  Backend* direct = nullptr;
};
Shared& S() {
  static auto* s = new Shared;
  return *s;
}

struct Handed final : Backend {
  template <class R>
  struct Answer {
    std::mutex m;
    std::condition_variable cv;
    bool done = false;
    R r;
    Bytes a, b;
  };
  template <class R, class F>
  static R Do(R failed, Bytes* a, Bytes* b, F call) {
    auto& s = S();
    auto w = std::make_shared<Answer<R>>();
    w->r = failed;
    bool own = false;
    {
      std::lock_guard l(s.m);
      if (s.stopped) return failed;
      own = std::this_thread::get_id() == s.java;
      if (!own) s.tasks.push_back([w, call, failed](Backend& j) {
        Bytes x, y;
        R r = failed;
        try {
          r = call(j, x, y);
        } catch (...) {
        }
        std::lock_guard g(w->m);
        w->r = r, w->a.swap(x), w->b.swap(y), w->done = true;
        w->cv.notify_all();
      });
    }
    if (own) {
      if (!s.direct) return failed;
      Bytes x, y;
      R r = call(*s.direct, x, y);
      if (a) a->swap(x);
      if (b) b->swap(y);
      return r;
    }
    s.work.notify_all();
    std::unique_lock l(w->m);
    if (!w->cv.wait_for(l, kCall, [&] { return w->done; })) return failed;
    if (a) a->swap(w->a);
    if (b) b->swap(w->b);
    return w->r;
  }
  Look Find(std::string const& n) override {
    return Do(Look::Unsure, nullptr, nullptr, [n](Backend& j, Bytes&, Bytes&) { return j.Find(n); });
  }
  Got Make(std::string const& n) override {
    return Do(Got::Failed, nullptr, nullptr, [n](Backend& j, Bytes&, Bytes&) { return j.Make(n); });
  }
  Got Wrap(std::string const& n, Bytes const& key, Bytes& iv, Bytes& wrapped) override {
    return Do(Got::Failed, &iv, &wrapped, [n, key](Backend& j, Bytes& x, Bytes& y) { return j.Wrap(n, key, x, y); });
  }
  Got Unwrap(std::string const& n, Bytes const& iv, Bytes const& wrapped, Bytes& key) override {
    return Do(Got::Failed, &key, nullptr, [n, iv, wrapped](Backend& j, Bytes& x, Bytes&) { return j.Unwrap(n, iv, wrapped, x); });
  }
  Got Use(Bytes const& key) override {
    return Do(Got::Failed, nullptr, nullptr, [key](Backend& j, Bytes&, Bytes&) { return j.Use(key); });
  }
  Got Encrypt(Bytes const& nonce, Bytes const& ad, Bytes const& in, Bytes& out) override {
    return Do(Got::Failed, &out, nullptr, [=](Backend& j, Bytes& x, Bytes&) { return j.Encrypt(nonce, ad, in, x); });
  }
  Got Decrypt(Bytes const& nonce, Bytes const& ad, Bytes const& in, Bytes& out) override {
    return Do(Got::Failed, &out, nullptr, [=](Backend& j, Bytes& x, Bytes&) { return j.Decrypt(nonce, ad, in, x); });
  }
  void Pause(int ms) override { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
};

struct Waiting {
  std::mutex files, lines;
  std::map<std::string, Merge> updates;
  std::set<std::string> owned;
  std::map<std::string, std::string> base;
  std::deque<std::string> held;
  size_t bytes = 0, lost = 0;
  bool taken = false;
};
Waiting& W() {
  static auto* w = new Waiting;
  return *w;
}

Store* store = nullptr;

Mode Without() { return store->SealedBefore() ? Mode::Locked : Mode::Plain; }

void Settle(bool ready) {
  auto& s = S();
  std::lock_guard l(s.m);
  if (s.settled) {
    if (!ready) return;
    if (s.mode != Mode::Locked) return ((void)0);
  }
  s.settled = true, s.mode = ready ? Mode::Ready : Without();
  if (s.mode == Mode::Ready) store->StartSealing(), s.fresh = true;
  s.changed.notify_all();
}

bool Open(bool first) {
  auto t0 = std::chrono::steady_clock::now();
  bool ok = false;
  try {
    ok = store->OpenKey();
    bool anew = false;
    {
      std::lock_guard l(S().m);
      S().wake = false, anew = S().anew;
      if (ok) S().anew = false;
    }
    if (!ok && anew) ok = store->BeginNew(), ok ? ((void)0) : WARN("Seal: key creation failed: retry pending");
    if (ok) store->MoveAside();
  } catch (std::exception const& e) {
    ok = false, WARN("Seal: {}", PrivateLog::Scrub(e.what()));
  } catch (...) {
    ok = false, WARN("Seal: unknown exception");
  }
  auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
  if (first || ok) ((void)0);
  Settle(ok);
  return ok;
}

void Work(Backend* java) {
  auto& s = S();
  if (!java) return WARN("Seal: Java unavailable"), Settle(false);
  {
    std::lock_guard l(s.m);
    s.java = std::this_thread::get_id(), s.direct = java;
  }
  for (int n = 0, wait = 2; !Open(n == 0) && store->SealedBefore(); n++, wait = std::min(wait * 2, 15)) {
    if ((n & (n - 1)) == 0) {
      std::scoped_lock l(W().files, W().lines);
      WARN("Seal: key unavailable: {} files and {} journal lines held in memory only ({} lines dropped)", W().updates.size(),
           W().held.size(), W().lost);
    }
    std::unique_lock l(s.m);
    s.work.wait_for(l, std::chrono::seconds(wait), [&] { return s.wake; });
    s.wake = false;
  }
  if (!store->Sealing()) return;
  for (;;) {
    Task t;
    {
      std::unique_lock l(s.m);
      s.work.wait(l, [&] { return !s.tasks.empty(); });
      t = std::move(s.tasks.front()), s.tasks.pop_front();
    }
    t(*java);
  }
}

bool Apply(std::string const& path, Merge const& merge) {
  try {
    Loaded l = store->Load(path);
    if (l.state == State::Locked) return false;
    if (l.state == State::ReadOnly) return WARN("Seal: {} read-only this session", path), true;
    std::string why;
    auto const& was = W().base.try_emplace(path, l.text).first->second;
    if (store->Save(path, merge(was), &why)) return true;
    WARN("Seal: {} not saved yet: {}", path, why);
    return false;
  } catch (std::exception const& e) {
    return WARN("Seal: {} not updated: {}", path, PrivateLog::Scrub(e.what())), true;
  }
}
void Late() {
  auto& s = S();
  for (;;) {
    std::vector<std::function<void()>> open;
    {
      std::unique_lock l(s.m);
      s.changed.wait_for(l, std::chrono::seconds(30), [&] { return s.settled && s.mode != Mode::Locked && (!s.open.empty() || s.fresh); });
      if (!s.settled || s.mode == Mode::Locked) continue;
      open.swap(s.open), s.fresh = false;
    }
    {
      std::lock_guard l(W().files);
      for (auto it = W().updates.begin(); it != W().updates.end();) it = Apply(it->first, it->second) ? W().updates.erase(it) : std::next(it);
    }
    for (auto& f : open) try {
        f();
      } catch (...) {
        WARN("Seal: deferred task failed");
      }
  }
}
}

void Start(std::string const& dir, std::string const& keyName) {
  auto& s = S();
  {
    std::lock_guard l(s.m);
    if (s.started) return;
    Store::Options o;
    o.dir = dir, o.random = JournalCrypt::Urandom;
    o.log = [](std::string const& t) { };
    static auto* handed = new Handed;
    o.keyName = keyName;
    store = new Store(std::move(o), *handed);
    s.started = true;
  }
  {
    bool on = Detached("Seal", [] {
      try {
        WithJava([](Backend* java) {
          struct Gone {
            ~Gone() {
              std::lock_guard l(S().m);
              S().stopped = true, S().direct = nullptr, S().java = {};
            }
          } gone;
          Work(java);
        });
      } catch (...) {
        WARN("Seal: worker thread stopped");
      }
      Settle(false);
    });
    if (!on) return Settle(false);
    if (!Detached("Seal late", Late)) Settle(false);
  }
}

Mode Wait(int ms) {
  auto& s = S();
  std::unique_lock l(s.m);
  if (!s.started) return Mode::Plain;
  if (!s.changed.wait_for(l, std::chrono::milliseconds(ms), [&] { return s.settled; })) {
    s.settled = true, s.mode = Without();
    WARN("Seal: key not available after {} ms", ms);
    s.changed.notify_all();
  }
  return s.mode;
}

bool Peek(Mode& m) {
  auto& s = S();
  std::lock_guard l(s.m);
  if (!s.started) return m = Mode::Plain, true;
  if (!s.settled) return false;
  return m = s.mode, true;
}

Loaded Load(std::string const& path) {
  Wait();
  if (!store) return {State::ReadOnly, ""};
  auto& w = W();
  std::lock_guard l(w.files);
  if (auto it = w.updates.find(path); it != w.updates.end()) {
    if (!Apply(path, it->second)) {
      Loaded r = store->Load(path);
      return {State::Locked, r.state == State::Locked ? r.text : ""};
    }
    w.updates.erase(it);
  }
  Loaded r = store->Load(path);
  if (r.state != State::Locked) w.owned.insert(path), w.base.erase(path);
  return r;
}
bool Save(std::string const& path, std::string const& text, std::string* why) {
  Wait();
  if (!store) return false;
  std::lock_guard l(W().files);
  if (W().updates.count(path) || W().base.count(path)) return why ? (void)(*why = "updated since its owner read it: load required first") : (void)0, false;
  return store->Save(path, text, why);
}
bool SetAside(std::string const& path, std::string* bad) {
  Wait();
  if (!store) return false;
  std::lock_guard l(W().files);
  if (!store->SetAside(path, bad)) return false;
  return W().owned.insert(path), W().base.erase(path), true;
}

static Mode Now() {
  std::lock_guard l(S().m);
  return S().settled ? S().mode : Mode::Plain;
}
bool Update(std::string const& path, Merge merge) {
  Wait();
  if (!store) return false;
  std::lock_guard l(W().files);
  if (W().owned.count(path)) return WARN("Seal: update of {} after load refused", path), false;
  Mode m = Wait();
  W().updates.erase(path);
  if (m != Mode::Locked && Apply(path, merge)) return true;
  W().updates[path] = std::move(merge);
  return false;
}
bool Hold(std::string const& line) {
  auto& w = W();
  std::lock_guard l(w.lines);
  if (w.taken) return false;
  w.held.push_back(line), w.bytes += line.size();
  for (; w.bytes > kHeld && w.held.size() > 1; w.lost++) w.bytes -= w.held.front().size(), w.held.pop_front();
  return true;
}
std::vector<std::string> TakeHeld() {
  auto& w = W();
  std::lock_guard l(w.lines);
  std::vector<std::string> out(w.held.begin(), w.held.end());
  if (w.lost) WARN("Seal: {} journal lines dropped while the key was unavailable", w.lost);
  return w.held.clear(), w.bytes = 0, w.taken = true, out;
}
void WhenOpen(std::function<void()> f) {
  auto& s = S();
  std::lock_guard l(s.m);
  s.open.push_back(std::move(f));
  s.changed.notify_all();
}

JournalFile::Cipher LineCipher(std::string const& kind) {
  JournalFile::Cipher c;
  Mode m = Wait();
  if (m != Mode::Plain) c.seal = [kind](std::string_view plain) { return store->SealLine(kind, plain); };
  c.open = [kind](std::string_view stored) {
    std::string plain;
    if (store) store->OpenLine(kind, stored, plain);
    return plain;
  };
  c.sealed = [](std::string_view stored) { return IsSealedLine(stored); };
  return c;
}
Got OpenLine(std::string const& kind, std::string_view stored, std::string& plain) {
  return Wait(), store ? store->OpenLine(kind, stored, plain) : Got::Failed;
}
Store::Move MoveLines(std::string const& path, std::string const& kind) {
  return Wait() == Mode::Ready ? store->MoveLines(path, kind) : Store::Move::Failed;
}
bool Proven() { return Wait() == Mode::Ready && store->Proven(); }
bool NewDiary() { return Wait() == Mode::Ready && store->NewDiary(); }
bool OfferNewDiary() { return store && Now() == Mode::Locked && store->OfferNew(); }
void StartNewDiary() {
  if (!OfferNewDiary()) return;
  {
    std::lock_guard l(S().m);
    S().anew = S().wake = true;
  }
  S().work.notify_all();
}
bool NewDiaryDone() { return Wait() == Mode::Ready && store->NewDiaryDone(); }
}
