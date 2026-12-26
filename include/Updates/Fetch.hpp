#pragma once
#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <string_view>

namespace PalSaber::Updates {
struct Reply {
  int status = 0;
  std::string location;
  int64_t length = -1;
  bool offline = false;
};
using Sink = std::function<bool(char const*, size_t)>;
using Request = std::function<bool(std::string const& url, Sink const& sink, Reply& reply, std::string& why)>;

inline constexpr char const* kAgent = "PalSaber-Updater";

struct Url {
  std::string scheme, host, port, path;
  static bool Parse(std::string const& s, Url& u) {
    size_t a = s.find("://");
    if (a == std::string::npos || s.size() > 4000) return false;
    for (unsigned char c : s)
      if (c <= 0x20 || c >= 0x7F) return false;
    u.scheme = s.substr(0, a);
    size_t from = a + 3, end = std::min(s.find_first_of("/?#", from), s.size());
    std::string where = s.substr(from, end - from);
    if (where.empty() || where.find('@') != std::string::npos || where.find('\\') != std::string::npos) return false;
    size_t colon = where.find(':');
    u.host = where.substr(0, colon), u.port = colon == std::string::npos ? "" : where.substr(colon + 1);
    std::transform(u.host.begin(), u.host.end(), u.host.begin(), [](unsigned char c) { return (char)(c >= 'A' && c <= 'Z' ? c + 32 : c); });
    if (u.host.empty() || u.host.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789.-") != std::string::npos) return false;
    if (u.port.size() > 5 || u.port.find_first_not_of("0123456789") != std::string::npos || (colon != std::string::npos && u.port.empty())) return false;
    u.path = end < s.size() && s[end] == '/' ? s.substr(end) : "/" + s.substr(end);
    return true;
  }
};
inline bool Allowed(std::string const& url, std::string const& test) {
  Url u, t;
  if (!Url::Parse(url, u)) return false;
  if (!test.empty() && u.scheme == "http") return Url::Parse(test, t) && t.scheme == "http" && u.host == t.host && u.port == t.port;
  if (u.scheme != "https" || !u.port.empty()) return false;
  constexpr std::string_view kFiles = ".githubusercontent.com";
  return u.host == "github.com" || (u.host.size() > kFiles.size() && u.host.compare(u.host.size() - kFiles.size(), kFiles.size(), kFiles) == 0);
}

struct Fetched {
  bool ok = false, offline = false;
  int status = 0;
  std::string why;
};
inline Fetched Fetch(Request const& request, std::string url, std::string const& test, uint64_t most, std::function<bool()> const& go, Sink const& sink) {
  Fetched f;
  for (int hop = 0; hop < 6; hop++) {
    if (!go()) return f.why = "stopped", f;
    if (!Allowed(url, test)) return f.why = "address not allowed", f;
    Reply r;
    uint64_t got = 0;
    bool much = false, stopped = false;
    bool ok = request(url, [&](char const* p, size_t n) {
      if (!go()) return stopped = true, false;
      if ((got += n) > most) return much = true, false;
      return sink(p, n);
    }, r, f.why);
    f.status = r.status, f.offline = r.offline;
    if (stopped) return f.why = "stopped", f;
    if (much) return f.why = "size limit exceeded", f;
    if (!ok) return f.why = f.why.empty() ? "no response" : f.why, f;
    if (r.status == 301 || r.status == 302 || r.status == 303 || r.status == 307 || r.status == 308) {
      if (r.location.empty()) return f.why = "redirect without location", f;
      url = r.location;
      continue;
    }
    if (r.status != 200) return f.why = "answer " + std::to_string(r.status), f;
    if (r.length >= 0 && got != (uint64_t)r.length) return f.why = "incomplete response", f;
    return f.ok = true, f.why.clear(), f;
  }
  return f.why = "too many redirects", f;
}

}
