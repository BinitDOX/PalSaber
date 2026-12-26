#pragma once
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "Core/JournalCrypt.hpp"
#include "Utils/SyncedFile.hpp"

namespace PalSaber::Seal {
using Bytes = std::string;
using Random = std::function<bool(uint8_t* out, size_t n)>;
using Log = std::function<void(std::string const&)>;

enum class Got { Ok, Refused, Failed };
enum class Look { There, Missing, Unsure };

struct Backend {
  virtual ~Backend() = default;
  virtual Look Find(std::string const& alias) = 0;
  virtual Got Make(std::string const& alias) = 0;
  virtual Got Wrap(std::string const& alias, Bytes const& key, Bytes& iv, Bytes& wrapped) = 0;
  virtual Got Unwrap(std::string const& alias, Bytes const& iv, Bytes const& wrapped, Bytes& key) = 0;
  virtual Got Use(Bytes const& key) = 0;
  virtual Got Encrypt(Bytes const& nonce, Bytes const& ad, Bytes const& in, Bytes& out) = 0;
  virtual Got Decrypt(Bytes const& nonce, Bytes const& ad, Bytes const& in, Bytes& out) = 0;
  virtual void Pause(int ms) = 0;
};

constexpr uint64_t kGone = 1ull << 63;
constexpr size_t kKey = 32, kNonce = 12, kTag = 16;
constexpr std::string_view kLine = "e2:", kMagic = "PALSEAL2", kSuffix = ".sealed";
inline bool IsSealedLine(std::string_view s) { return s.substr(0, kLine.size()) == kLine; }
inline void Wipe(Bytes& b) {
  volatile char* p = b.data();
  for (size_t i = 0; i < b.size(); i++) p[i] = 0;
  b.clear();
}

enum class Read { Ok, None, Error };
inline constexpr size_t kMostRead = 64u << 20;
inline constexpr size_t kMostSaved = 48u << 20;
inline Read ReadFile(std::string const& path, Bytes& out) {
  out.clear();
  int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
  if (fd < 0) return errno == ENOENT ? Read::None : Read::Error;
  struct stat st;
  if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || (uint64_t)st.st_size > kMostRead) return ::close(fd), Read::Error;
  char b[16384];
  for (;;) {
    ssize_t n = ::read(fd, b, sizeof b);
    if (n < 0 && errno == EINTR) continue;
    if (n < 0) return ::close(fd), out.clear(), Read::Error;
    if (n == 0) break;
    if (out.size() + (size_t)n > kMostRead) return ::close(fd), out.clear(), Read::Error;
    out.append(b, (size_t)n);
  }
  ::close(fd);
  return Read::Ok;
}
inline int64_t WrittenAt(std::string const& path) {
  struct stat s;
  return ::stat(path.c_str(), &s) == 0 ? (int64_t)s.st_mtim.tv_sec * 1000000000 + s.st_mtim.tv_nsec : -1;
}
inline void SyncDir(std::string const& dir) {
  if (int d = ::open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC); d >= 0) ::fsync(d), ::close(d);
}
inline std::string DirOf(std::string const& path) { return std::filesystem::path(path).parent_path().string(); }
inline bool MoveTo(std::string const& from, std::string& to) {
  std::error_code e;
  std::filesystem::create_directories(DirOf(to), e);
  std::string free = to;
  for (int n = 2; ::access(free.c_str(), F_OK) == 0 || ::access((free + std::string(kSuffix)).c_str(), F_OK) == 0; n++) {
    if (n > 999) return false;
    free = to + "-" + std::to_string(n);
  }
  if (::rename(from.c_str(), free.c_str()) != 0) return false;
  to = free;
  SyncDir(DirOf(to)), SyncDir(DirOf(from));
  return true;
}
inline std::string Stamp() {
  std::time_t t = std::time(nullptr);
  std::tm l{};
  localtime_r(&t, &l);
  char b[32];
  std::strftime(b, sizeof b, "%Y-%m-%d_%H%M%S", &l);
  return b;
}

inline uint64_t TakeCounter(std::string& text) {
  for (std::string_view head : {std::string_view("{\"_saves\":"), std::string_view("# saves ")}) {
    if (text.compare(0, head.size(), head) != 0) continue;
    size_t at = head.size();
    uint64_t n = 0;
    for (; at < text.size() && at < head.size() + 18 && text[at] >= '0' && text[at] <= '9'; at++) n = n * 10 + (uint64_t)(text[at] - '0');
    if (at == head.size() || at >= text.size()) return 0;
    if (head[0] == '#' && text[at] == '\n') return text.erase(0, at + 1), n;
    if (head[0] == '{' && text[at] == ',') return text.replace(0, at + 1, "{"), n;
    if (head[0] == '{' && text[at] == '}') return text.replace(0, at, "{"), n;
    return 0;
  }
  return 0;
}
inline std::string WithCounter(std::string const& text, uint64_t n) {
  if (text.empty() || text[0] != '{') return "# saves " + std::to_string(n) + "\n" + text;
  size_t next = text.find_first_not_of(" \t\r\n", 1);
  bool none = next != std::string::npos && text[next] == '}';
  return "{\"_saves\":" + std::to_string(n) + (none ? "" : ",") + text.substr(1);
}

struct Keyring {
  int dk = 0;
  std::string alias;
  Bytes iv, wrapped;
  std::string moving;
};
inline std::string Write(Keyring const& k) {
  auto b64 = [](Bytes const& b) { return JournalCrypt::Base64((uint8_t const*)b.data(), b.size()); };
  return "{\"v\":1,\"dk\":" + std::to_string(k.dk) + ",\"slots\":[{\"kind\":\"keystore\",\"alias\":\"" + k.alias + "\",\"iv\":\"" + b64(k.iv) +
         "\",\"wrapped\":\"" + b64(k.wrapped) + "\"}]" + (k.moving.empty() ? "" : ",\"moving\":\"" + k.moving + "\"") + "}\n";
}
enum class Ring { Ok, Newer, Broken };
inline Ring Parse(std::string const& s, Keyring& k) {
  size_t at = 0;
  auto lit = [&](std::string_view w) { return s.compare(at, w.size(), w) == 0 ? (at += w.size(), true) : false; };
  auto until = [&](char end, std::string& out) {
    size_t e = s.find(end, at);
    if (e == std::string::npos) return false;
    out = s.substr(at, e - at), at = e;
    return true;
  };
  std::string v, dk, iv, wrapped;
  if (!lit("{\"v\":") || !until(',', v) || v.empty() || v.size() > 4 || v.find_first_not_of("0123456789") != std::string::npos) return Ring::Broken;
  if (v != "1") return Ring::Newer;
  k = {};
  if (!lit(",\"dk\":") || !until(',', dk) || dk.empty() || dk.size() > 3 || dk.find_first_not_of("0123456789") != std::string::npos) return Ring::Broken;
  for (char c : dk) k.dk = k.dk * 10 + (c - '0');
  if (!lit(",\"slots\":[{\"kind\":\"keystore\",\"alias\":\"") || !until('"', k.alias) || !lit("\",\"iv\":\"") || !until('"', iv) || !lit("\",\"wrapped\":\"") ||
      !until('"', wrapped) || !lit("\"}]"))
    return Ring::Broken;
  if (lit(",\"moving\":\"") && (!until('"', k.moving) || !lit("\""))) return Ring::Broken;
  if (!lit("}\n") || at != s.size()) return Ring::Broken;
  if (!JournalCrypt::Unbase64(iv, k.iv) || !JournalCrypt::Unbase64(wrapped, k.wrapped)) return Ring::Broken;
  if (k.dk < 1 || k.dk > 255 || k.alias.empty() || k.iv.size() != kNonce || k.wrapped.size() != kKey + kTag) return Ring::Broken;
  if (k.moving.find('/') != std::string::npos || k.moving == "." || k.moving == "..") return Ring::Broken;
  return Ring::Ok;
}

enum class State {
  Fresh,
  Loaded,
  Locked,
  ReadOnly,
};
struct Loaded {
  State state = State::Fresh;
  std::string text;
};

class Store {
 public:
  struct Options {
    std::string dir;
    Random random;
    Log log;
    std::string keyName = "palsaber_dk_";
  };
  Store(Options o, Backend& b) : opt(std::move(o)), back(b), before(MaybeThere("keyring.json") || MaybeThere("sealed.here") || !SealedFiles().empty()) {}
  bool SealedBefore() const { return before; }

  bool OpenKey() {
    away = false;
    if (!FindKey()) {
      if (away) CountAway();
      return false;
    }
    return Opened();
  }
  static constexpr int kAwayStarts = 5, kAwayDays = 2;
  bool OfferNew() const { return offer; }
  bool BeginNew() {
    std::string text;
    Keyring old;
    if (!offer || ReadFile(opt.dir + "keyring.json", text) != Read::Ok || Parse(text, old) != Ring::Ok) return false;
    return NewKey(nullptr, text, true) && Opened();
  }

 private:
  bool Opened() {
    offer = false;
    if (std::string a = opt.dir + "key.away"; ::access(a.c_str(), F_OK) == 0) ::unlink(a.c_str());
    if (std::string d = opt.dir + "key.doubt"; ::access(d.c_str(), F_OK) == 0) ::unlink(d.c_str());
    if (std::string mark = opt.dir + "sealed.here"; ::access(mark.c_str(), F_OK) != 0 && !SyncedFile::Replace(mark, "1\n"))
      return Say("marker sealed.here not written: no key this session"), false;
    return true;
  }
  void CountAway() {
    if (countedAway) return;
    std::string path = opt.dir + "key.away", was;
    long long n = 0, span = 0, last = 0, now = (long long)std::time(nullptr);
    Read r = ReadFile(path, was);
    if (r == Read::Error) return Say("key.away not readable: not counted this start");
    if (r == Read::Ok && (std::sscanf(was.c_str(), "%lld %lld %lld", &n, &span, &last) != 3 || n < 1 || span < 0)) n = span = 0;
    auto enough = [&] { return n >= kAwayStarts && span >= kAwayDays * 86400LL; };
    if (!enough()) {
      if ((made.alias.empty() && !MakeKey(nullptr)) || TryKey(made) != Got::Ok) return;
      if (n++) span += std::clamp(now - last, 0LL, 86400LL);
      if (!SyncedFile::Replace(path, std::to_string(n) + " " + std::to_string(span) + " " + std::to_string(now) + "\n")) return;
    }
    countedAway = true, offer = enough();
  }
  bool FindKey() {
    std::string path = opt.dir + "keyring.json", text;
    Read r = ReadFile(path, text);
    if (r == Read::Error) return Say("keyring not readable: no key this session"), false;
    Keyring old;
    Ring kind = r == Read::Ok ? Parse(text, old) : Ring::Broken;
    if (r == Read::Ok && kind == Ring::Newer) return Say("keyring is from a newer mod version: unchanged, no key this session"), false;
    if (kind == Ring::Ok) {
      Got g = TryKey(old);
      if (g == Got::Ok) return ring = old, proven = old.alias != made.alias, true;
      if (g == Got::Failed) return away = true, Say("key store error: no key this session"), false;
      if (!missing && !SecondStart("key store rejects the keyring", text)) return false;
      return NewKey(&old, text, true);
    }
    if (r == Read::None && !before) return NewKey(nullptr, "", false);
    if (!SecondStart(r == Read::Ok ? "keyring is corrupt" : "keyring is missing", text)) return false;
    return NewKey(nullptr, text, true);
  }

  bool SecondStart(char const* what, std::string const& text) {
    std::string path = opt.dir + "key.doubt", mark = std::to_string(text.size()) + " " + std::to_string(Hash(text)) + "\n", was;
    Read r = doubtNow ? Read::None : ReadFile(path, was);
    if (r == Read::Ok && was == mark) return true;
    if (!doubtNow && r != Read::Error) doubtNow = SyncedFile::Replace(path, mark);
    return Say(std::string(what) + ": retry at the next start"), false;
  }
  bool MaybeThere(char const* n) const { return ::access((opt.dir + n).c_str(), F_OK) == 0 || errno != ENOENT; }

 public:
  bool Proven() const { return proven; }
  bool NewDiary() const {
    std::lock_guard l(m);
    return !ring.moving.empty();
  }

  bool MoveAside() {
    std::lock_guard l(m);
    if (ring.moving.empty()) return true;
    bool all = true;
    int moved = 0;
    for (auto const& n : SealedFiles()) {
      Bytes raw;
      Whole w;
      std::string plainName = n.substr(0, n.size() - kSuffix.size());
      Read r = ReadFile(opt.dir + n, raw);
      Got g = r == Read::Ok ? OpenWhole(plainName, raw, w) : r == Read::None ? Got::Ok : Got::Failed;
      if (g == Got::Ok) continue;
      std::string to = LockedDir() + n;
      if (g == Got::Refused && MoveTo(opt.dir + n, to)) moved++;
      else all = false, Say("could not move " + n + " to locked/ yet");
    }
    if (moved) Say("new key: " + std::to_string(moved) + " files of the old key moved to " + LockedDir() + ", not readable");
    return aside = all;
  }
  bool NewDiaryDone() {
    std::lock_guard l(m);
    if (ring.moving.empty()) return true;
    if (!aside) return false;
    Keyring k = ring;
    k.moving.clear();
    std::string why;
    if (!SyncedFile::Replace(opt.dir + "keyring.json", Write(k), &why)) return Say("keyring not saved (" + why + ")"), false;
    ring.moving.clear();
    return true;
  }
  void StartSealing() { sealed = true; }
  bool Sealing() const { return sealed; }

  std::string SealLine(std::string_view kind, std::string_view plain) {
    Bytes b;
    if (!sealed || SealBytes("e2|" + std::string(kind), Bytes(plain), b) != Got::Ok) return {};
    return std::string(kLine) + JournalCrypt::Base64((uint8_t const*)b.data(), b.size());
  }
  Got OpenLine(std::string_view kind, std::string_view stored, std::string& plain) {
    plain.clear();
    if (!IsSealedLine(stored)) return plain = std::string(stored), Got::Ok;
    if (!sealed) return Got::Failed;
    Bytes b;
    if (!JournalCrypt::Unbase64(stored.substr(kLine.size()), b)) return Got::Refused;
    return OpenBytes("e2|" + std::string(kind), b, plain);
  }

  Loaded Load(std::string const& path) {
    std::lock_guard l(m);
    Loaded r = LoadLocked(path);
    SealLeftovers(path);
    return r;
  }
  bool Save(std::string const& path, std::string const& text, std::string* why = nullptr) {
    std::lock_guard l(m);
    bool unread = !files.count(path) && LoadLocked(path).state == State::Loaded;
    File& f = files[path];
    auto no = [&](char const* w) { return why ? (void)(*why = w) : (void)0, false; };
    if (text.size() > kMostSaved) return no("too large to save: existing file unchanged");
    if (f.readOnly) return no("existing file could not be read or moved");
    if (f.locked) return no("file is sealed and not opened yet");
    if (unread) return files.erase(path), no("existing file has not been read yet");
    if (!f.sealed) {
      if (!SyncedFile::Replace(path, WithCounter(text, f.counter + 1), why)) return false;
      return f.counter++, true;
    }
    Whole w{f.counter + 1, f.fromSize, f.fromHash, text, f.gone};
    Bytes raw;
    if (!SealChecked(Name(path), w, raw)) return no("sealing failed");
    if (!SyncedFile::Replace(path + std::string(kSuffix), raw, why)) return false;
    return f.counter++, true;
  }
  bool SetAside(std::string const& path, std::string* bad = nullptr) {
    std::lock_guard l(m);
    if (!files.count(path)) LoadLocked(path);
    File& f = files[path];
    if (f.readOnly || f.locked) return false;
    std::string p = path, s = path + std::string(kSuffix);
    bool ok = true, named = false;
    for (auto const& one : {s, p}) {
      if (!f.sealed && one == s) continue;
      if (::access(one.c_str(), F_OK) != 0) continue;
      std::string to = one + "." + Stamp() + ".bad";
      if (!MoveTo(one, to)) ok = false;
      else if (bad && !named) *bad = to, named = true;
    }
    if (!ok) return f.readOnly = true, false;
    f.counter = 0, f.fromSize = f.fromHash = 0, f.gone = false;
    SealLeftovers(path);
    return true;
  }

  enum class Move { Done, Waiting, Failed };
  Move MoveLines(std::string const& path, std::string const& kind) {
    std::lock_guard l(m);
    if (!sealed) return Move::Failed;
    std::string const copyPath = path + ".sealing", name = Name(path);
    Bytes live, copy;
    Read rl = ReadFile(path, live), rc = ReadFile(copyPath, copy);
    auto keepCopy = [&] {
      std::string to = copyPath + "." + Stamp() + ".old";
      return MoveTo(copyPath, to) ? Say(name + ": sealed copy has more lines than the file: renamed to " + to), true : false;
    };
    if (rl == Read::None) return rc == Read::None || (rc == Read::Ok && keepCopy()) ? Move::Done : Move::Failed;
    if (rl != Read::Ok || rc == Read::Error) return Move::Failed;
    auto lines = Lines(live);
    auto plainFrom = [&](size_t from) { return std::any_of(lines.begin() + (long)from, lines.end(), [](auto const& s) { return !IsSealedLine(s); }); };
    if (rc == Read::Ok && Lines(copy).size() > lines.size()) {
      if (!keepCopy()) return Move::Failed;
      rc = Read::None;
    }
    if (!plainFrom(0)) return rc == Read::None || ::unlink(copyPath.c_str()) == 0 ? Move::Done : Move::Failed;
    if (rc == Read::Ok) {
      auto had = Lines(copy);
      Got g = SameLines(kind, lines, had);
      if (g == Got::Failed) return Move::Failed;
      if (g == Got::Ok && !plainFrom(had.size())) {
        if (!proven || movedNow.count(path)) return Move::Waiting;
        for (size_t i = had.size(); i < lines.size(); i++) had.emplace_back(lines[i]);
        if (!SyncedFile::Replace(path, Joined(had))) return Move::Failed;
        ::unlink(copyPath.c_str());
        return Say(name + ": sealed, plain lines removed"), Move::Done;
      }
    }
    if (int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC); fd < 0 || ::fsync(fd) != 0 || ::close(fd) != 0) return Move::Failed;
    std::vector<std::string> out;
    for (auto const& s : lines) {
      out.push_back(IsSealedLine(s) ? std::string(s) : SealLine(kind, s));
      if (out.back().empty()) return Move::Failed;
    }
    if (!SyncedFile::Replace(copyPath, Joined(out)) || ReadFile(copyPath, copy) != Read::Ok) return Move::Failed;
    auto had = Lines(copy);
    if (had.size() != lines.size() || SameLines(kind, lines, had) != Got::Ok) return ::unlink(copyPath.c_str()), Move::Failed;
    movedNow[path] = true;
    return Move::Waiting;
  }

 private:
  struct Whole {
    uint64_t counter = 0, fromSize = 0, fromHash = 0;
    std::string text;
    bool gone = false;
  };
  struct File {
    bool sealed = false, readOnly = false, locked = false, gone = false;
    uint64_t counter = 0, fromSize = 0, fromHash = 0;
  };
  std::string LockedDir() const { return opt.dir + "locked/" + ring.moving + "/"; }
  void Say(std::string const& s) const {
    std::lock_guard l(sayM);
    if (opt.log && s != said) opt.log(s);
    said = s;
  }
  mutable std::mutex sayM;
  mutable std::string said;
  static std::vector<std::string_view> Lines(std::string_view s) {
    std::vector<std::string_view> out;
    for (size_t at = 0; at < s.size();) {
      size_t end = std::min(s.find('\n', at), s.size());
      if (end > at) out.push_back(s.substr(at, end - at));
      at = end + 1;
    }
    return out;
  }
  template <class V>
  static std::string Joined(V const& lines) {
    std::string out;
    for (auto const& s : lines) out += s, out += '\n';
    return out;
  }
  Got SameLines(std::string const& kind, std::vector<std::string_view> const& live, std::vector<std::string_view> const& had) {
    if (had.empty() || had.size() > live.size()) return Got::Refused;
    std::string plain;
    for (size_t i = 0; i < had.size(); i++) {
      if (IsSealedLine(live[i]) && had[i] == live[i]) continue;
      if (IsSealedLine(live[i]) || !IsSealedLine(had[i])) return Got::Refused;
      if (Got g = OpenLine(kind, had[i], plain); g != Got::Ok) return g;
      if (plain != live[i]) return Got::Refused;
    }
    return Got::Ok;
  }
  static std::string Name(std::string const& path) { return std::filesystem::path(path).filename().string(); }
  static uint64_t Hash(std::string_view s) {
    uint64_t h = 14695981039346656037ull;
    for (unsigned char c : s) h = (h ^ c) * 1099511628211ull;
    return h;
  }

  Got SealBytes(std::string const& what, Bytes const& plain, Bytes& out) {
    Bytes nonce, ct;
    char id = (char)(uint8_t)ring.dk;
    Got g = Got::Failed;
    for (int i = 0; i < 2 && g != Got::Ok; i++) {
      nonce.assign(kNonce, '\0');
      if (!opt.random || !opt.random((uint8_t*)nonce.data(), kNonce)) return Got::Failed;
      g = back.Encrypt(nonce, id + what, plain, ct);
      if (g == Got::Ok && ct.size() != plain.size() + kTag) g = Got::Failed;
    }
    if (g == Got::Ok) out = id + nonce + ct;
    return g;
  }
  Got OpenBytes(std::string const& what, std::string_view raw, Bytes& plain) {
    if (raw.size() < 1 + kNonce + kTag || (uint8_t)raw[0] != ring.dk) return Got::Refused;
    Got g = back.Decrypt(Bytes(raw.substr(1, kNonce)), raw[0] + what, Bytes(raw.substr(1 + kNonce)), plain);
    if (g == Got::Failed) g = back.Decrypt(Bytes(raw.substr(1, kNonce)), raw[0] + what, Bytes(raw.substr(1 + kNonce)), plain);
    if (g != Got::Ok) plain.clear();
    return g;
  }
  Got SealWhole(std::string const& name, Whole const& w, Bytes& raw) {
    Bytes in;
    for (uint64_t v : {w.counter | (w.gone ? kGone : 0), w.fromSize, w.fromHash})
      for (int k = 0; k < 8; k++) in += (char)(v >> (8 * k) & 255);
    Got g = SealBytes(std::string(kMagic) + "|" + name, in + w.text, raw);
    raw.insert(0, kMagic);
    return g;
  }
  bool SealChecked(std::string const& name, Whole const& w, Bytes& raw) { return SealWhole(name, w, raw) == Got::Ok && Same(name, raw, w); }
  bool OnDisk(std::string const& path, std::string const& name, Whole const& w) {
    Bytes raw;
    return ReadFile(path, raw) == Read::Ok && Same(name, raw, w);
  }
  bool Same(std::string const& name, Bytes const& raw, Whole const& w) {
    Whole s;
    return OpenWhole(name, raw, s) == Got::Ok && s.text == w.text && s.counter == w.counter && s.fromSize == w.fromSize && s.fromHash == w.fromHash && s.gone == w.gone;
  }
  Got OpenWhole(std::string const& name, std::string_view raw, Whole& w) {
    Bytes in;
    if (raw.substr(0, kMagic.size()) != kMagic) return Got::Refused;
    Got g = OpenBytes(std::string(kMagic) + "|" + name, raw.substr(kMagic.size()), in);
    if (g != Got::Ok) return g;
    if (in.size() < 24) return Got::Refused;
    uint64_t* v[] = {&w.counter, &w.fromSize, &w.fromHash};
    for (int i = 0; i < 3; i++) {
      *v[i] = 0;
      for (int k = 0; k < 8; k++) *v[i] |= (uint64_t)(uint8_t)in[(size_t)(i * 8 + k)] << (8 * k);
    }
    w.gone = w.counter & kGone, w.counter &= ~kGone;
    w.text = in.substr(24);
    return Got::Ok;
  }

  Got TryKey(Keyring const& k) {
    Look l = back.Find(k.alias);
    missing = l == Look::Missing;
    if (l == Look::Unsure) return Got::Failed;
    if (l == Look::Missing) return Got::Refused;
    Bytes dk;
    Got g = back.Unwrap(k.alias, k.iv, k.wrapped, dk);
    if (g != Got::Ok) return g;
    g = dk.size() == kKey && back.Use(dk) == Got::Ok ? Got::Ok : Got::Failed;
    Wipe(dk);
    return g;
  }
  bool NewKey(Keyring const* old, std::string const& oldText, bool gone) {
    if (made.alias.empty() && !MakeKey(old)) return false;
    Keyring k = made;
    if (TryKey(k) != Got::Ok) return Say("no working key created: no key this session"), false;
    for (int i = 0; old && i < 3; i++) {
      back.Pause(1000);
      if (TryKey(*old) != Got::Refused) return Say("old key found or key store state uncertain: no key this session"), false;
    }
    if (old && TryKey(k) != Got::Ok) return Say("key store stopped responding: no key this session"), false;
    return TakeKey(k, old, oldText, gone);
  }
  bool MakeKey(Keyring const* old) {
    Keyring k;
    uint8_t r[6];
    for (int tries = 0;; tries++) {
      if (!opt.random || !opt.random(r, sizeof r)) return Say("no random bytes: no key this session"), false;
      k.alias = opt.keyName;
      for (int i = 1; i < 6; i++) k.alias += "0123456789abcdef"[r[i] >> 4], k.alias += "0123456789abcdef"[r[i] & 15];
      Look l = back.Find(k.alias);
      if (l == Look::Missing) break;
      if (l == Look::Unsure) return Say("key store cannot confirm a free name: no key this session"), false;
      if (tries == 7) return Say("no free key name: no key this session"), false;
    }
    k.dk = 1 + r[0] % 255;
    if (old && k.dk == old->dk) k.dk = k.dk % 255 + 1;
    Bytes dk(kKey, '\0');
    if (!opt.random((uint8_t*)dk.data(), kKey)) return Say("no random bytes: no key this session"), false;
    bool ok = back.Make(k.alias) == Got::Ok && back.Wrap(k.alias, dk, k.iv, k.wrapped) == Got::Ok && k.iv.size() == kNonce && k.wrapped.size() == kKey + kTag;
    Wipe(dk);
    if (!ok) return Say("no working key created: no key this session"), false;
    return made = k, true;
  }
  bool TakeKey(Keyring k, Keyring const* old, std::string const& oldText, bool gone) {
    std::string why;
    if (gone) {
      k.moving = old && !old->moving.empty() ? old->moving : Stamp();
      std::string kept = opt.dir + "locked/" + k.moving + "/keyring.json";
      for (int n = 2; ::access(kept.c_str(), F_OK) == 0 && n < 1000; n++) kept = opt.dir + "locked/" + k.moving + "/keyring-" + std::to_string(n) + ".json";
      if (!oldText.empty() && !SyncedFile::Replace(kept, oldText, &why)) return Say("old keyring not backed up (" + why + "): no key this session"), false;
    }
    if (!SyncedFile::Replace(opt.dir + "keyring.json", Write(k), &why)) return Say("keyring not saved (" + why + "): no key this session"), false;
    std::string back2;
    Keyring check;
    if (ReadFile(opt.dir + "keyring.json", back2) != Read::Ok || Parse(back2, check) != Ring::Ok || TryKey(check) != Got::Ok)
      return Say("keyring verification failed: no key this session"), false;
    ring = check, proven = false;
    Say(gone ? "old key unavailable: new key and new diary created" : "new key created");
    return true;
  }
  std::vector<std::string> SealedFiles() const {
    std::vector<std::string> out;
    std::error_code e;
    for (std::filesystem::directory_iterator it(opt.dir, e), end; !e && it != end; it.increment(e)) {
      std::string n = it->path().filename().string();
      if (n.size() > kSuffix.size() && n.compare(n.size() - kSuffix.size(), kSuffix.size(), kSuffix) == 0) out.push_back(n);
    }
    std::sort(out.begin(), out.end());
    return out;
  }

  Loaded LoadLocked(std::string const& path) {
    bool const sealed = this->sealed;
    std::string const sealedPath = path + std::string(kSuffix), name = Name(path);
    if (files.count(path) && files[path].readOnly) return {State::ReadOnly, ""};
    bool plainRun = files.count(path) && !files[path].sealed && !files[path].locked;
    File& f = files[path];
    f = {};
    Bytes plain, raw;
    Read rp = ReadFile(path, plain), rs = ReadFile(sealedPath, raw);
    if (rp == Read::Error) return Say(name + " not readable: not overwritten this session"), f.readOnly = true, Loaded{State::ReadOnly, ""};
    auto asPlain = [&]() -> Loaded {
      std::string t = plain;
      f.counter = TakeCounter(t);
      f.locked = rs != Read::None || (!sealed && before);
      return {f.locked ? State::Locked : rp == Read::None ? State::Fresh : State::Loaded, t};
    };
    if (!sealed || plainRun) return asPlain();

    Whole w;
    Got g = rs == Read::Ok ? OpenWhole(name, raw, w) : Got::Failed;
    if (rs == Read::Error || (rs == Read::Ok && g == Got::Failed)) return Say(name + ": sealed copy cannot be opened now: not overwritten"), asPlain();
    if (rs == Read::Ok && g == Got::Refused) {
      std::string to = opt.dir + "locked/" + (ring.moving.empty() ? Stamp() : ring.moving) + "/" + name + std::string(kSuffix);
      if (!MoveTo(sealedPath, to)) return Say(name + ": sealed copy cannot be opened or moved: not overwritten"), f.readOnly = true, Loaded{State::ReadOnly, ""};
      Say(name + ": sealed copy cannot be opened (changed or other key): moved to " + to);
      rs = Read::None;
    }
    if (rs == Read::Ok && rp == Read::Ok) {
      std::string t = plain;
      uint64_t count = TakeCounter(t);
      if (w.fromSize == plain.size() && w.fromHash == Hash(plain)) {
        Bytes out;
        w.gone = true;
        bool go = proven && !movedNow.count(path) && SealChecked(name, w, out) && SyncedFile::Replace(sealedPath, out) && OnDisk(sealedPath, name, w);
        w.gone = go;
        if (go) {
          if (::unlink(path.c_str()) == 0) Say(name + ": sealed, plain copy removed");
          ::unlink((path + ".tmp").c_str());
          SyncDir(DirOf(path));
        }
      } else if (w.fromSize && !w.gone ? WrittenAt(path) > WrittenAt(sealedPath) : count > w.counter) {
        std::string to = sealedPath + "." + Stamp() + ".old";
        if (!MoveTo(sealedPath, to)) return Say(name + ": older sealed copy cannot be moved: not saved"), f.readOnly = true, Loaded{State::ReadOnly, ""};
        Say(name + ": plain copy is newer; sealed copy renamed to " + to);
        rs = Read::None;
      } else {
        std::string to = path + "." + Stamp() + ".old";
        if (MoveTo(path, to)) Say(name + ": sealed copy is newer; plain copy renamed to " + to);
        else Say(name + ": sealed copy is newer; plain copy could not be moved");
      }
    }
    if (rs == Read::Ok) {
      if (::access(path.c_str(), F_OK) != 0) w.gone = true, w.fromSize = w.fromHash = 0;
      f.sealed = true, f.counter = w.counter, f.fromSize = w.fromSize, f.fromHash = w.fromHash, f.gone = w.gone;
      TakeCounter(w.text);
      return {State::Loaded, w.text};
    }
    if (rp == Read::None) return f.sealed = true, Loaded{State::Fresh, ""};

    std::string t = plain, why = "sealing not possible now";
    Whole n{TakeCounter(t) + 1, plain.size(), Hash(plain), plain, false};
    Bytes out;
    if (!SealChecked(name, n, out) || !SyncedFile::Replace(sealedPath, out, &why)) return Say(name + ": not sealed (" + why + "): plain this session"), asPlain();
    if (!OnDisk(sealedPath, name, n)) {
      ::unlink(sealedPath.c_str());
      return Say(name + ": sealed copy verification failed: plain this session"), rs = Read::None, asPlain();
    }
    movedNow[path] = true;
    f.sealed = true, f.counter = n.counter, f.fromSize = n.fromSize, f.fromHash = n.fromHash;
    Say(name + ": sealed; plain copy to be removed at the next start");
    return {State::Loaded, t};
  }

  static bool Ours(std::string_view s) {
    if (s == "bad" || s == "tmp") return true;
    auto digits = [&](size_t least) {
      size_t n = 0;
      while (n < s.size() && s[n] >= '0' && s[n] <= '9') n++;
      return n < least ? false : (s.remove_prefix(n), true);
    };
    auto lit = [&](std::string_view w) { return s.substr(0, w.size()) == w ? (s.remove_prefix(w.size()), true) : false; };
    if (s.size() > 4 && s[4] == '-') {
      if (!digits(4) || !lit("-") || !digits(2) || !lit("-") || !digits(2) || !lit("_") || !digits(6)) return false;
    } else if (!digits(9)) {
      return false;
    }
    if (lit("-") && !digits(1)) return false;
    if (!lit(".old") && !lit(".bad")) return false;
    return s.empty() || (lit("-") && digits(1) && s.empty());
  }
  void SealLeftovers(std::string const& path) {
    if (!sealed || files[path].locked) return;
    std::string const dir = DirOf(path), head = Name(path) + ".";
    std::vector<std::string> names;
    std::error_code e;
    for (std::filesystem::directory_iterator it(dir, e), end; !e && it != end; it.increment(e)) {
      std::string n = it->path().filename().string();
      if (n.compare(0, head.size(), head) == 0 && Ours(std::string_view(n).substr(head.size()))) names.push_back(n);
    }
    for (auto const& n : names) {
      std::string const at = dir + "/" + n, to = at + std::string(kSuffix);
      Bytes plain, raw;
      if (ReadFile(at, plain) != Read::Ok) continue;
      Whole w, has;
      w.text = plain, w.gone = true;
      Read rs = ReadFile(to, raw);
      Got g = rs == Read::Ok ? OpenWhole(n, raw, has) : Got::Failed;
      if (rs == Read::Error || (rs == Read::Ok && g == Got::Failed)) continue;
      if (g == Got::Ok && has.text == plain) {
        if (!proven || movedNow.count(at)) continue;
        if (::unlink(at.c_str()) == 0) SyncDir(dir), Say(n + ": sealed, plain copy removed");
        continue;
      }
      if (rs == Read::Ok) {
        std::string aside = opt.dir + "locked/" + Stamp() + "/" + n + std::string(kSuffix);
        if (!MoveTo(to, aside)) continue;
      }
      if (!SealChecked(n, w, raw) || !SyncedFile::Replace(to, raw)) continue;
      if (OnDisk(to, n, w)) movedNow[at] = true, Say(n + ": sealed; plain copy to be removed at the next start");
      else ::unlink(to.c_str());
    }
  }

  Options opt;
  Backend& back;
  Keyring ring, made;
  bool const before;
  bool proven = false, aside = false, missing = false, doubtNow = false, away = false, countedAway = false;
  std::atomic<bool> offer{false};
  std::atomic<bool> sealed{false};
  mutable std::mutex m;
  std::map<std::string, File> files;
  std::map<std::string, bool> movedNow;
};
}
