#pragma once
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

#include "Updates/Sha256.hpp"

namespace PalSaber::Updates {
inline std::string Error(char const* what) { return std::string(what) + ": " + std::strerror(errno); }

class Out {
 public:
  explicit Out(std::string p) : path(std::move(p)) {
    ::unlink(path.c_str());
    fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
    if (fd < 0) why = Error("file creation failed");
  }
  ~Out() {
    if (fd >= 0) ::close(fd);
    if (!done) ::unlink(path.c_str());
  }
  Out(Out const&) = delete;
  bool Write(char const* p, size_t n) {
    if (fd < 0 || !why.empty()) return false;
    while (n) {
      ssize_t w = ::write(fd, p, n);
      if (w < 0 && errno == EINTR) continue;
      if (w <= 0) return why = w ? Error("write failed") : "write failed", false;
      p += w, n -= (size_t)w;
    }
    return true;
  }
  bool Done() {
    if (fd < 0 || !why.empty()) return false;
    if (::fsync(fd) != 0) return why = Error("disk sync failed"), false;
    int f = fd;
    fd = -1;
    if (::close(f) != 0) return why = Error("file close failed"), false;
    return done = true;
  }
  std::string why;

 private:
  std::string path;
  int fd = -1;
  bool done = false;
};

inline void SyncFolder(std::string const& file) {
  std::string dir = std::filesystem::path(file).parent_path().string();
  if (int d = ::open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC); d >= 0) ::fsync(d), ::close(d);
}
inline bool Rename(std::string const& from, std::string const& to, std::string& why) {
  if (::rename(from.c_str(), to.c_str()) != 0) return why = Error("file rename failed"), false;
  SyncFolder(to), SyncFolder(from);
  return true;
}
inline bool IsFile(std::string const& path) {
  struct stat s;
  return ::lstat(path.c_str(), &s) == 0 && S_ISREG(s.st_mode);
}
inline bool IsFolder(std::string path) {
  while (path.size() > 1 && path.back() == '/') path.pop_back();
  struct stat s;
  return ::lstat(path.c_str(), &s) == 0 && S_ISDIR(s.st_mode);
}
inline bool MakeFolder(std::string const& path) {
  std::error_code e;
  std::filesystem::create_directories(path, e);
  return IsFolder(path);
}
inline bool ReadPieces(std::string const& path, std::function<bool(char const*, size_t)> const& each) {
  int fd = ::open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
  if (fd < 0) return false;
  static thread_local char b[65536];
  bool ok = true;
  for (;;) {
    ssize_t n = ::read(fd, b, sizeof b);
    if (n < 0 && errno == EINTR) continue;
    if (n == 0) break;
    if (n < 0 || !each(b, (size_t)n)) {
      ok = false;
      break;
    }
  }
  ::close(fd);
  return ok;
}
inline bool ReadAll(std::string const& path, size_t most, std::string& out) {
  out.clear();
  return ReadPieces(path, [&](char const* p, size_t n) { return out.size() + n <= most && (out.append(p, n), true); });
}
inline std::string HashOf(std::string const& path) {
  Sha256 h;
  return ReadPieces(path, [&](char const* p, size_t n) { return h.Add(p, n), true; }) ? h.Hex() : std::string();
}
inline bool CopyFile(std::string const& from, std::string const& to, std::string& why) {
  Out out(to + ".part");
  if (!ReadPieces(from, [&](char const* p, size_t n) { return out.Write(p, n); }) || !out.Done()) return why = out.why.empty() ? Error("file read failed") : out.why, false;
  return Rename(to + ".part", to, why);
}
inline uint64_t FreeSpace(std::string const& path) {
  struct statvfs s;
  return ::statvfs(path.c_str(), &s) == 0 ? (uint64_t)s.f_bavail * s.f_frsize : 0;
}
}
