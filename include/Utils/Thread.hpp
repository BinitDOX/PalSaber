#pragma once
#include <atomic>
#include <exception>
#include <string>
#include <thread>
#include <utility>

#include "Core/PrivateLog.hpp"
#include "logging.hpp"

namespace PalSaber {
namespace detail {
inline bool ThreadFailLog() {
  static std::atomic<int> n{0};
  return n.fetch_add(1) < 20;
}
}
template <class F>
bool Detached(char const* what, F&& work) {
  try {
    std::thread([what, work = std::forward<F>(work)]() mutable {
    try {
      work();
    } catch (std::exception const& e) {
      if (detail::ThreadFailLog()) ERROR("{} failed: {}", what, PrivateLog::Scrub(e.what()));
    } catch (...) {
      if (detail::ThreadFailLog()) ERROR("{} failed: unknown exception", what);
    }
    }).detach();
    return true;
  } catch (std::exception const& e) {
    if (detail::ThreadFailLog()) ERROR("{}: no thread started: {}", what, PrivateLog::Scrub(e.what()));
  } catch (...) {
    if (detail::ThreadFailLog()) ERROR("{}: no thread started", what);
  }
  return false;
}
template <class F>
bool Guarded(char const* what, F&& work) {
  try {
    work();
    return true;
  } catch (std::exception const& e) {
    if (detail::ThreadFailLog()) ERROR("{} failed: {}", what, PrivateLog::Scrub(e.what()));
  } catch (...) {
    if (detail::ThreadFailLog()) ERROR("{} failed: unknown exception", what);
  }
  return false;
}
}
