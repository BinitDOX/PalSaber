#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include <zlib.h>

#include "Updates/Files.hpp"
#include "Updates/Qmod.hpp"
#include "Updates/Releases.hpp"

namespace PalSaber::Updates {
inline constexpr int kFaultyAt = 4;
inline constexpr int kMostMisses = 3;
inline constexpr int64_t kByHandFor = 3 * 86400;
inline constexpr char const* kVoiceFolder = "voices";

struct Places {
  std::string mods;
  std::string data;
  std::string loaded;
  std::string Lib() const { return mods + kLib; }
  std::string Art() const { return data + kArt; }
  std::string Work() const { return data + "updates/"; }
  std::string Voices() const { return data + kVoiceFolder; }
  std::string Fresh() const { return Work() + "new/"; }
  std::string Of(std::string const& id) const { return Work() + id + "/"; }
};

struct Part {
  std::string whose;
  int64_t size = -1, time = -1;
};

struct State {
  std::string waiting;
  std::string good, goodHash;
  std::set<std::string> unproven;
  std::string pointsOf;
  int points = 0;
  int loads = 0;
  Part art, voices;
  std::string leaving;
  std::set<std::string> faulty;
  std::string missed;
  int misses = 0;
  std::string refused;
  int64_t refusedUntil = 0;
  int64_t looked = 0;

  std::string Write() const {
    std::string s = "palsaber updates 1\n";
    auto all = [](std::set<std::string> const& v) {
      std::string f;
      for (auto const& x : v) f += (f.empty() ? "" : ",") + x;
      return f;
    };
    auto put = [&](char const* k, std::string const& v) { s += std::string(k) + "=" + v + "\n"; };
    auto part = [&](std::string const& k, Part const& p) { s += k + "=" + p.whose + "\n" + k + "Size=" + std::to_string(p.size) + "\n" + k + "Time=" + std::to_string(p.time) + "\n"; };
    put("waiting", waiting), put("good", good), put("goodHash", goodHash), put("unproven", all(unproven)), put("pointsOf", pointsOf), put("points", std::to_string(points)), put("loads", std::to_string(loads));
    part("art", art), part("voices", voices);
    put("leaving", leaving), put("faulty", all(faulty)), put("missed", missed), put("misses", std::to_string(misses)), put("refused", refused);
    put("refusedUntil", std::to_string(refusedUntil));
    put("looked", std::to_string(looked));
    return s + "end\n";
  }
  static State Read(std::string const& text) {
    State s;
    if (text.rfind("palsaber updates 1\n", 0) != 0 || text.size() < 4 || text.compare(text.size() - 4, 4, "end\n") != 0) return s;
    std::map<std::string, std::string> v;
    for (size_t at = 0; at < text.size();) {
      size_t end = text.find('\n', at), eq = text.find('=', at);
      if (eq < end) v[text.substr(at, eq - at)] = text.substr(eq + 1, end - eq - 1);
      at = end + 1;
    }
    auto number = [&](std::string const& k, int64_t none) {
      auto const& t = v[k];
      return t.empty() || t.size() > 19 || t.find_first_not_of("-0123456789") != std::string::npos ? none : (int64_t)std::atoll(t.c_str());
    };
    auto part = [&](std::string const& k) { return Part{Clean(v[k]), number(k + "Size", -1), number(k + "Time", -1)}; };
    s.waiting = Clean(v["waiting"]), s.good = Clean(v["good"]), s.pointsOf = Clean(v["pointsOf"]), s.leaving = Clean(v["leaving"]), s.missed = Clean(v["missed"]);
    s.art = part("art"), s.voices = part("voices");
    if (IsHash(v["goodHash"])) s.goodHash = v["goodHash"];
    if (IsHash(v["refused"])) s.refused = v["refused"];
    s.points = (int)std::clamp<int64_t>(number("points", 0), 0, 100), s.loads = (int)std::clamp<int64_t>(number("loads", 0), 0, 100), s.misses = (int)std::clamp<int64_t>(number("misses", 0), 0, 100);
    s.looked = number("looked", 0), s.refusedUntil = number("refusedUntil", 0);
    auto all = [&](std::string const& f, std::set<std::string>& to) {
      for (size_t at = 0; at < f.size();) {
        size_t end = std::min(f.find(',', at), f.size());
        if (auto one = Clean(f.substr(at, end - at)); !one.empty()) to.insert(one);
        at = end + 1;
      }
    };
    all(v["faulty"], s.faulty), all(v["unproven"], s.unproven);
    return s;
  }
  static std::string Clean(std::string const& t) {
    auto p = Version::Parse(t);
    return p ? p->Id() : "";
  }
};

class Installer {
 public:
  using Log = std::function<void(std::string const&)>;
  using Lacks = std::function<std::string(Wants const& then, Wants const& now)>;
  Installer(Places p, Version running, Log l, Lacks f) : at(std::move(p)), run(running), me(running.Id()), log(std::move(l)), lacks(std::move(f)) {}

  State state;

  bool Save() {
    std::string why, path = at.Work() + "state.txt", text = state.Write();
    if (!MakeFolder(at.Work())) return Say("updates folder not available"), false;
    Out out(path + ".part");
    if (!out.Write(text.data(), text.size()) || !out.Done()) return Say("state not saved: " + out.why), false;
    return Rename(path + ".part", path, why) || (Say(why), false);
  }

  bool Start() {
    std::string text, phase = LastPhase(me);
    bool had = ReadAll(at.Work() + "state.txt", 1u << 16, text);
    state = State::Read(text);
    if (state.leaving == me) return Leave(), true;
    state.leaving.clear();
    if (!had) return false;
    Fit();
    if (!state.waiting.empty() && state.waiting != me) {
      state.misses = state.missed == state.waiting ? state.misses + 1 : 1, state.missed = state.waiting;
      Say("version " + state.waiting + " is not the running version");
    }
    if (state.missed == me) state.missed.clear(), state.misses = 0;
    state.waiting.clear();
    bool const open = !Proven();
    if (open && !WayBack()) Say("version " + me + " runs without a trial: no earlier version available");
    if (!open || !WayBack()) {
      state.pointsOf.clear(), state.points = state.loads = 0;
      if (state.Write() != text) Save();
      return false;
    }
    if (state.pointsOf != me) state.pointsOf = me, state.points = state.loads = 0, phase.clear();
    if (phase == "starting" || phase == "menu") state.points += 2;
    if (phase == "menu" || phase == "away") state.loads = 0;
    if (phase == "loaded" || phase == "started") state.loads++;
    if (state.points + state.loads >= kFaultyAt) {
      Say("version " + me + " failed too often: reverting to " + state.good);
      state.faulty.insert(me);
      state.leaving = me, state.pointsOf.clear(), state.points = state.loads = 0;
      Save();
      ForgetPhase();
      return Leave(), true;
    }
    trial = true;
    Phase("loaded");
    if (state.Write() != text) Save();
    return false;
  }
  bool OnTrial() const {
    std::lock_guard l(m);
    return trial;
  }
  void Phase(char const* p) {
    std::lock_guard l(m);
    if (!trial || last == p) return;
    std::string const path = at.Work() + "phase.txt", text = me + " " + p + "\n";
    int fd = ::open((path + ".part").c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0644);
    if (fd < 0) return;
    bool ok = ::write(fd, text.data(), text.size()) == (ssize_t)text.size();
    if (::close(fd) == 0 && ok && ::rename((path + ".part").c_str(), path.c_str()) == 0) last = p;
  }
  void Good() {
    if (Proven()) return;
    {
      std::lock_guard l(m);
      trial = false, last.clear();
      ForgetPhase();
    }
    Say("version " + me + " works");
    state.unproven.erase(me), state.faulty.erase(me), state.pointsOf.clear(), state.points = state.loads = 0;
    Save();
  }
  void Tidy() {
    std::error_code e;
    std::vector<std::string> old;
    for (std::filesystem::directory_iterator it(at.Work(), e), end; !e && it != end; it.increment(e))
      if (std::string n = it->path().filename().string(); State::Clean(n) == n) old.push_back(n);
    for (auto const& n : old) Drop(n);
    WipeFresh();
  }

  using Get = std::function<bool(std::string const& to, std::string& why)>;
  bool Install(Version const& v, Package const& p, Get const& get, std::function<bool()> const& go, std::string& why) {
    std::string const id = v.Id();
    if (Waiting() == id) return true;
    if (v == run) return why = "version already running", false;
    if (p.base != kBase) return why = "this version has to be installed by hand (it needs other mods)", false;
    if (!go()) return why = kStopped, false;
    if (!MakeFolder(at.Work())) return why = "updates folder not available", false;
    if (FreeSpace(at.Work()) < p.size * 4 + (64ull << 20)) return why = "not enough free space", false;
    std::string const fresh = at.Fresh();
    WipeFresh();
    struct Clean {
      Installer& i;
      ~Clean() { i.WipeFresh(); }
    } clean{*this};
    if (!MakeFolder(fresh)) return why = "updates folder not available", false;
    std::string const zip = fresh + "download.part";
    if (!get(zip, why)) return false;
    if (!go()) return why = kStopped, false;
    struct stat s;
    if (::lstat(zip.c_str(), &s) != 0 || !S_ISREG(s.st_mode) || (uint64_t)s.st_size != p.size) return why = "download incomplete", false;
    if (HashOf(zip) != p.sha256) return why = "download checksum mismatch", false;
    if (!Check(zip, fresh, v, p, go, why)) {
      bool const no = why.rfind(kRefused, 0) == 0;
      if (no || ByHand(why)) state.refused = p.sha256, state.refusedUntil = no ? INT64_MAX : (int64_t)std::time(nullptr) + kByHandFor, Save();
      return false;
    }
    if (!go()) return why = kStopped, false;

    State next = state;
    if (Proven() || !WayBack() || HashOf(at.Of(state.good) + kLib) != state.goodHash) {
      std::string const kept = at.Of(me) + kLib, hash = HashOf(at.loaded);
      if (hash.empty()) return why = "running version not readable", false;
      if (!MakeFolder(at.Of(me)) || (HashOf(kept) != hash && !CopyFile(at.loaded, kept, why))) return why = why.empty() ? "backup of the running version failed" : why, false;
      if (HashOf(kept) != hash) return why = "backup of the running version failed", false;
      next.good = me, next.goodHash = hash;
    }
    if (state.art.whose.empty()) Note(state.art, at.Art());
    if (state.voices.whose.empty()) NoteVoices();
    next.art = state.art, next.voices = state.voices;
    next.waiting = id, next.leaving.clear();
    if (next.pointsOf == id) next.pointsOf.clear(), next.points = next.loads = 0;
    if (id != next.good) next.unproven.insert(id);

    std::string const lib = HashOf(fresh + kLib);
    if (lib.empty() || !Shelve(id, why)) return Drop(id), why = why.empty() ? "new version not readable" : why, false;
    State const before = state;
    state = next;
    if (!Save()) return state = before, Drop(id), why = "state not saved", false;
    if (!Rename(fresh + kLib, at.Lib(), why)) return state = before, Save(), Drop(id), false;
    if (HashOf(at.Lib()) != lib) {
      std::string w;
      if (CopyFile(at.loaded, at.Work() + kLib, w)) Rename(at.Work() + kLib, at.Lib(), w);
      return state = before, Save(), Drop(id), why = "new version failed verification after the move", false;
    }
    if (LastPhase(id) != "") ForgetPhase();
    Drop(before.waiting), Drop(before.good);
    Say("version " + id + " installed: active from the next start");
    return true;
  }

  std::string const& Waiting() const { return state.waiting; }
  static bool ByHand(std::string const& why) { return why.rfind(kByHand, 0) == 0; }

 private:
  static constexpr char const* kRefused = "the mod file is refused";
  static constexpr char const* kBefore = "-before";
  static constexpr char const* kByHand = "this version has to be installed by hand";

  void Say(std::string const& s) const {
    if (log) log(s);
  }
  std::string LastPhase(std::string const& id) const {
    std::string t;
    if (!ReadAll(at.Work() + "phase.txt", 100, t) || t.rfind(id + " ", 0) != 0 || t.back() != '\n') return "";
    return t.substr(id.size() + 1, t.size() - id.size() - 2);
  }
  void ForgetPhase() const { ::unlink((at.Work() + "phase.txt").c_str()); }
  bool Proven() const { return !state.unproven.count(me) && !state.faulty.count(me); }
  bool WayBack() const {
    auto const& g = state.good;
    return !g.empty() && g != me && !state.goodHash.empty() && !state.faulty.count(g) && IsFile(at.Of(g) + kLib) && (state.art.whose == g || IsFile(at.Of(g) + kArt));
  }

  bool Check(std::string const& zip, std::string const& fresh, Version const& v, Package const& p, std::function<bool()> const& go, std::string& why) {
    std::set<std::pair<std::string, std::string>> copies;
    if (!Unpack(zip, fresh, copies, go, why) || !RightManifest(fresh + "mod.json", v, p.game, copies, why)) return false;
    Wants now, then;
    if (!Needs(fresh + kLib, then)) return why = std::string(kRefused) + ": damaged library", false;
    if (!Needs(at.loaded, now) || !std::includes(now.libraries.begin(), now.libraries.end(), then.libraries.begin(), then.libraries.end()))
      return why = std::string(kByHand) + " (requires other libraries)", false;
    if (std::string f = lacks ? lacks(then, now) : ""; !f.empty()) return why = std::string(kByHand) + " (missing function: " + f + ")", false;
    return true;
  }

  bool Shelve(std::string const& id, std::string& why) {
    std::string const dir = at.Of(id), from = at.Fresh() + kVoiceFolder, to = dir + kVoiceFolder;
    if (!MakeFolder(dir)) return why = "updates folder not available", false;
    if (!Rename(at.Fresh() + kArt, dir + kArt, why)) return false;
    if (!IsFolder(from) || SameVoices(from, to)) return true;
    if (!IsFolder(to)) return Rename(from, to, why);
    if (!WipeVoices(to + kBefore, id)) return why = "earlier voice backup could not be removed", false;
    return Rename(to, to + kBefore, why) && Rename(from, to, why) && WipeVoices(to + kBefore, id);
  }
  static bool Ours(std::string const& file, Clip const& c, bool whole) {
    struct stat s;
    if (::lstat(file.c_str(), &s) != 0 || !S_ISREG(s.st_mode) || (uint64_t)s.st_size != c.size) return false;
    uLong crc = crc32(0, nullptr, 0);
    return !whole || (ReadPieces(file, [&](char const* p, size_t n) { return crc = crc32(crc, reinterpret_cast<Bytef const*>(p), (uInt)n), true; }) && crc == c.crc);
  }
  static bool SameVoices(std::string const& a, std::string const& b) {
    std::map<std::string, Clip> x, y;
    return ReadShipped(a + "/" + kShipped, x) && ReadShipped(b + "/" + kShipped, y) && x == y &&
           std::all_of(y.begin(), y.end(), [&](auto const& c) { return Ours(b + "/" + c.first, c.second, false); });
  }

  void WipeFresh() {
    std::string dir = at.Fresh();
    dir.pop_back();
    std::error_code e;
    std::filesystem::remove_all(dir, e);
  }
  bool WipeVoices(std::string const& dir, std::string const& id) {
    namespace fs = std::filesystem;
    if (!IsFolder(dir)) return ::unlink(dir.c_str()) == 0 || errno == ENOENT;
    std::map<std::string, Clip> ours;
    ReadShipped(dir + "/" + kShipped, ours);
    for (auto const& [c, what] : ours)
      if (std::string f = dir + "/" + c; Ours(f, what, true)) ::unlink(f.c_str());
    ::unlink((dir + "/" + kShipped).c_str());
    std::error_code e;
    std::vector<std::string> inside;
    for (fs::directory_iterator it(dir, e), end; !e && it != end; it.increment(e)) inside.push_back(it->path().string());
    for (auto const& d : inside) ::rmdir(d.c_str());
    if (::rmdir(dir.c_str()) == 0) return true;
    std::string to = at.data + "voices-own/", why;
    if (!MakeFolder(to)) return false;
    to += id;
    for (int n = 2; n < 100 && fs::exists(fs::symlink_status(to, e)); n++) to = at.data + "voices-own/" + id + "_" + std::to_string(n);
    return Rename(dir, to, why) && (Say("unknown voice clips moved to voices-own"), true);
  }
  void Wipe(std::string const& id) {
    std::string const dir = at.Of(id);
    if (!IsFolder(dir)) return void(::unlink(dir.substr(0, dir.size() - 1).c_str()));
    WipeVoices(dir + kVoiceFolder, id), WipeVoices(dir + kVoiceFolder + kBefore, id);
    for (auto const* f : {kLib, kArt, "libPalSaber.so.part"}) ::unlink((dir + f).c_str());
    ::rmdir(dir.c_str());
  }
  void Drop(std::string const& id) {
    if (!id.empty() && id != me && id != state.good && id != state.waiting && id != state.art.whose && id != state.voices.whose) Wipe(id);
  }
  static bool Look(std::string const& path, Part& p) {
    struct stat s;
    if (::lstat(path.c_str(), &s) != 0) return p.size = p.time = -1, false;
    return p.size = s.st_size, p.time = (int64_t)s.st_mtim.tv_sec * 1000000000 + s.st_mtim.tv_nsec, true;
  }
  void Note(Part& p, std::string const& mark) { p.whose = me, Look(mark, p); }
  void NoteVoices() {
    std::string const mark = at.Voices() + "/" + kShipped, copy = at.Work() + "voices.txt";
    std::string why;
    if (!IsFile(mark) || !CopyFile(mark, copy, why)) ::unlink(copy.c_str());
    Note(state.voices, mark);
  }
  void ClearOlder() const {
    std::map<std::string, Clip> was, now;
    if (!ReadShipped(at.Work() + "voices.txt", was) || !ReadShipped(at.Voices() + "/" + kShipped, now)) return;
    for (auto const& [c, what] : was)
      if (std::string f = at.Voices() + "/" + c; !now.count(c) && Ours(f, what, true)) ::unlink(f.c_str());
  }
  void Fit() {
    bool lost = false;
    bool const a = FitArt(lost), v = FitVoices(lost);
    if (lost) state.good.clear(), state.goodHash.clear();
    if (a || v) Save();
  }
  bool FitArt(bool& lost) {
    std::string const mine = at.Of(me) + kArt;
    Part now;
    bool there = Look(at.Art(), now), known = now.size == state.art.size && now.time == state.art.time;
    if (there && !known) {
      auto const& was = state.art.whose;
      if (was.empty()) return false;
      bool const right = was == me || !IsFile(mine) || HashOf(mine) == HashOf(at.Art());
      if (was == state.good && was != me && (!right || !IsFile(at.Of(was) + kArt))) lost = true;
      if (right) return Note(state.art, at.Art()), true;
    }
    if (there && state.art.whose == me) return false;
    if (!IsFile(mine)) return Say(there ? "no separate art for this version: existing art unchanged" : "art file missing"), false;
    std::string why;
    if (there && !state.art.whose.empty()) {
      std::string const old = at.Of(state.art.whose);
      if (!MakeFolder(old) || !Rename(at.Art(), old + kArt, why)) return Say("art unchanged: " + why), false;
    }
    if (!Rename(mine, at.Art(), why)) return Say("art not installed: " + why), false;
    return Note(state.art, at.Art()), true;
  }
  bool FitVoices(bool& lost) {
    std::string const place = at.Voices(), mark = place + "/" + kShipped, mine = at.Of(me) + kVoiceFolder, was = state.voices.whose;
    if (was.empty()) return false;
    Part now;
    Look(mark, now);
    if (!IsFolder(mine) && IsFolder(mine + kBefore)) ::rename((mine + kBefore).c_str(), mine.c_str());
    bool const there = IsFolder(place), known = now.size == state.voices.size && now.time == state.voices.time;
    std::string why;
    auto done = [&] {
      if (was != me) Carry(at.Of(was) + kVoiceFolder, place);
      return NoteVoices(), true;
    };
    if (there && !known) {
      std::map<std::string, Clip> a, b;
      bool const right = was == me || !IsFolder(mine) || (ReadShipped(mine + "/" + kShipped, a) && ReadShipped(mark, b) && a == b);
      if (was == state.good && was != me && (!right || (state.voices.size >= 0 && !IsFolder(at.Of(was) + kVoiceFolder)))) lost = true;
      ClearOlder();
      if (right) return done();
    }
    if (there && was == me) return false;
    if (!IsFolder(mine)) return false;
    if (there) {
      std::string const old = at.Of(was) + kVoiceFolder;
      if (!MakeFolder(at.Of(was)) || !WipeVoices(old, was) || !Rename(place, old, why)) return Say("voices unchanged: " + why), false;
    }
    if (!Rename(mine, place, why)) return Say("voices not installed: " + why), false;
    return done();
  }
  void Carry(std::string const& from, std::string const& to) {
    namespace fs = std::filesystem;
    if (!IsFolder(from)) return;
    std::map<std::string, Clip> ours, theirs;
    bool const listed = ReadShipped(from + "/" + kShipped, ours);
    ReadShipped(to + "/" + kShipped, theirs);
    std::error_code e;
    std::vector<std::string> own;
    for (fs::recursive_directory_iterator it(from, e), end; !e && it != end; it.increment(e))
      if (std::string n = it->path().string().substr(from.size() + 1); !fs::is_directory(it->symlink_status(e)) && n != kShipped)
        if (auto c = ours.find(n); c == ours.end() || !Ours(it->path().string(), c->second, false)) own.push_back(n);
    for (auto const& n : own) {
      std::string const file = to + "/" + n;
      std::error_code x;
      auto c = theirs.find(n);
      bool const free = !fs::exists(fs::symlink_status(file, x)), ourOwn = listed && c != theirs.end() && Ours(file, c->second, false);
      if ((!free && !ourOwn) || !MakeFolder(fs::path(file).parent_path().string())) continue;
      ::rename((from + "/" + n).c_str(), file.c_str());
    }
  }

  void Leave() {
    std::string why;
    std::string const kept = at.Of(state.good) + kLib;
    if (state.good.empty() || state.goodHash.empty() || HashOf(kept) != state.goodHash) {
      Say("previous version cannot be restored: backup missing or changed");
      state.leaving.clear(), state.good.clear(), state.goodHash.clear();
      Save();
      return;
    }
    bool ok = CopyFile(kept, at.Work() + kLib, why) && Rename(at.Work() + kLib, at.Lib(), why);
    if (!ok && !Rename(kept, at.Lib(), why)) return Say("previous version not restored yet: " + why);
    state.leaving.clear();
    Save();
    Say("version " + state.good + " restored: active from the next start");
  }

  Places at;
  Version run;
  std::string me;
  Log log;
  Lacks lacks;
  mutable std::mutex m;
  bool trial = false;
  std::string last;
};

inline Package const* For(Release const& r, Version const& game) {
  for (auto const& p : r.files)
    if (p.game == game) return &p;
  return nullptr;
}
inline Release const* Newer(std::vector<Release> const& list, Version const& game, Version const& running, State const& state, int64_t now = 0) {
  Release const* best = nullptr;
  for (auto const& r : list) {
    Package const* f = For(r, game);
    std::string const id = r.version.Id();
    if (!f || f->base != kBase || !(running < r.version) || state.faulty.count(id) || (f->sha256 == state.refused && now < state.refusedUntil)) continue;
    if (state.missed == id && state.misses >= kMostMisses) continue;
    if (!best || best->version < r.version) best = &r;
  }
  return best;
}
}
