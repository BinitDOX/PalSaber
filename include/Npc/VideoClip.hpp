#pragma once
#include <zlib.h>

#include <algorithm>
#include <cmath>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "Utils/NewFile.hpp"
#include "Utils/ReadFile.hpp"
#include "Utils/SyncedFile.hpp"

namespace PalSaber {
namespace VideoClip {
constexpr int kRate = 30;
constexpr float kLongest = 15.5f;
constexpr float kShortest = 3.0f;
constexpr int kMaxBones = 55;
constexpr int kMaxShapes = 192;
constexpr int kMaxMeshes = 64;
constexpr size_t kMaxNotes = 4000;
constexpr size_t kMaxWalls = 1000;

struct Pose {
  float p[3] = {0, 0, 0};
  float q[4] = {0, 0, 0, 1};
};
enum Flag : uint8_t { kSelfie = 1, kLeft = 2, kRight = 4, kHer = 8 };
struct Frame {
  float t = 0;
  float song = 0;
  uint8_t flags = 0;
  float fov = 60;
  Pose cam, head, hand[2];
  Pose her;
  float hips[3] = {0, 0, 0};
  Pose herHead;
  float herHand[2][3] = {{0, 0, 0}, {0, 0, 0}};
};
struct Note {
  float time = 0, x = 0, y = 0, z = 0;
  uint8_t color = 0, dir = 8, bomb = 0;
};
struct Wall {
  float time = 0, duration = 0, x = 0, width = 0.6f, y = 0, height = 3, z = 0;
};
struct Clip {
  std::string character;
  float floorY = 0, njs = 16, lead = 1, herScale = 1;
  std::vector<uint8_t> boneIds;
  std::vector<uint16_t> shapeSets;
  std::vector<Note> notes;
  std::vector<Wall> walls;
  std::vector<Frame> frames;
  std::vector<int16_t> bones;
  std::vector<uint8_t> shapes;
  int ShapeCount() const {
    int n = 0;
    for (auto s : shapeSets) n += s;
    return n;
  }
  float Length() const { return frames.empty() ? 0 : frames.back().t; }
  int At(float t) const {
    if (frames.empty()) return -1;
    auto it = std::upper_bound(frames.begin(), frames.end(), t, [](float v, Frame const& f) { return v < f.t; });
    return std::max(0, (int)(it - frames.begin()) - 1);
  }
  bool Consistent() const {
    return bones.size() == frames.size() * boneIds.size() * 4 && shapes.size() == frames.size() * (size_t)ShapeCount() &&
           boneIds.size() <= kMaxBones && ShapeCount() <= kMaxShapes && shapeSets.size() <= kMaxMeshes;
  }
};

inline int16_t Pack(float v) { return (int16_t)std::clamp((int)std::lround(v * 32767), -32767, 32767); }
inline float Unpack(int16_t v) { return v / 32767.0f; }

using Bytes = std::vector<uint8_t>;
constexpr char kMagic[4] = {'P', 'S', 'V', '1'};

struct Writer {
  Bytes b;
  template <class T>
  void Put(T const& v) {
    auto p = reinterpret_cast<uint8_t const*>(&v);
    b.insert(b.end(), p, p + sizeof(T));
  }
  template <class T>
  void List(std::vector<T> const& v) {
    Put((uint32_t)v.size());
    auto p = reinterpret_cast<uint8_t const*>(v.data());
    b.insert(b.end(), p, p + v.size() * sizeof(T));
  }
};
struct Reader {
  uint8_t const* p;
  size_t left;
  bool ok = true;
  template <class T>
  void Get(T& v) {
    if (left < sizeof(T)) return void(ok = false);
    std::memcpy(&v, p, sizeof(T));
    p += sizeof(T), left -= sizeof(T);
  }
  template <class T>
  void List(std::vector<T>& v, size_t most) {
    uint32_t n = 0;
    Get(n);
    if (!ok || n > most || (size_t)n * sizeof(T) > left) return void(ok = false);
    v.resize(n);
    if (n) std::memcpy(v.data(), p, n * sizeof(T));
    p += n * sizeof(T), left -= n * sizeof(T);
  }
};

inline bool Write(Clip const& c, Bytes& out) {
  if (!c.Consistent() || c.notes.size() > kMaxNotes || c.walls.size() > kMaxWalls) return false;
  Writer w;
  w.Put((uint32_t)c.character.size());
  w.b.insert(w.b.end(), c.character.begin(), c.character.end());
  w.Put(c.floorY), w.Put(c.njs), w.Put(c.lead), w.Put(c.herScale);
  w.List(c.boneIds), w.List(c.shapeSets), w.List(c.notes), w.List(c.walls), w.List(c.frames), w.List(c.bones), w.List(c.shapes);
  uLongf n = compressBound(w.b.size());
  out.assign(8 + n, 0);
  std::memcpy(out.data(), kMagic, 4);
  uint32_t raw = (uint32_t)w.b.size();
  std::memcpy(out.data() + 4, &raw, 4);
  if (compress2(out.data() + 8, &n, w.b.data(), w.b.size(), 3) != Z_OK) return false;
  out.resize(8 + n);
  return true;
}
inline bool Sane(Clip const& c) {
  auto fin = [](float v) { return std::isfinite(v); };
  auto pose = [&](Pose const& p) { return fin(p.p[0]) && fin(p.p[1]) && fin(p.p[2]) && fin(p.q[0]) && fin(p.q[1]) && fin(p.q[2]) && fin(p.q[3]); };
  if (!fin(c.floorY) || !fin(c.njs) || !fin(c.lead) || !fin(c.herScale)) return false;
  for (auto id : c.boneIds)
    if (id >= kMaxBones) return false;
  for (auto const& n : c.notes)
    if (n.color > 1 || n.dir > 8 || n.bomb > 1 || !fin(n.time) || !fin(n.x) || !fin(n.y) || !fin(n.z)) return false;
  for (auto const& w : c.walls)
    if (!fin(w.time) || !fin(w.duration) || !fin(w.x) || !fin(w.width) || !fin(w.y) || !fin(w.height) || !fin(w.z)) return false;
  for (auto const& f : c.frames) {
    if (!fin(f.t) || !fin(f.song) || !fin(f.fov) || !pose(f.cam) || !pose(f.head) || !pose(f.hand[0]) || !pose(f.hand[1]) || !pose(f.her) ||
        !pose(f.herHead) || !fin(f.hips[0]) || !fin(f.hips[1]) || !fin(f.hips[2]))
      return false;
    for (auto const& h : f.herHand)
      if (!fin(h[0]) || !fin(h[1]) || !fin(h[2])) return false;
  }
  return true;
}
inline bool Read(Bytes const& in, Clip& c) {
  if (in.size() < 8 || std::memcmp(in.data(), kMagic, 4) != 0) return false;
  uint32_t raw = 0;
  std::memcpy(&raw, in.data() + 4, 4);
  if (raw > (32u << 20)) return false;
  Bytes body(raw);
  uLongf n = raw;
  if (uncompress(body.data(), &n, in.data() + 8, in.size() - 8) != Z_OK || n != raw) return false;
  Reader r{body.data(), body.size()};
  uint32_t name = 0;
  r.Get(name);
  if (!r.ok || name > 256 || name > r.left) return false;
  c.character.assign(reinterpret_cast<char const*>(r.p), name);
  r.p += name, r.left -= name;
  r.Get(c.floorY), r.Get(c.njs), r.Get(c.lead), r.Get(c.herScale);
  constexpr size_t kFrames = (size_t)(kLongest + 2) * kRate * 2;
  r.List(c.boneIds, kMaxBones), r.List(c.shapeSets, kMaxMeshes), r.List(c.notes, kMaxNotes), r.List(c.walls, kMaxWalls), r.List(c.frames, kFrames);
  r.List(c.bones, kFrames * kMaxBones * 4), r.List(c.shapes, kFrames * kMaxShapes);
  return r.ok && r.left == 0 && c.Consistent() && !c.frames.empty() && Sane(c);
}
}

class ClipStore {
 public:
  static constexpr int kUndecided = 10, kKept = 50;
  static constexpr int kMaxId = 9999999;
  struct Item {
    int id = 0;
    bool kept = false;
    bool written = true;
  };
  ~ClipStore() {
    {
      std::lock_guard l(m);
      quit = true;
    }
    cv.notify_all();
    if (worker.joinable()) worker.detach();
  }
  void Open(std::string folder, std::function<void(std::string const&)> log) {
    dir = std::move(folder), say = std::move(log);
    std::error_code e;
    std::filesystem::create_directories(dir + "kept", e);
    items.clear(), scanned = true;
    for (bool kept : {false, true}) {
      e.clear();
      for (std::filesystem::directory_iterator it(kept ? dir + "kept" : dir, e), stop; !e && it != stop; it.increment(e)) {
        int id = 0, end = 0;
        auto name = it->path().filename().string();
        if (std::sscanf(name.c_str(), "clip_%d.psv%n", &id, &end) == 1 && end + 5 == (int)name.size() && name.ends_with(".part")) {
          std::error_code r;
          std::filesystem::remove(it->path(), r);
        } else if (std::sscanf(name.c_str(), "clip_%d.psv%n", &id, &end) == 1 && end == (int)name.size() && id > 0 && id <= kMaxId) {
          items.push_back({id, kept});
        }
        if (id > 0 && id <= kMaxId) next = std::max(next, id + 1);
      }
      if (e && e != std::errc::no_such_file_or_directory) scanned = false, say(std::string("clips: cannot list the folder: ") + e.message());
    }
    std::sort(items.begin(), items.end(), [](Item const& a, Item const& b) { return a.id != b.id ? a.id < b.id : a.kept > b.kept; });
    items.erase(std::unique(items.begin(), items.end(), [](Item const& a, Item const& b) { return a.id == b.id; }), items.end());
    say(std::to_string(Kept()) + " kept and " + std::to_string(Undecided()) + " undecided clips");
  }
  bool Room() const { return scanned && Kept() < kKept; }
  int Kept() const { return (int)std::count_if(items.begin(), items.end(), [](Item const& i) { return i.kept; }); }
  int Undecided() const { return (int)std::count_if(items.begin(), items.end(), [this](Item const& i) { return !i.kept && Written(i.id); }); }
  int Newest() const {
    for (auto it = items.rbegin(); it != items.rend(); ++it)
      if (!it->kept && Written(it->id)) return it->id;
    return 0;
  }
  bool Has(int id) const { return Find(id) != nullptr; }
  bool IsKept(int id) const { return Find(id) && Find(id)->kept; }
  int Add(VideoClip::Clip clip) {
    if (!Room()) return 0;
    int id = next++;
    while (NewFile::Exists(Path(id, false)) || NewFile::Exists(Path(id, true)) || Has(id)) id = next++;
    items.push_back({id, false, false});
    Do([this, id, clip = std::move(clip)] {
      VideoClip::Bytes data;
      bool ok = VideoClip::Write(clip, data) && Save(Path(id, false), data);
      std::lock_guard l(m);
      done.push_back({id, ok});
    });
    int n = (int)std::count_if(items.begin(), items.end(), [](Item const& i) { return !i.kept; });
    std::vector<int> gone;
    for (auto& i : items)
      if (!i.kept && i.id != id && n - (int)gone.size() > kUndecided) gone.push_back(i.id);
    for (int g : gone) Delete(g);
    return id;
  }
  static constexpr uintmax_t kMaxFile = (33u << 20);
  bool Load(int id, VideoClip::Clip& c, bool* damaged = nullptr) const {
    if (damaged) *damaged = false;
    auto i = Find(id);
    if (!i || !Written(id)) return false;
    VideoClip::Bytes b;
    if (auto r = ReadUpTo(Path(id, i->kept), kMaxFile, b); r != PalSaber::Read::Ok) {
      if (damaged) *damaged = r == PalSaber::Read::TooBig;
      return say("clip " + std::to_string(id) + ": " + Why(r)), false;
    }
    if (VideoClip::Read(b, c)) return true;
    if (damaged) *damaged = true;
    return false;
  }
  bool SetAside(int id) {
    auto i = Find(id);
    if (!i) return false;
    std::string path = Path(id, i->kept);
    std::erase_if(items, [&](Item const& x) { return x.id == id; });
    Do([this, id, path] {
      std::string bad, why;
      if (SyncedFile::SetAside(path, &bad, &why)) say("clip " + std::to_string(id) + " unreadable: set aside as " + std::filesystem::path(bad).filename().string());
      else say("clip " + std::to_string(id) + " unreadable, not set aside (" + why + "): file not moved");
    });
    return true;
  }
  bool Keep(int id) {
    auto i = Find(id);
    if (!i || i->kept || !Written(id) || !Room()) return false;
    if (NewFile::Exists(Path(id, true))) return say("clip " + std::to_string(id) + " not kept: number already in use"), false;
    i->kept = true;
    Do([this, id] {
      std::string why;
      if (NewFile::Move(Path(id, false), Path(id, true), &why)) return;
      say("clip " + std::to_string(id) + " not moved to the kept folder: " + why);
      std::lock_guard l(m);
      unkept.push_back(id);
    });
    return true;
  }
  bool Delete(int id) {
    auto i = Find(id);
    if (!i || i->kept) return false;
    std::erase_if(items, [&](Item const& x) { return x.id == id; });
    Do([this, id] {
      std::error_code e;
      std::filesystem::remove(Path(id, false), e);
    });
    return true;
  }
  void Poll() {
    std::deque<std::pair<int, bool>> got;
    std::deque<int> back;
    {
      std::lock_guard l(m);
      got.swap(done), back.swap(unkept);
    }
    for (int id : back)
      if (auto i = Find(id)) i->kept = false;
    for (auto [id, ok] : got) {
      if (auto i = Find(id)) i->written = ok;
      if (!ok) std::erase_if(items, [&](Item const& x) { return x.id == id; }), say("clip " + std::to_string(id) + " could not be written");
    }
  }

 private:
  Item* Find(int id) {
    for (auto& i : items)
      if (i.id == id) return &i;
    return nullptr;
  }
  Item const* Find(int id) const { return const_cast<ClipStore*>(this)->Find(id); }
  bool Written(int id) const {
    auto i = Find(id);
    return i && i->written;
  }
  std::string Path(int id, bool kept) const {
    char name[32];
    std::snprintf(name, sizeof name, "clip_%05d.psv", id);
    return dir + (kept ? "kept/" : "") + name;
  }
  bool Save(std::string const& path, VideoClip::Bytes const& data) {
    std::string why;
    if (NewFile::Write(path, data.data(), data.size(), &why)) return true;
    say(std::filesystem::path(path).filename().string() + " not written: " + why);
    return false;
  }
  void Do(std::function<void()> job) {
    {
      std::lock_guard l(m);
      jobs.push_back(std::move(job));
    }
    if (!worker.joinable()) worker = std::thread([this] { Run(); });
    cv.notify_one();
  }
  void Run() {
    for (;;) {
      std::function<void()> job;
      {
        std::unique_lock l(m);
        cv.wait(l, [&] { return quit || !jobs.empty(); });
        if (jobs.empty()) return;
        job = std::move(jobs.front());
        jobs.pop_front();
      }
      try {
        job();
      } catch (std::exception const& e) {
        say(std::string("clips: file error: ") + e.what());
      } catch (...) {
        say("clips: file error");
      }
    }
  }
  std::string dir;
  std::function<void(std::string const&)> say = [](std::string const&) {};
  std::vector<Item> items;
  int next = 1;
  std::mutex m;
  std::condition_variable cv;
  std::deque<std::function<void()>> jobs;
  std::deque<std::pair<int, bool>> done;
  std::deque<int> unkept;
  bool scanned = true;
  bool quit = false;
  std::thread worker;
};
}
