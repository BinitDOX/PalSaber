#pragma once
#include <exception>
#include <string>
#include <string_view>
#include <unordered_map>

#include "Core/PrivateLog.hpp"
#include "beatsaber-hook/shared/utils/il2cpp-utils-exceptions.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace detail {
inline bool ShouldLogFailure(std::string_view where) {
  static std::unordered_map<std::string, int> counts;
  return ++counts[std::string(where)] <= 5;
}
}

template <typename F>
void Guard(std::string_view where, F&& fn) {
  try {
    fn();
  } catch (Il2CppExceptionWrapper const& e) {
    if (detail::ShouldLogFailure(where)) {
      std::string what = "managed exception";
      try {
        what = il2cpp_utils::ExceptionToString(e.ex);
      } catch (...) {
      }
      ERROR("{} failed: {}", where, PrivateLog::Scrub(what));
    }
  } catch (std::exception const& e) {
    if (detail::ShouldLogFailure(where)) ERROR("{} failed: {}", where, PrivateLog::Scrub(e.what()));
  } catch (...) {
    if (detail::ShouldLogFailure(where)) ERROR("{} failed: unknown exception", where);
  }
}
}
