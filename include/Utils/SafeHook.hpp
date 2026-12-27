#pragma once
#include <cstdint>
#include <cstring>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <unistd.h>

#include <utility>

#include "beatsaber-hook/shared/utils/hooking.hpp"

namespace PalSaber::HookSafety {
inline int skipped = 0;
inline bool toldDirect = false;

inline bool Readable(uintptr_t at, size_t n) {
  uint8_t buf[32];
  if (n > sizeof buf) n = sizeof buf;
  iovec local{buf, n}, remote{reinterpret_cast<void*>(at), n};
  return process_vm_readv(getpid(), &local, 1, &remote, 1, 0) == (ssize_t)n;
}

inline uintptr_t Literal(uint32_t in) {
  if ((in & 0xff000000u) == 0xd8000000u) return 0;
  if ((in & 0xbf000000u) == 0x18000000u) return (in & 0x40000000u) ? 7 : 3;
  if ((in & 0x3f000000u) == 0x1c000000u) return (in & 0x40000000u) ? 7 : (in & 0x80000000u) ? 15 : 3;
  return (in & 0xff000000u) == 0x98000000u ? 7 : 0;
}
inline bool Harmless(uintptr_t at) { return !Literal((uint32_t)at) && !Literal((uint32_t)(at >> 32)); }

inline void* Page(uintptr_t want, size_t size) {
  long at = ::syscall(SYS_mmap, (long)want, (long)size, (long)(PROT_READ | PROT_WRITE), (long)(MAP_PRIVATE | MAP_ANONYMOUS), -1L, 0L);
  return at == -1 ? nullptr : reinterpret_cast<void*>(at);
}
inline void GiveBack(void* page, size_t size) { ::syscall(SYS_munmap, (long)page, (long)size); }

inline void* Jump(void* to) {
  constexpr size_t kPage = 4096;
  auto near = reinterpret_cast<uintptr_t>(to) & ~(uintptr_t)(kPage - 1);
  void *made = nullptr, *refused[64];
  int n = 0;
  for (uintptr_t i = 1; i < 64 && !made; i++) {
    uintptr_t want = near ^ (i << 24);
    if (!Harmless(want)) continue;
    void* p = Page(want, kPage);
    if (!p) break;
    if (!Harmless(reinterpret_cast<uintptr_t>(p))) {
      refused[n++] = p;
      continue;
    }
    uint32_t code[4] = {0x58000051u, 0xd61f0220u, 0, 0};
    std::memcpy(code + 2, &to, sizeof to);
    std::memcpy(p, code, sizeof code);
    if (::mprotect(p, kPage, PROT_READ | PROT_EXEC) != 0) {
      GiveBack(p, kPage);
      break;
    }
    __builtin___clear_cache(static_cast<char*>(p), static_cast<char*>(p) + sizeof code);
    made = p;
  }
  while (n > 0) GiveBack(refused[--n], kPage);
  return made;
}
template <typename T>
struct ByJump : T {
  static void* At() {
    static void* const at = Jump(reinterpret_cast<void*>(T::hook()));
    return at;
  }
  static auto hook() { return At() ? reinterpret_cast<decltype(T::hook())>(At()) : T::hook(); }
};

inline char const* Check(void* addr) {
  auto start = reinterpret_cast<uintptr_t>(addr);
  if (!start || !Readable(start, 4 * 5)) return "method code not readable";
  uint32_t ins[5];
  std::memcpy(ins, addr, sizeof ins);
  int count = ((start + 8) & 7u) != 0 ? 5 : 4;
  for (int i = 0; i < count; i++) {
    uint32_t in = ins[i];
    uintptr_t aligned = Literal(in);
    if (!aligned) continue;
    uintptr_t pc = start + 4u * i;
    int64_t at = static_cast<int64_t>(pc) + ((static_cast<int32_t>(in << 8u) >> (8u + 5u - 2u)) & ~3u);
    if (!Readable((uintptr_t)at, aligned + 1)) return "existing hook from another mod is incompatible";
  }
  return nullptr;
}

template <typename T, typename L>
void Install(L& logger) {
  auto info = T::getInfo();
  if (!info || !info->methodPointer) {
    logger.error("Hook {} not installed: method not found", T::name());
    skipped++;
    return;
  }
  if (auto why = Check((void*)info->methodPointer)) {
    logger.warn("Hook {} not installed this launch: {}", T::name(), why);
    skipped++;
    return;
  }
  if (!ByJump<T>::At() && !std::exchange(toldDirect, true)) logger.warn("Hooks: no jump page for {}: direct hook address used", T::name());
  ::Hooking::InstallHook<ByJump<T>>(logger);
}
}

#define PALSABER_INSTALL_HOOK(logger, name) ::PalSaber::HookSafety::Install<Hook_##name>(logger)
