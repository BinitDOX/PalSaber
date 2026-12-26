#pragma once
#include <fcntl.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <string>
#include <string_view>

namespace PalSaber::SyncedFile {
inline bool Replace(std::string const& path, std::string_view data, std::string* why = nullptr) {
  auto fail = [&](char const* what) {
    if (why) *why = std::string(what) + ": " + std::strerror(errno);
    return false;
  };
  std::error_code ec;
  std::string dir = std::filesystem::path(path).parent_path().string();
  if (!dir.empty()) std::filesystem::create_directories(dir, ec);
  std::string tmp = path + ".tmp";
  int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
  if (fd < 0) return fail("open");
  bool ok = true;
  for (size_t at = 0; ok && at < data.size();) {
    ssize_t n = ::write(fd, data.data() + at, data.size() - at);
    if (n < 0 && errno == EINTR) continue;
    if (n == 0) errno = ENOSPC;
    ok = n > 0, at += n > 0 ? (size_t)n : 0;
  }
  if (!ok) {
    int e = errno;
    ::close(fd), ::unlink(tmp.c_str()), errno = e;
    return fail("write (possibly disk full)");
  }
  if (::fsync(fd) != 0) {
    int e = errno;
    ::close(fd), ::unlink(tmp.c_str()), errno = e;
    return fail("fsync");
  }
  if (::close(fd) != 0) {
    int e = errno;
    ::unlink(tmp.c_str()), errno = e;
    return fail("close");
  }
  if (::rename(tmp.c_str(), path.c_str()) != 0) {
    int e = errno;
    ::unlink(tmp.c_str()), errno = e;
    return fail("rename");
  }
  if (int d = ::open(dir.empty() ? "." : dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC); d >= 0) ::fsync(d), ::close(d);
  return true;
}

inline bool SetAside(std::string const& path, std::string* bad, std::string* why = nullptr) {
  std::string to = path + "." + std::to_string((long long)std::time(nullptr)) + ".bad";
  for (int n = 2; ::access(to.c_str(), F_OK) == 0 && n < 100; n++)
    to = path + "." + std::to_string((long long)std::time(nullptr)) + "-" + std::to_string(n) + ".bad";
  if (::rename(path.c_str(), to.c_str()) != 0) {
    if (why) *why = std::string("rename: ") + std::strerror(errno);
    return false;
  }
  std::string dir = std::filesystem::path(path).parent_path().string();
  if (int d = ::open(dir.empty() ? "." : dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC); d >= 0) ::fsync(d), ::close(d);
  if (bad) *bad = to;
  return true;
}
}
