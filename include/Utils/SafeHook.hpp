#pragma once
#include <cstdint>
#include <cstring>
#include <sys/uio.h>
#include <unistd.h>

#include "beatsaber-hook/shared/utils/hooking.hpp"

namespace PalSaber::HookSafety {
inline int skipped = 0;

inline bool Readable(uintptr_t at, size_t n) {
  uint8_t buf[16];
  if (n > sizeof buf) n = sizeof buf;
  iovec local{buf, n}, remote{reinterpret_cast<void*>(at), n};
  return process_vm_readv(getpid(), &local, 1, &remote, 1, 0) == (ssize_t)n;
}

inline char const* Check(void* addr) {
  auto start = reinterpret_cast<uintptr_t>(addr);
  if (!start || !Readable(start, 4 * 5)) return "method code not readable";
  uint32_t ins[5];
  std::memcpy(ins, addr, sizeof ins);
  int count = ((start + 8) & 7u) != 0 ? 5 : 4;
  for (int i = 0; i < count; i++) {
    uint32_t in = ins[i];
    if ((in & 0xff000000u) == 0xd8000000u) continue;
    uintptr_t aligned = (in & 0x40000000u) ? 7u : 3u;
    if ((in & 0xbf000000u) != 0x18000000u) {
      if (aligned != 7u) aligned = (in & 0x80000000u) ? 15u : 3u;
      if ((in & 0x3f000000u) != 0x1c000000u) {
        if ((in & 0xff000000u) != 0x98000000u) continue;
        aligned = 7u;
      }
    }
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
  ::Hooking::InstallHook<T>(logger);
}
}

#define PALSABER_INSTALL_HOOK(logger, name) ::PalSaber::HookSafety::Install<Hook_##name>(logger)
