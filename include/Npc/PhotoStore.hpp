#pragma once
#include <zlib.h>

#include <algorithm>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "Npc/PhotoWho.hpp"

#include "Utils/NewFile.hpp"
#include "Utils/ReadFile.hpp"
#include "Utils/SyncedFile.hpp"

namespace PalSaber {
namespace PhotoFile {
constexpr int kWidth = 256, kHeight = 384, kRow = kWidth * 3;
constexpr size_t kBytes = (size_t)kRow * kHeight;
using Bytes = std::vector<uint8_t>;

inline void Put32(Bytes& b, uint32_t v) {
  for (int s = 24; s >= 0; s -= 8) b.push_back((uint8_t)(v >> s));
}
inline uint32_t Get32(uint8_t const* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
constexpr uint8_t kMagic[8] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};

inline int W(bool wide) { return wide ? kHeight : kWidth; }
inline int H(bool wide) { return wide ? kWidth : kHeight; }

inline bool Encode(Bytes const& rgb, Bytes& out, bool wide = false) {
  if (rgb.size() != kBytes) return false;
  int const w = W(wide), h = H(wide), row = w * 3;
  Bytes rows((size_t)(row + 1) * h);
  for (int y = 0; y < h; y++) {
    uint8_t const* in = &rgb[(size_t)(h - 1 - y) * row];
    uint8_t* to = &rows[(size_t)y * (row + 1)];
    *to++ = 1;
    for (int x = 0; x < row; x++) to[x] = (uint8_t)(in[x] - (x >= 3 ? in[x - 3] : 0));
  }
  uLongf n = compressBound(rows.size());
  Bytes packed(n);
  if (compress2(packed.data(), &n, rows.data(), rows.size(), 2) != Z_OK) return false;
  packed.resize(n);
  out.assign(kMagic, kMagic + 8);
  auto chunk = [&](char const* type, Bytes const& data) {
    Put32(out, (uint32_t)data.size());
    size_t at = out.size();
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), data.begin(), data.end());
    Put32(out, (uint32_t)crc32(0, &out[at], (uInt)(out.size() - at)));
  };
  Bytes head;
  Put32(head, (uint32_t)w), Put32(head, (uint32_t)h);
  for (uint8_t v : {8, 2, 0, 0, 0}) head.push_back(v);
  chunk("IHDR", head), chunk("IDAT", packed), chunk("IEND", {});
  return true;
}
inline bool Decode(Bytes const& in, Bytes& rgb, bool* wide = nullptr) {
  if (in.size() < 60 || std::memcmp(in.data(), kMagic, 8) != 0) return false;
  Bytes packed;
  int shape = -1;
  for (size_t at = 8; at + 12 <= in.size();) {
    size_t n = Get32(&in[at]);
    if (n > in.size() - at - 12) return false;
    uint8_t const *type = &in[at + 4], *data = type + 4;
    if (crc32(0, type, (uInt)(n + 4)) != Get32(data + n)) return false;
    if (!std::memcmp(type, "IHDR", 4)) {
      if (n != 13 || data[8] != 8 || data[9] != 2 || data[12] != 0) return false;
      uint32_t w = Get32(data), h = Get32(data + 4);
      if (w == (uint32_t)kWidth && h == (uint32_t)kHeight) shape = 0;
      else if (w == (uint32_t)kHeight && h == (uint32_t)kWidth) shape = 1;
      else return false;
    }
    if (!std::memcmp(type, "IDAT", 4)) packed.insert(packed.end(), data, data + n);
    at += n + 12;
  }
  if (shape < 0) return false;
  int const w = W(shape == 1), h = H(shape == 1), row = w * 3;
  Bytes rows((size_t)(row + 1) * h);
  uLongf n = rows.size();
  if (packed.empty() || uncompress(rows.data(), &n, packed.data(), packed.size()) != Z_OK || n != rows.size()) return false;
  rgb.resize(kBytes);
  for (int y = 0; y < h; y++) {
    uint8_t const* from = &rows[(size_t)y * (row + 1)];
    uint8_t* to = &rgb[(size_t)(h - 1 - y) * row];
    if (*from++ != 1) return false;
    for (int x = 0; x < row; x++) to[x] = (uint8_t)(from[x] + (x >= 3 ? to[x - 3] : 0));
  }
  if (wide) *wide = shape == 1;
  return true;
}
}

class PhotoStore {
  template <class F>
  auto With(F f) const {
    std::lock_guard l(m);
    return f();
  }

 public:
  static constexpr int kUndecided = 30, kKept = 100;
  static constexpr uintmax_t kMaxFile = 16u << 20;
  static constexpr int kMaxId = 9999999;
  struct Item {
    int id = 0;
    bool kept = false;
    bool keptNow = false;
  };
  using Log = std::function<void(std::string const&)>;
  std::function<bool(std::string const& path, std::string& text)> readWho;
  std::function<bool(std::string const& path, std::string const& text)> writeWho;

  ~PhotoStore() { Close(); }
  void Open(std::string const& folder, Log logger) {
    if (worker.joinable()) return;
    dir = folder, log = std::move(logger), stop = false;
    worker = std::thread([this] { Work(); });
    Do([this] { Scan(); });
  }
  void Close() {
    if (!worker.joinable()) return;
    {
      std::lock_guard l(m);
      stop = true;
    }
    wake.notify_all();
    worker.join();
  }
  bool Ready() const { return With([&] { return ready; }); }
  bool Room() const { return With([&] { return ready && scanned && Count(true) < kKept; }); }
  int Kept() const { return With([&] { return Count(true); }); }
  int Undecided() const { return With([&] { return Count(false); }); }
  std::vector<Item> List() const { return With([&] { return items; }); }
  std::vector<int> Old() const {
    return With([&] {
      std::vector<int> out;
      for (auto& i : items)
        if (i.kept && !i.keptNow && i.id < firstNew) out.push_back(i.id);
      return out;
    });
  }
  bool Has(int id) const { return With([&] { return Find(id) != nullptr; }); }
  bool IsKept(int id) const {
    return With([&] {
      auto i = Find(id);
      return i && i->kept;
    });
  }

  int Add(PhotoFile::Bytes rgb, bool keep, bool wide = false) {
    if (!Room() || rgb.size() != PhotoFile::kBytes) return 0;
    std::vector<int> old;
    int id;
    {
      std::lock_guard l(m);
      id = next++;
      while (NewFile::Exists(Path(id, false)) || NewFile::Exists(Path(id, true)) || Find(id)) id = next++;
      items.push_back({id, keep});
      while (Count(false) > kUndecided) {
        auto i = std::find_if(items.begin(), items.end(), [&](Item const& x) { return !x.kept && x.id != pinned; });
        if (i == items.end() || i->id == id) break;
        old.push_back(i->id);
        items.erase(i);
      }
    }
    Do([this, id, keep, wide, rgb = std::move(rgb)] {
      PhotoFile::Bytes png;
      if (PhotoFile::Encode(rgb, png, wide) && Write(Path(id, keep), png)) return Say("saved " + Name(id) + " (" + std::to_string(png.size() / 1024) + " KB)");
      Say("could not save " + Name(id));
      std::lock_guard l(m);
      Forget(id);
    });
    for (int o : old) RemoveFile(o, "undecided limit: deleted oldest,");
    return id;
  }
  void Took(int id, PhotoWho::Tag t) {
    t.model = PhotoWho::Lower(t.model);
    if (id <= 0 || t.model.empty() || t.model.size() > 60 || t.model.find_first_of(" \t\r\n") != std::string::npos) return;
    std::string text;
    {
      std::lock_guard l(m);
      tags[id] = t;
      for (auto& [i, w] : tags) text += PhotoWho::Write(i, w) + "\n";
    }
    Do([this, text] {
      std::string why;
      bool ok = writeWho ? writeWho(dir + "who.txt", text) : SyncedFile::Replace(dir + "who.txt", text, &why);
      if (!ok) Say("could not save the photo tags" + (why.empty() ? "" : ": " + why));
    });
  }
  PhotoWho::Tag Who(int id) const {
    return With([&] {
      auto i = tags.find(id);
      return i == tags.end() ? PhotoWho::Tag{} : i->second;
    });
  }
  std::vector<std::pair<int, PhotoWho::Tag>> Tags() const {
    return With([&] { return std::vector<std::pair<int, PhotoWho::Tag>>(tags.begin(), tags.end()); });
  }
  void Pin(int id) {
    std::lock_guard l(m);
    pinned = id;
  }
  void Keep(int id) {
    {
      std::lock_guard l(m);
      auto i = Find(id);
      if (!i || i->kept) return;
      i->kept = i->keptNow = true;
    }
    Do([this, id] {
      std::string why;
      if (NewFile::Move(Path(id, false), Path(id, true), &why)) return Say("kept " + Name(id));
      Say("could not move " + Name(id) + " to the kept folder: " + why);
      std::lock_guard l(m);
      if (auto i = Find(id)) i->kept = i->keptNow = false;
    });
  }
  bool Delete(int id) {
    {
      std::lock_guard l(m);
      auto i = Find(id);
      if (!i || i->kept) return false;
      Forget(id);
      tags.erase(id);
    }
    RemoveFile(id, "deleted");
    return true;
  }
  void Load(int id) {
    bool kept;
    {
      std::lock_guard l(m);
      auto i = Find(id);
      if (!i) return;
      kept = i->kept;
    }
    Do([this, id, kept] {
      PhotoFile::Bytes file, rgb;
      auto r = ReadUpTo(Path(id, kept), kMaxFile, file);
      bool wide = false, ok = r == PalSaber::Read::Ok && PhotoFile::Decode(file, rgb, &wide);
      if (!ok) Say("cannot read " + Name(id) + ": skipped");
      std::lock_guard l(m);
      if (ok) loaded.push_back({id, std::move(rgb), wide});
      else Forget(id);
    });
  }
  bool Loaded(int& id, PhotoFile::Bytes& rgb, bool* wide = nullptr) {
    std::lock_guard l(m);
    if (loaded.empty()) return false;
    id = loaded.front().id, rgb = std::move(loaded.front().rgb);
    if (wide) *wide = loaded.front().wide;
    loaded.pop_front();
    return true;
  }

 private:
  int Count(bool kept) const {
    return (int)std::count_if(items.begin(), items.end(), [&](Item const& i) { return i.kept == kept; });
  }
  Item const* Find(int id) const {
    for (auto& i : items)
      if (i.id == id) return &i;
    return nullptr;
  }
  Item* Find(int id) { return const_cast<Item*>(std::as_const(*this).Find(id)); }
  void Forget(int id) { std::erase_if(items, [&](Item const& i) { return i.id == id; }); }
  static std::string Name(int id) {
    char b[32];
    std::snprintf(b, sizeof b, "photo_%05d.png", id);
    return b;
  }
  std::string Path(int id, bool kept) const { return dir + (kept ? "kept/" : "") + Name(id); }
  void Say(std::string const& s) const {
    if (log) log(s);
  }
  void RemoveFile(int id, char const* why) {
    Do([this, id, why = std::string(why)] {
      std::error_code e;
      bool gone = std::filesystem::remove(Path(id, false), e);
      Say(gone ? why + " " + Name(id) : "could not delete " + Name(id));
    });
  }
  bool Write(std::string const& path, PhotoFile::Bytes const& data) const {
    std::string why;
    if (NewFile::Write(path, data.data(), data.size(), &why)) return true;
    Say(std::filesystem::path(path).filename().string() + " not written: " + why);
    return false;
  }
  void Scan() {
    std::vector<Item> found;
    int last = 0;
    bool ok = true;
    for (bool kept : {false, true}) {
      std::error_code e;
      for (std::filesystem::directory_iterator it(dir + (kept ? "kept" : ""), e), end; !e && it != end; it.increment(e)) {
        std::string n = it->path().filename().string();
        int id = 0;
        if (std::sscanf(n.c_str(), "photo_%d.png", &id) != 1 || id <= 0 || id > kMaxId) continue;
        last = std::max(last, id);
        if (n != Name(id)) continue;
        found.push_back({id, kept});
      }
      if (e && e != std::errc::no_such_file_or_directory) ok = false, Say("cannot list the photo folder: " + e.message());
    }
    std::sort(found.begin(), found.end(), [](auto& a, auto& b) { return a.id != b.id ? a.id < b.id : a.kept > b.kept; });
    found.erase(std::unique(found.begin(), found.end(), [](auto& a, auto& b) { return a.id == b.id; }), found.end());
    std::map<int, PhotoWho::Tag> whose;
    {
      std::string all;
      if (readWho) readWho(dir + "who.txt", all);
      else if (ReadUpTo(dir + "who.txt", 1u << 20, all) != PalSaber::Read::Ok) all.clear();
      std::istringstream f(all);
      std::string line;
      while (std::getline(f, line)) {
        int id;
        PhotoWho::Tag t;
        if (PhotoWho::Read(line, id, t) && std::any_of(found.begin(), found.end(), [&](Item const& i) { return i.id == id; })) whose[id] = t;
      }
    }
    std::lock_guard l(m);
    items = std::move(found), next = firstNew = last + 1, ready = true, scanned = ok;
    tags = std::move(whose);
  }
  void Do(std::function<void()> job) {
    {
      std::lock_guard l(m);
      jobs.push_back(std::move(job));
    }
    wake.notify_all();
  }
  void Work() {
    for (;;) {
      std::function<void()> job;
      {
        std::unique_lock l(m);
        wake.wait(l, [&] { return stop || !jobs.empty(); });
        if (jobs.empty()) return;
        job = std::move(jobs.front());
        jobs.pop_front();
      }
      try {
        job();
      } catch (std::exception const& e) {
        Say(std::string("file error: ") + e.what());
      } catch (...) {
        Say("file error");
      }
    }
  }

  std::string dir;
  Log log;
  mutable std::mutex m;
  std::condition_variable wake;
  std::thread worker;
  std::deque<std::function<void()>> jobs;
  bool stop = false, ready = false, scanned = true;
  std::vector<Item> items;
  struct Read {
    int id;
    PhotoFile::Bytes rgb;
    bool wide;
  };
  std::deque<Read> loaded;
  int next = 1, firstNew = 1, pinned = 0;
  std::map<int, PhotoWho::Tag> tags;
};
}
