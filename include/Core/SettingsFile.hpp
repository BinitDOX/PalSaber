#pragma once
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <type_traits>

#include "Utils/SyncedFile.hpp"
#include "beatsaber-hook/shared/rapidjson/include/rapidjson/document.h"
#include "beatsaber-hook/shared/rapidjson/include/rapidjson/stringbuffer.h"
#include "beatsaber-hook/shared/rapidjson/include/rapidjson/writer.h"

namespace PalSaber::SettingsFile {
inline constexpr size_t kMostBytes = 1 << 20;

class Store {
 public:
  enum class Found { Fine, Filled, NoFile, SetAside, Unreadable };

  Found Load(std::string path) {
    std::lock_guard<std::mutex> lock(mutex);
    file = std::move(path), writable = true, changed = false;
    doc.SetObject();
    std::ifstream in(file, std::ios::binary);
    if (!in.is_open()) {
      std::error_code ec;
      bool there = std::filesystem::exists(file, ec);
      if (there || ec) return writable = false, found = Found::Unreadable;
      return changed = true, found = Found::NoFile;
    }
    std::string text;
    char buf[4096];
    while (in.read(buf, sizeof buf) || in.gcount() > 0) {
      text.append(buf, (size_t)in.gcount());
      if (text.size() > kMostBytes) break;
    }
    bool readFailed = in.bad();
    in.close();
    if (readFailed) return writable = false, found = Found::Unreadable;
    rapidjson::Document parsed;
    bool ok = text.size() <= kMostBytes && !parsed.Parse<rapidjson::kParseIterativeFlag>(text.c_str(), text.size()).HasParseError() &&
              parsed.IsObject();
    if (ok) {
      doc.Swap(parsed);
      return found = Found::Fine;
    }
    std::string bad, why;
    if (!SyncedFile::SetAside(file, &bad, &why)) return writable = false, aside = why, found = Found::Unreadable;
    aside = bad;
    return changed = true, found = Found::SetAside;
  }

  template <class T>
  void Want(char const* key, T const& def) {
    std::lock_guard<std::mutex> lock(mutex);
    auto it = doc.FindMember(key);
    if (it != doc.MemberEnd() && Is<T>(it->value)) return;
    rapidjson::Value v;
    Put(v, def);
    if (it != doc.MemberEnd()) it->value = v;
    else doc.AddMember(rapidjson::Value(key, doc.GetAllocator()), v, doc.GetAllocator());
    changed = true;
    if (found == Found::Fine) found = Found::Filled;
  }

  void Settle() {
    std::unique_lock<std::mutex> lock(mutex);
    if (changed) QueueLocked(lock);
  }

  template <class T>
  T Get(char const* key, T const& def) const {
    std::lock_guard<std::mutex> lock(mutex);
    auto it = doc.FindMember(key);
    return it != doc.MemberEnd() && Is<T>(it->value) ? As<T>(it->value) : def;
  }

  template <class T>
  void Set(char const* key, T const& value) {
    if constexpr (std::is_same_v<T, float>)
      if (!std::isfinite(value)) return;
    std::unique_lock<std::mutex> lock(mutex);
    auto it = doc.FindMember(key);
    if (it != doc.MemberEnd() && Is<T>(it->value) && As<T>(it->value) == value) return;
    rapidjson::Value v;
    Put(v, value);
    if (it != doc.MemberEnd()) it->value = v;
    else doc.AddMember(rapidjson::Value(key, doc.GetAllocator()), v, doc.GetAllocator());
    QueueLocked(lock);
  }

  void Flush() {
    std::unique_lock<std::mutex> lock(mutex);
    idle.wait(lock, [this] { return !writing; });
  }

  Found WhatLoadFound() const { return found; }
  bool Writable() const { return writable; }
  std::string const& SetAsideAs() const { return aside; }
  std::string const& LastWriteError() const { return writeError; }
  std::string Text() const {
    std::lock_guard<std::mutex> lock(mutex);
    return TextLocked();
  }

 private:
  template <class T>
  static bool Is(rapidjson::Value const& v) {
    if constexpr (std::is_same_v<T, bool>) return v.IsBool();
    else if constexpr (std::is_same_v<T, int>)
      return v.IsInt() || (v.IsDouble() && v.GetDouble() == std::floor(v.GetDouble()) && std::fabs(v.GetDouble()) < 2e9);
    else if constexpr (std::is_same_v<T, float>) return v.IsNumber();
    else return v.IsString();
  }
  template <class T>
  static T As(rapidjson::Value const& v) {
    if constexpr (std::is_same_v<T, bool>) return v.GetBool();
    else if constexpr (std::is_same_v<T, int>) return v.IsInt() ? v.GetInt() : (int)v.GetDouble();
    else if constexpr (std::is_same_v<T, float>) return (float)v.GetDouble();
    else return std::string(v.GetString(), v.GetStringLength());
  }
  template <class T>
  void Put(rapidjson::Value& v, T const& x) {
    if constexpr (std::is_same_v<T, bool>) v.SetBool(x);
    else if constexpr (std::is_same_v<T, int>) v.SetInt(x);
    else if constexpr (std::is_same_v<T, float>) v.SetDouble((double)x);
    else v.SetString(x.c_str(), (rapidjson::SizeType)x.size(), doc.GetAllocator());
  }
  std::string TextLocked() const {
    rapidjson::StringBuffer out;
    rapidjson::Writer<rapidjson::StringBuffer> w(out);
    if (!doc.Accept(w)) return std::string();
    return std::string(out.GetString(), out.GetSize());
  }
  void QueueLocked(std::unique_lock<std::mutex>&) {
    changed = false;
    if (!writable) return;
    generation++;
    if (writing) return;
    writing = true;
    try {
      std::thread([this] {
        std::unique_lock<std::mutex> lock(mutex);
        for (;;) {
          unsigned long long g = generation;
          std::string text = TextLocked(), path = file, why;
          lock.unlock();
          bool ok = text.empty() ? (why = "not writable as JSON", false) : SyncedFile::Replace(path, text, &why);
          lock.lock();
          if (!ok) writeError = why;
          if (generation == g) break;
        }
        writing = false;
        idle.notify_all();
      }).detach();
    } catch (std::exception const& e) {
      writing = false, changed = true, writeError = e.what();
    }
  }

  mutable std::mutex mutex;
  std::condition_variable idle;
  rapidjson::Document doc;
  std::string file, aside, writeError;
  Found found = Found::NoFile;
  bool writable = false, changed = false, writing = false;
  unsigned long long generation = 0;
};

inline char const* Name(Store::Found f) {
  switch (f) {
    case Store::Found::Fine: return "read unchanged";
    case Store::Found::Filled: return "read, missing settings added with defaults";
    case Store::Found::NoFile: return "no file: defaults";
    case Store::Found::SetAside: return "corrupt: set aside, defaults";
    case Store::Found::Unreadable: return "not readable or movable: defaults, not saved this session";
  }
  return "?";
}
}
