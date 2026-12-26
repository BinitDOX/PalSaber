#pragma once
#include <array>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <string_view>

#include "Core/JournalFile.hpp"

namespace PalSaber::JournalCrypt {
constexpr size_t kKeyBytes = 32;
using Key = std::array<uint8_t, kKeyBytes>;
using Random = std::function<bool(uint8_t* out, size_t n)>;

struct Primitive {
  char const* name = "";
  size_t nonceBytes = 24, tagBytes = 16;
  std::function<void(Key const& key, uint8_t const* nonce, uint8_t const* in, size_t n, uint8_t* out, uint8_t* tag)> lock;
  std::function<bool(Key const& key, uint8_t const* nonce, uint8_t const* in, size_t n, uint8_t const* tag, uint8_t* out)> unlock;
};

constexpr std::string_view kPrefix = "e1:";
inline bool IsSealed(std::string_view stored) { return stored.substr(0, kPrefix.size()) == kPrefix; }

inline std::string Base64(uint8_t const* p, size_t n) {
  static constexpr char kA[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve((n + 2) / 3 * 4);
  for (size_t i = 0; i < n; i += 3) {
    uint32_t v = (uint32_t)p[i] << 16 | (i + 1 < n ? (uint32_t)p[i + 1] << 8 : 0) | (i + 2 < n ? p[i + 2] : 0);
    out += kA[v >> 18 & 63], out += kA[v >> 12 & 63];
    out += i + 1 < n ? kA[v >> 6 & 63] : '=';
    out += i + 2 < n ? kA[v & 63] : '=';
  }
  return out;
}
inline bool Unbase64(std::string_view s, std::string& out) {
  auto val = [](char c) -> int {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    return c == '+' ? 62 : c == '/' ? 63 : -1;
  };
  out.clear();
  if (s.size() % 4) return false;
  for (size_t i = 0; i < s.size(); i += 4) {
    int a = val(s[i]), b = val(s[i + 1]);
    bool pad3 = s[i + 2] == '=', pad4 = s[i + 3] == '=';
    if (a < 0 || b < 0 || (pad3 && !pad4) || ((pad3 || pad4) && i + 4 != s.size())) return false;
    int c = pad3 ? 0 : val(s[i + 2]), d = pad4 ? 0 : val(s[i + 3]);
    if (c < 0 || d < 0) return false;
    uint32_t v = (uint32_t)a << 18 | (uint32_t)b << 12 | (uint32_t)c << 6 | (uint32_t)d;
    out += (char)(v >> 16);
    if (!pad3) out += (char)(v >> 8 & 255);
    if (!pad4) out += (char)(v & 255);
  }
  return true;
}

inline JournalFile::Cipher Make(Primitive p, Key key, Random random) {
  JournalFile::Cipher c;
  c.seal = [p, key, random](std::string_view plain) -> std::string {
    std::string buf(p.nonceBytes + plain.size() + p.tagBytes, '\0');
    auto* b = (uint8_t*)buf.data();
    if (!random || !random(b, p.nonceBytes)) return {};
    p.lock(key, b, (uint8_t const*)plain.data(), plain.size(), b + p.nonceBytes, b + p.nonceBytes + plain.size());
    return std::string(kPrefix) + Base64(b, buf.size());
  };
  c.open = [p, key](std::string_view stored) -> std::string {
    if (!IsSealed(stored)) return std::string(stored);
    std::string raw;
    if (!Unbase64(stored.substr(kPrefix.size()), raw) || raw.size() < p.nonceBytes + p.tagBytes) return {};
    size_t n = raw.size() - p.nonceBytes - p.tagBytes;
    auto const* b = (uint8_t const*)raw.data();
    std::string plain(n, '\0');
    if (!p.unlock(key, b, b + p.nonceBytes, n, b + p.nonceBytes + n, (uint8_t*)plain.data())) return {};
    return plain;
  };
  c.sealed = [](std::string_view stored) { return IsSealed(stored); };
  return c;
}

enum class KeyState { Loaded, Created, Failed };
inline KeyState LoadOrCreateKey(std::string const& path, Key& key, Random const& random) {
  namespace fs = std::filesystem;
  std::error_code e;
  if (fs::exists(path, e)) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return KeyState::Failed;
    std::string got((std::istreambuf_iterator<char>(in)), {});
    bool readOk = !in.bad();
    in.close();
    if (!readOk) return std::fill(got.begin(), got.end(), '\0'), KeyState::Failed;
    if (got.size() == kKeyBytes) {
      std::copy(got.begin(), got.end(), (char*)key.data());
      std::fill(got.begin(), got.end(), '\0');
      return KeyState::Loaded;
    }
    std::fill(got.begin(), got.end(), '\0');
    fs::rename(path, path + ".bad." + std::to_string((long long)std::time(nullptr)), e);
    if (e) return KeyState::Failed;
  } else if (e) {
    return KeyState::Failed;
  }
  fs::path dir = fs::path(path).parent_path();
  fs::create_directories(dir, e);
  fs::permissions(dir, fs::perms::owner_all, fs::perm_options::replace, e);
  if (!random || !random(key.data(), kKeyBytes)) return KeyState::Failed;
  if (!JournalFile::ReplaceSynced(path, std::string_view((char const*)key.data(), kKeyBytes), 0600)) return KeyState::Failed;
  return KeyState::Created;
}

inline bool Urandom(uint8_t* out, size_t n) {
  std::FILE* f = std::fopen("/dev/urandom", "rb");
  if (!f) return false;
  size_t got = std::fread(out, 1, n, f);
  std::fclose(f);
  return got == n;
}
}
