#pragma once
#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "Utils/ReadFile.hpp"

namespace PalSaber::JournalFile {
inline void Quote(std::string& out, std::string_view s) {
  static constexpr char kHex[] = "0123456789abcdef";
  out += '"';
  for (unsigned char c : s) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20) {
          out += "\\u00";
          out += kHex[c >> 4];
          out += kHex[c & 15];
        } else {
          out += (char)c;
        }
    }
  }
  out += '"';
}
inline void Number(std::string& out, double v, int digits = 3) {
  if (!(v == v) || v > 1e300 || v < -1e300) v = 0;
  char b[48];
  int n = std::snprintf(b, sizeof b, "%.*f", digits, v);
  if (digits > 0 && n > 0 && n < (int)sizeof b) {
    while (n > 1 && b[n - 1] == '0') n--;
    if (b[n - 1] == '.') n--;
  }
  out.append(b, (size_t)std::max(0, n));
}

inline bool ReplaceSynced(std::string const& path, std::string_view data, int mode) {
  std::string part = path + ".part";
  ::unlink(part.c_str());
  int fd = ::open(part.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, mode);
  if (fd < 0) return false;
  bool ok = true;
  for (size_t at = 0; ok && at < data.size();) {
    ssize_t n = ::write(fd, data.data() + at, data.size() - at);
    if (n < 0 && errno == EINTR) continue;
    ok = n > 0, at += n > 0 ? (size_t)n : 0;
  }
  ok = ok && ::fsync(fd) == 0;
  ok = ::close(fd) == 0 && ok;
  if (!ok || ::rename(part.c_str(), path.c_str()) != 0) return ::unlink(part.c_str()), false;
  std::string dir = std::filesystem::path(path).parent_path().string();
  if (int d = ::open(dir.empty() ? "." : dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC); d >= 0) ::fsync(d), ::close(d);
  return true;
}

struct Cipher {
  std::function<std::string(std::string_view plain)> seal;
  std::function<std::string(std::string_view stored)> open;
  std::function<bool(std::string_view stored)> sealed;
  std::function<bool(std::string_view stored)> refused;
};

class Writer {
 public:
  using Log = std::function<void(std::string const&)>;
  struct Options {
    std::string dir;
    size_t rotateAt = 1u << 20;
    int keepFiles = 64;
    float period = 20;
    size_t holdLimit = 256u << 10;
    Cipher cipher;
    bool newKey = false;
    bool migrate = true;
    Log log;
  };

  ~Writer() { Close(); }
  void Open(Options o) {
    if (worker.joinable()) return;
    opt = std::move(o);
    noSummary = false;
    pending.reserve(64u << 10), spare.reserve(64u << 10);
    stop = false;
    worker = std::thread([this] { Work(); });
  }
  void Close() {
    if (!worker.joinable()) return;
    {
      std::lock_guard l(m);
      stop = true, now = true;
    }
    wake.notify_all();
    worker.join();
  }
  bool IsOpen() const { return worker.joinable(); }

  void Append(std::string_view line) {
    bool big;
    {
      std::lock_guard l(m);
      pending.append(line);
      pending += '\n';
      lines++;
      big = pending.size() > opt.holdLimit;
    }
    if (big) wake.notify_all();
  }
  void Summary(std::string json) {
    std::lock_guard l(m);
    summary = std::move(json), summaryDirty = true;
  }
  void EndSession(std::string json) {
    std::lock_guard l(m);
    ended = std::move(json), summaryDirty = false, summary.clear();
  }
  void Flush() {
    {
      std::lock_guard l(m);
      now = true;
    }
    wake.notify_all();
  }
  void Hold(bool on) {
    {
      std::lock_guard l(m);
      held = on;
    }
    if (!on) wake.notify_all();
  }
  void Drain() {
    Flush();
    std::unique_lock l(m);
    uint64_t want = lines;
    done.wait_for(l, std::chrono::seconds(10), [&] { return written >= want && !now && !writing; });
  }
  uint64_t Lines() const {
    std::lock_guard l(m);
    return written;
  }
  int CurrentFile() const {
    std::lock_guard l(m);
    return fileNo;
  }

  static std::string FileName(int n) {
    char b[40];
    std::snprintf(b, sizeof b, "journal_%05d.jsonl", n);
    return b;
  }

  std::string Unseal(std::string_view s) const { return opt.cipher.open ? opt.cipher.open(s) : std::string(s); }
 private:
  void Say(std::string const& s) const {
    if (opt.log) opt.log(s);
  }
  std::string Seal(std::string_view s) const { return opt.cipher.seal ? opt.cipher.seal(s) : std::string(s); }

  void Scan() {
    {
      std::error_code e;
      std::string marker = opt.dir + "sealed.v1";
      std::filesystem::create_directories(opt.dir, e);
      if (!opt.cipher.seal) {
        std::filesystem::remove(marker, e);
      } else if (opt.migrate && opt.cipher.sealed) {
        bool locked = !opt.newKey || LockAway();
        int from = 0;
        if (!opt.newKey) {
          std::string had;
          if (ReadUpTo(marker, 4096, had) != Read::Ok || std::sscanf(had.c_str(), "%d", &from) != 1 || from < 0) from = 0;
        }
        int newest = 0;
        if (SealOld(from, newest) && locked) Replace(marker, std::to_string(std::max(1, newest)) + "\n");
      }
    }
    std::error_code e;
    std::filesystem::create_directories(opt.dir, e);
    int last = 0;
    for (std::filesystem::directory_iterator it(opt.dir, e), end; !e && it != end; it.increment(e)) {
      std::string n = it->path().filename().string();
      int id = 0;
      if (std::sscanf(n.c_str(), "journal_%d.jsonl", &id) == 1 && id > 0 && n == FileName(id)) last = std::max(last, id);
    }
    {
      std::lock_guard l(m);
      fileNo = std::max(1, last);
    }
    fileSize = (size_t)std::filesystem::file_size(opt.dir + FileName(fileNo), e);
    if (e) fileSize = 0;
    std::vector<std::string> unfinished;
    for (std::filesystem::directory_iterator it(opt.dir, e), end; !e && it != end; it.increment(e))
      if (IsUnread(it->path().filename().string())) unfinished.push_back(it->path().filename().string());
    std::sort(unfinished.begin(), unfinished.end());
    unfinished.push_back("session_open.json");
    for (auto const& name : unfinished) {
      std::string stored;
      if (Read r = ReadUpTo(opt.dir + name, kMostRead, stored); r != Read::Ok) {
        if (r == Read::Missing) continue;
        Say(name + " not fully readable (" + std::string(Why(r)) + "): unchanged");
        if (name == "session_open.json") noSummary = true;
        continue;
      }
      while (!stored.empty() && (stored.back() == '\n' || stored.back() == '\r')) stored.pop_back();
      std::string plain = Unseal(stored);
      if (plain.empty() || plain.front() != '{') {
        if (stored.empty()) {
          std::filesystem::remove(opt.dir + name, e);
          continue;
        }
        if (name != "session_open.json") continue;
        std::string to = FreeUnread();
        if (to.empty() || ::rename((opt.dir + name).c_str(), (opt.dir + to).c_str()) != 0) {
          Say("unfinished session not readable and not movable: no summary for this session");
          noSummary = true;
          continue;
        }
        Say("unfinished session not readable now: renamed to " + to);
        continue;
      }
      std::string s = Seal(plain);
      if (s.empty() || !AppendTo(opt.dir + "sessions.jsonl", s + "\n")) {
        Say("unfinished session not added to the index yet");
        if (name == "session_open.json") noSummary = true;
        continue;
      }
      Say("unfinished session added to the index");
      std::filesystem::remove(opt.dir + name, e);
    }
  }
  static bool IsUnread(std::string const& n) {
    int k = 0;
    char tail[8] = {};
    return std::sscanf(n.c_str(), "session_open.unread_%d.%7s", &k, tail) == 2 && k > 0 && std::string(tail) == "json";
  }
  std::string FreeUnread() const {
    for (int k = 1; k < 10000; k++) {
      std::string n = "session_open.unread_" + std::to_string(k) + ".json";
      if (::access((opt.dir + n).c_str(), F_OK) != 0 && errno == ENOENT) return n;
    }
    return "";
  }
  std::vector<std::string> OurFiles() const { return FilesIn(opt.dir); }
  static constexpr uintmax_t kMostRead = 64u << 20;
 public:
  static Read ReadLinesWhole(std::string const& path, std::vector<std::string>& out, bool growing = false) {
    out.clear();
    std::string all;
    Read r = ReadUpTo(path, kMostRead, all);
    if (r == Read::TooBig && growing) {
      std::error_code e;
      uintmax_t size = std::filesystem::file_size(path, e);
      if (e || size > kMostRead) return r;
      std::ifstream in(path, std::ios::binary);
      all.resize((size_t)size);
      if (!in || !in.read(all.data(), (std::streamsize)size)) return Read::Failed;
      size_t nl = all.rfind('\n');
      all.resize(nl == std::string::npos ? 0 : nl + 1);
      r = Read::Ok;
    }
    if (r != Read::Ok) return r;
    size_t at = 0;
    while (at < all.size()) {
      size_t nl = all.find('\n', at);
      if (nl == std::string::npos) nl = all.size();
      std::string line = all.substr(at, nl - at);
      if (!line.empty() && line.back() == '\r') line.pop_back();
      out.push_back(std::move(line));
      at = nl + 1;
    }
    return r;
  }
 private:
  bool LockAway() {
    auto refused = opt.cipher.refused ? opt.cipher.refused : [this](std::string_view s) { return opt.cipher.sealed && opt.cipher.sealed(s) && Unseal(s).empty(); };
    return LockAwayIn(opt.dir, refused, [this](std::string const& s) { Say(s); });
  }

 public:
  static bool LockAwayIn(std::string const& dir, std::function<bool(std::string_view)> const& refused, Log const& say) {
    std::error_code e;
    int moved = 0;
    bool ok = true;
    std::string stamp = std::to_string((long long)std::chrono::duration_cast<std::chrono::seconds>(
                                           std::chrono::system_clock::now().time_since_epoch()).count());
    for (auto const& n : FilesIn(dir)) {
      std::vector<std::string> lines;
      if (Read r = ReadLinesWhole(dir + n, lines); r != Read::Ok) {
        if (r != Read::Missing) ok = false, say ? say(n + " not fully readable (" + Why(r) + "): unchanged") : void();
        continue;
      }
      std::string away, kept;
      for (auto const& line : lines) {
        if (line.empty()) continue;
        (refused(line) ? away : kept) += line + "\n";
      }
      if (away.empty()) continue;
      std::filesystem::create_directories(dir + "locked/", e);
      if (!ReplaceSynced(dir + "locked/" + stamp + "_" + n, away, 0600)) {
        ok = false;
        if (say) say("could not move old lines of " + n + " to locked/");
        continue;
      }
      bool done = kept.empty() ? ::unlink((dir + n).c_str()) == 0 : ReplaceSynced(dir + n, kept, 0644);
      if (done) moved++;
      else ok = false, say ? say("could not remove the old lines from " + n) : void();
    }
    if (moved && say) say("new key: lines of the old key from " + std::to_string(moved) + " files moved to locked/");
    return ok;
  }
  static std::vector<std::string> FilesIn(std::string const& dir) {
    std::vector<std::string> out;
    std::error_code e;
    for (std::filesystem::directory_iterator it(dir, e), end; !e && it != end; it.increment(e)) {
      std::string n = it->path().filename().string();
      int id = 0;
      if ((std::sscanf(n.c_str(), "journal_%d.jsonl", &id) == 1 && id > 0 && n == FileName(id)) || n == "sessions.jsonl" || n == "session_open.json" || IsUnread(n))
        out.push_back(n);
    }
    std::sort(out.begin(), out.end());
    return out;
  }

 private:
  bool SealOld(int from, int& newest) {
    bool fine = true;
    auto files = OurFiles();
    newest = 0;
    for (auto const& n : files) newest = std::max(newest, std::atoi(n.c_str() + (n.rfind("journal_", 0) == 0 ? 8 : n.size())));
    int done = 0;
    for (auto const& n : files) {
      if (n.rfind("journal_", 0) == 0 && std::atoi(n.c_str() + 8) < from) continue;
      std::vector<std::string> lines;
      if (Read r = ReadLinesWhole(opt.dir + n, lines); r != Read::Ok) {
        if (r != Read::Missing) fine = false, Say(n + " not fully readable (" + Why(r) + "): unchanged");
        continue;
      }
      bool plain = false;
      for (auto const& l : lines) plain |= !l.empty() && !(opt.cipher.sealed && opt.cipher.sealed(l));
      if (!plain) continue;
      std::string out;
      bool ok = true;
      for (auto const& l : lines) {
        if (l.empty()) continue;
        std::string s = opt.cipher.sealed && opt.cipher.sealed(l) ? l : Seal(l);
        if (s.empty()) {
          ok = false;
          break;
        }
        out += s, out += '\n';
      }
      if (ok && Replace(opt.dir + n, out)) done++;
      else fine = false;
    }
    if (done) Say("sealed " + std::to_string(done) + " older files");
    return fine;
  }
  static bool PlainOrNone(std::string const& path) {
    std::error_code e;
    auto st = std::filesystem::status(path, e);
    return st.type() == std::filesystem::file_type::not_found || (!e && st.type() == std::filesystem::file_type::regular);
  }
  static bool EndsMidLine(std::string const& path) {
    if (!PlainOrNone(path)) return false;
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in || in.tellg() <= 0) return false;
    in.seekg(-1, std::ios::end);
    char c = 0;
    return in.get(c) && c != '\n';
  }
  static bool AppendTo(std::string const& path, std::string const& data) {
    if (!PlainOrNone(path)) return false;
    bool mend = EndsMidLine(path);
    std::ofstream f(path, std::ios::binary | std::ios::app);
    if (mend) f.put('\n');
    f.write(data.data(), (std::streamsize)data.size());
    f.close();
    return !f.fail();
  }
  static bool Replace(std::string const& path, std::string const& data) { return ReplaceSynced(path, data, 0644); }
  void WriteLines(std::string const& text) {
    std::string out;
    out.reserve(text.size() + 64);
    size_t at = 0;
    while (at < text.size()) {
      size_t nl = text.find('\n', at);
      if (nl == std::string::npos) nl = text.size();
      std::string line = Seal(std::string_view(text).substr(at, nl - at));
      if (line.empty() && at < nl) {
        at = nl + 1, dropped++;
        continue;
      }
      at = nl + 1;
      size_t have = fileSize + out.size();
      if (have > 0 && have + line.size() + 1 > opt.rotateAt) {
        if (!out.empty() && !AppendTo(opt.dir + FileName(fileNo), out)) Say("could not write " + FileName(fileNo));
        out.clear();
        Rotate();
      }
      out += line;
      out += '\n';
    }
    if (out.empty()) return;
    if (!AppendTo(opt.dir + FileName(fileNo), out)) return Say("could not write " + FileName(fileNo));
    fileSize += out.size();
  }
  void Rotate() {
    {
      std::lock_guard l(m);
      fileNo++;
    }
    fileSize = 0;
    Say("new file " + FileName(fileNo));
    int oldest = fileNo - opt.keepFiles;
    for (int n = oldest; n > 0 && n > oldest - 4; n--) {
      std::error_code e;
      if (std::filesystem::remove(opt.dir + FileName(n), e)) Say("deleted the oldest file, " + FileName(n));
    }
  }

  void Work() {
    try {
      Scan();
    } catch (std::exception const& e) {
      Say(std::string("journal: ") + e.what());
    }
    for (;;) {
      std::string sum, end;
      bool quit, haveSum = false;
      uint64_t upTo;
      {
        std::unique_lock l(m);
        auto due = [&] { return stop || now || (!held && !pending.empty()) || pending.size() > opt.holdLimit || (!held && (summaryDirty || !ended.empty())); };
        wake.wait_for(l, std::chrono::milliseconds((int)(opt.period * 1000)), [&] { return stop || now || pending.size() > opt.holdLimit; });
        if (!due()) continue;
        if (held && !now && !stop && pending.size() <= opt.holdLimit) continue;
        spare.clear();
        std::swap(pending, spare);
        upTo = lines;
        if (summaryDirty) sum = summary, haveSum = true, summaryDirty = false;
        end.swap(ended);
        quit = stop;
        now = false, writing = true;
      }
      try {
        if (!spare.empty()) WriteLines(spare);
        if (!end.empty()) {
          std::string s = Seal(end);
          if (!s.empty() && AppendTo(opt.dir + "sessions.jsonl", s + "\n")) {
            std::error_code e;
            if (!noSummary) std::filesystem::remove(opt.dir + "session_open.json", e);
          } else {
            Say("could not write sessions.jsonl");
            if (!s.empty() && !noSummary && !Replace(opt.dir + "session_open.json", s + "\n")) Say("could not write the session end");
          }
        } else if (std::string s = haveSum && !noSummary ? Seal(sum) : std::string(); haveSum && !noSummary && (s.empty() || !Replace(opt.dir + "session_open.json", s + "\n"))) {
          Say("could not write session_open.json");
        }
      } catch (std::exception const& e) {
        Say(std::string("journal error: ") + e.what());
      }
      {
        std::lock_guard l(m);
        written = upTo, writing = false;
      }
      done.notify_all();
      if (quit) return;
    }
  }

  Options opt;
  mutable std::mutex m;
  std::condition_variable wake, done;
  std::thread worker;
  std::string pending, spare, summary, ended;
  bool stop = false, now = false, held = false, summaryDirty = false;
  bool noSummary = false;
  bool writing = false;
  uint64_t lines = 0, written = 0, dropped = 0;
  int fileNo = 1;
  size_t fileSize = 0;
};
}
