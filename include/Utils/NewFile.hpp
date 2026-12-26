#pragma once
#include <fcntl.h>
#include <unistd.h>

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <string>

namespace PalSaber::NewFile {
namespace detail {
inline void SyncDir(std::string const& path) {
  std::string dir = std::filesystem::path(path).parent_path().string();
  if (int d = ::open(dir.empty() ? "." : dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC); d >= 0) ::fsync(d), ::close(d);
}
inline bool Fail(std::string* why, char const* what, int err) {
  if (why) *why = std::string(what) + (err ? std::string(": ") + std::strerror(err) : "");
  return false;
}
}
inline bool Exists(std::string const& path) { return ::access(path.c_str(), F_OK) == 0; }

inline bool Write(std::string const& path, uint8_t const* data, size_t size, std::string* why = nullptr) {
  if (Exists(path)) return detail::Fail(why, "file already exists", 0);
  std::error_code ec;
  std::string dir = std::filesystem::path(path).parent_path().string();
  if (!dir.empty()) std::filesystem::create_directories(dir, ec);
  std::string part = path + ".part";
  int fd = ::open(part.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
  if (fd < 0) return detail::Fail(why, "open", errno);
  bool ok = true;
  for (size_t at = 0; ok && at < size;) {
    ssize_t n = ::write(fd, data + at, size - at);
    if (n < 0 && errno == EINTR) continue;
    if (n == 0) errno = ENOSPC;
    ok = n > 0, at += n > 0 ? (size_t)n : 0;
  }
  int err = ok ? 0 : errno;
  if (ok && ::fsync(fd) != 0) ok = false, err = errno;
  if (::close(fd) != 0 && ok) ok = false, err = errno;
  if (!ok) return ::unlink(part.c_str()), detail::Fail(why, "write (possibly disk full)", err);
  if (Exists(path)) return ::unlink(part.c_str()), detail::Fail(why, "file already exists", 0);
  if (::rename(part.c_str(), path.c_str()) != 0) return err = errno, ::unlink(part.c_str()), detail::Fail(why, "rename", err);
  detail::SyncDir(path);
  return true;
}
inline bool Move(std::string const& from, std::string const& to, std::string* why = nullptr) {
  if (Exists(to)) return detail::Fail(why, "file already exists", 0);
  std::error_code ec;
  std::string dir = std::filesystem::path(to).parent_path().string();
  if (!dir.empty()) std::filesystem::create_directories(dir, ec);
  if (::rename(from.c_str(), to.c_str()) != 0) return detail::Fail(why, "rename", errno);
  detail::SyncDir(to), detail::SyncDir(from);
  return true;
}
}
