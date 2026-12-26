#pragma once
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <string>

namespace PalSaber {
enum class Read { Ok, Missing, TooBig, Failed };
inline char const* Why(Read r) {
  return r == Read::Ok ? "ok" : r == Read::Missing ? "not found" : r == Read::TooBig ? "too big" : "not readable";
}
template <class Bytes = std::string>
Read ReadUpTo(std::string const& path, uintmax_t most, Bytes& out) {
  out.clear();
  int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
  if (fd < 0) return errno == ENOENT ? Read::Missing : Read::Failed;
  struct Closed {
    int fd;
    ~Closed() { ::close(fd); }
  } closed{fd};
  struct stat st;
  if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) return Read::Failed;
  if ((uintmax_t)st.st_size > most) return Read::TooBig;
  size_t have = 0;
  out.resize((size_t)st.st_size);
  for (;;) {
    if (have == out.size()) {
      char more[4096];
      ssize_t n = ::read(fd, more, sizeof more);
      if (n < 0 && errno == EINTR) continue;
      if (n < 0) return out.clear(), Read::Failed;
      if (n == 0) break;
      if ((uintmax_t)have + (uintmax_t)n > most) return out.clear(), Read::TooBig;
      out.insert(out.end(), more, more + n), have += (size_t)n;
      continue;
    }
    ssize_t n = ::read(fd, reinterpret_cast<char*>(out.data()) + have, std::min<size_t>(out.size() - have, 1u << 20));
    if (n < 0 && errno == EINTR) continue;
    if (n < 0) return out.clear(), Read::Failed;
    if (n == 0) return out.clear(), Read::Failed;
    have += (size_t)n;
  }
  return Read::Ok;
}
}
