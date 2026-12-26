#pragma once
#define SP_EXPORT __attribute__((visibility("default")))
#ifdef __cplusplus
#define SP_EXPORT_FUNC extern "C" SP_EXPORT
#else
#define SP_EXPORT_FUNC SP_EXPORT
#endif

#include "beatsaber-hook/shared/utils/hooking.hpp"
#include "beatsaber-hook/shared/utils/il2cpp-functions.hpp"
#include "scotland2/shared/loader.hpp"

static inline modloader::ModInfo modInfo = {MOD_ID, VERSION, 0};
