#include "Core/Paths.hpp"
#include "Npc/Voice.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <deque>
#include <filesystem>
#include <future>
#include <vector>

#include "Config.hpp"
#include "Npc/VoiceLevel.hpp"
#include "Npc/VoiceWords.hpp"
#include "UnityEngine/AudioClip.hpp"
#include "UnityEngine/AudioRolloffMode.hpp"
#include "UnityEngine/AudioListener.hpp"
#include "UnityEngine/AudioSource.hpp"
#include "UnityEngine/AudioType.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/HideFlags.hpp"
#include "UnityEngine/Networking/DownloadHandlerAudioClip.hpp"
#include "UnityEngine/Networking/UnityWebRequest.hpp"
#include "UnityEngine/Networking/UnityWebRequestAsyncOperation.hpp"
#include "UnityEngine/Networking/UnityWebRequestMultimedia.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/Time.hpp"
#include "Utils/Guard.hpp"
#include "Utils/Rng.hpp"
#include "beatsaber-hook/shared/utils/typedefs-wrappers.hpp"
#include "logging.hpp"
#include "Core/Lines.hpp"

namespace PalSaber::Voice {
using namespace M;
using UnityEngine::Networking::UnityWebRequest;
namespace {
std::string const kDir = Paths::Assets() + "voices/";
constexpr size_t kMostVariants = 24;
constexpr float kLongest = 5.0f;
constexpr float kGap = 1.2f;
constexpr float kMenuVolume = 0.8f;

struct Set {
  std::vector<SafePtrUnity<UnityEngine::AudioClip>> clips;
  std::vector<int> takes;
  std::vector<std::vector<float>> words;
  std::vector<int> heard;
  float next = -99;
  bool missing = false;
};
struct File {
  std::string path;
  Sound sound;
  bool wav;
  int take = 0;
};
Set sets[kSounds];
std::deque<File> queue;
SafePtr<UnityWebRequest> request;
bool loading = false;
std::string model, folder;
struct Listing {
  std::string model, folder;
  std::vector<File> files;
  std::vector<std::string> unknown;
  int unknownCount = 0;
};
std::future<Listing> listing;
SafePtrUnity<UnityEngine::AudioSource> source;
Place place = Place::Menu;
bool hidden = true;
float quietUntil = -99, lineUntil = -99;
int playingSound = -1, playingTake = -1;
int busyBy[kSounds][kSounds + 1] = {}, noClips[kSounds] = {};
int held = -1, heldTake = 0, heldPlayed = 0, heldDropped = 0;
void (*wordsShown)(char const*) = nullptr;
bool lineSays = false, heldForLine = false;
float faceAt = -99, lineAt = -99;
constexpr float kSameMoment = 0.1f;
Sound standInFor = Sound::Count;
struct LineScope {
  bool was;
  explicit LineScope(bool on) : was(lineSays) { lineSays = on; }
  ~LineScope() { lineSays = was; }
};
float heldUntil = 0;
void DropHeld(char const* why) {
  if (held < 0) return;
  held = -1, heldDropped++;
}
float wordsAt = -99, wordsNext = -99;

float Now() { return UnityEngine::Time::get_realtimeSinceStartup(); }

void DropRequest() {
  if (loading && request) request->Dispose();
  request.clear();
  loading = false;
}

std::string Uri(std::string const& path) {
  std::string out = "file://";
  for (unsigned char c : path) {
    if (std::isalnum(c) || c == '/' || c == '.' || c == '-' || c == '_' || c == '~') out += (char)c;
    else out += fmt::format("%{:02X}", c);
  }
  return out;
}

struct Levelling {
  SafePtrUnity<UnityEngine::AudioClip> clip;
  File file;
  std::vector<float> data, words;
  float gain = 1;
  std::future<void> work;
  bool on = false;
} levelling;
float nextFile = 0;
constexpr float kShare = 0.04f;
constexpr float kBusyFrame = 0.030f;
constexpr float kBusyWait = 0.25f;
using Steady = std::chrono::steady_clock;
Steady::time_point nextStep{}, lastCall{};
float stepMsAll = 0, stepMsMost = 0;
int steps = 0, levelled = 0;
constexpr float kFileGap = 0.08f;

void Keep(UnityEngine::AudioClip* clip, File const& f, std::vector<float> words = {}) {
  Sound sound = f.sound;
  clip->set_hideFlags(UnityEngine::HideFlags::DontUnloadUnusedAsset);
  sets[(int)sound].clips.emplace_back(clip);
  sets[(int)sound].takes.push_back(f.take);
  sets[(int)sound].words.push_back(std::move(words));
}
void StartLevelling(UnityEngine::AudioClip* clip, File const& f) {
  int count = clip->get_samples() * clip->get_channels(), perSecond = clip->get_frequency() * clip->get_channels();
  int channels = clip->get_channels(), frequency = clip->get_frequency();
  if (count <= 0) return Keep(clip, f);
  ArrayW<float> data(count);
  if (!clip->GetData(data, 0)) {
    WARN("Voice: {} unreadable for levelling: original loudness used", f.path);
    return Keep(clip, f);
  }
  auto& l = levelling;
  l.data.assign(data.begin(), data.end());
  l.gain = 1;
  l.file = f;
  clip->set_hideFlags(UnityEngine::HideFlags::DontUnloadUnusedAsset);
  l.clip = clip;
  l.words.clear();
  l.work = std::async(std::launch::async, [&l, perSecond, channels, frequency] {
    l.words = VoiceWords::Starts(l.data.data(), (int)l.data.size(), channels, frequency);
    l.gain = Level(l.data.data(), (int)l.data.size(), perSecond);
  });
  l.on = true;
}
bool StepLevelling() {
  auto& l = levelling;
  if (!l.on) return false;
  if (l.work.valid() && l.work.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return true;
  l.on = false;
  l.work.get();
  if (!l.clip) return true;
  auto clip = l.clip.ptr();
  if (l.gain != 1) {
    ArrayW<float> data(l.data.size());
    std::copy(l.data.begin(), l.data.end(), data.begin());
    auto copy = UnityEngine::AudioClip::Create("PalSaberVoice", clip->get_samples(), clip->get_channels(), clip->get_frequency(), false).unsafePtr();
    if (copy && copy->SetData(data, 0)) {
      UnityEngine::Object::Destroy(clip);
      clip = copy;
      levelled++;
    } else if (copy) {
      UnityEngine::Object::Destroy(copy);
    }
  }
  Keep(clip, l.file, std::move(l.words));
  l.data = {}, l.words = {};
  l.clip = nullptr;
  return true;
}
void DropLevelling() {
  auto& l = levelling;
  if (l.work.valid()) l.work.wait();
  l.work = {};
  if (l.on && l.clip) UnityEngine::Object::Destroy(l.clip.ptr());
  l.clip = nullptr;
  l.on = false;
}

void StepLoading() {
  auto now = Steady::now();
  float gap = lastCall.time_since_epoch().count() ? std::chrono::duration<float>(now - lastCall).count() : 0;
  lastCall = now;
  if (listing.valid()) {
    if (listing.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    Listing l;
    try {
      l = listing.get();
    } catch (...) {
      l.model = model;
    }
    if (l.model != model) return;
    folder = l.folder;
    for (auto& n : l.unknown) WARN("Voice: {}/{}: unknown sound", folder, n);
    if (l.unknownCount > (int)l.unknown.size()) WARN("Voice: ... and {} more", l.unknownCount - (int)l.unknown.size());
    queue.assign(l.files.begin(), l.files.end());
  }
  bool idle = queue.empty() && !loading && !levelling.on;
  if (idle) return;
  auto later = [](Steady::time_point from, float s) { return from + std::chrono::duration_cast<Steady::duration>(std::chrono::duration<float>(s)); };
  if (gap > kBusyFrame) nextStep = std::max(nextStep, later(now, kBusyWait));
  if (now < nextStep) return;
  struct Cost {
    Steady::time_point t0 = Steady::now();
    ~Cost() {
      auto end = Steady::now();
      float ms = std::chrono::duration<float, std::milli>(end - t0).count();
      if (ms < 0.2f) return;
      stepMsAll += ms, stepMsMost = std::max(stepMsMost, ms), steps++;
      nextStep = std::max(nextStep, end + std::chrono::duration_cast<Steady::duration>(std::chrono::duration<float, std::milli>(ms / kShare)));
    }
  } cost;
  auto done = [] {
    stepMsAll = stepMsMost = 0, steps = 0, levelled = 0;
  };
  if (StepLevelling()) {
    if (!levelling.on && queue.empty() && !loading) done();
    return;
  }
  if (loading) {
    if (!request) return DropRequest();
    if (!request->get_isDone()) return;
    if (queue.empty()) return DropRequest();
    File f = queue.front();
    queue.pop_front();
    UnityEngine::AudioClip* clip = nullptr;
    if (request->get_result() == UnityEngine::Networking::UnityWebRequest_Result::Success)
      clip = UnityEngine::Networking::DownloadHandlerAudioClip::GetContent(request.ptr()).unsafePtr();
    if (!clip || clip->get_length() <= 0.02f || clip->get_length() > kLongest) {
      WARN("Voice: {} ignored ({})", f.path, !clip ? "not a readable sound" : fmt::format("{:.1f} s long, at most {:.0f}", clip->get_length(), kLongest));
      if (clip) UnityEngine::Object::Destroy(clip);
    } else {
      StartLevelling(clip, f);
    }
    DropRequest();
    nextFile = Now() + kFileGap;
    if (queue.empty() && !levelling.on) done();
    return;
  }
  if (queue.empty() || Now() < nextFile) return;
  auto& f = queue.front();
  auto r = UnityEngine::Networking::UnityWebRequestMultimedia::GetAudioClip(
      Uri(f.path), f.wav ? UnityEngine::AudioType::WAV : UnityEngine::AudioType::OGGVORBIS);
  if (!r) {
    queue.pop_front();
    return;
  }
  request.emplace(r);
  loading = true;
  r->SendWebRequest();
}

void LoadSafely() {
  size_t before = queue.size();
  bool ok = false;
  Guard("Voice loading", [&] { StepLoading(), ok = true; });
  if (ok) return;
  if (queue.size() == before && !queue.empty()) WARN("Voice: {} ignored", queue.front().path), queue.pop_front();
  Guard("Voice request", [] { if (loading && request) request->Dispose(); });
  request.clear();
  loading = false;
}

void MakeSource(UnityEngine::Transform* owner) {
  auto go = UnityEngine::GameObject::New_ctor("PalSaberVoice");
  go->get_transform()->SetParent(owner, false);
  auto a = go->AddComponent<UnityEngine::AudioSource*>();
  a->set_playOnAwake(false);
  a->set_ignoreListenerPause(true);
  a->set_spatialBlend(1);
  a->set_dopplerLevel(0);
  a->set_rolloffMode(UnityEngine::AudioRolloffMode::Logarithmic);
  a->set_minDistance(1.0f);
  a->set_maxDistance(10);
  a->set_priority(250);
  source = a;
}

char const* Blocked(Sound s) {
  if (!getPluginConfig().VoiceSounds.GetValue() || getPluginConfig().VoiceVolume.GetValue() <= 0.001f) return "voices are off";
  if (!source || hidden) return "not present";
  if (source->get_isPlaying() || (!OfTheMoment(s) && Now() < quietUntil)) return "a sound just played";
  if (Now() < sets[(int)s].next) return "played recently";
  return nullptr;
}
bool Allowed(Sound s, bool hold = true, int take = 0) {
  char const* why = Blocked(s);
  if (why && std::strcmp(why, "a sound just played") == 0 && source->get_isPlaying()) {
    int by = playingSound >= 0 && playingSound < kSounds ? playingSound : kSounds;
    busyBy[(int)s][by]++;
    if (hold && Holdable(s) && !sets[(int)s].clips.empty() && Now() >= sets[(int)s].next) {
      if (held >= 0 && held != (int)s) DropHeld("newer words held");
      held = (int)s, heldTake = take, heldUntil = Now() + kHoldFor, heldForLine = lineSays;
    }
  }
  return !why;
}

bool PlayNow(Sound s, int take = 0);
Sound StandIn(Sound s) {
  switch (s) {
    case Sound::OurSong:
    case Sound::Anniversary:
    case Sound::NewYear:
    case Sound::FinallyBeat: return Sound::Yay;
    case Sound::Sneeze:
    case Sound::Snort:
    case Sound::Hiccup: return Sound::Gasp;
    case Sound::ExcuseMe: return Sound::Shy;
    case Sound::Combo50:
    case Sound::Combo100:
    case Sound::Combo200: return Sound::Cheer;
    case Sound::ComboBig: return Sound::BigCheer;
    case Sound::ComboBreak: return Sound::Gasp;
    case Sound::GoodMorning:
    case Sound::Christmas:
    case Sound::HerBirthday:
    case Sound::StretchWithMe: return Sound::Giggle;
    case Sound::StretchTogether: return Sound::Yay;
    case Sound::NiceTrick: return Sound::Cheer;
    case Sound::CheckThis: return Sound::Giggle;
    case Sound::Stretch: return Sound::Sigh;
    case Sound::OtherPhoto1:
    case Sound::OtherPhoto2:
    case Sound::OtherPhoto3:
    case Sound::OtherPhoto4: return Sound::Hm;
    case Sound::OtherWithYou1:
    case Sound::OtherWithYou2:
    case Sound::OtherWithYou3:
    case Sound::OtherWithYou4: return Sound::Pout;
    case Sound::ForOther1:
    case Sound::ForOther2: return Sound::Giggle;
    default: return Sound::Count;
  }
}

bool PlayNow(Sound s, int take) {
  auto& set = sets[(int)s];
  if (set.clips.empty()) {
    for (Sound in : {StandIn(s), Sound::Giggle}) {
      if (StandIn(s) == Sound::Count || sets[(int)in].clips.empty()) continue;
      if (!set.missing && queue.empty() && !loading && !levelling.on && !listing.valid()) {
        set.missing = true;
      }
      set.next = Now() + kInfo[(int)s].cooldown * Rng::Range(0.9f, 1.4f);
      noClips[(int)s]++;
      Sound wasFor = standInFor;
      standInFor = s;
      bool played = PlayNow(in);
      standInFor = wasFor;
      if (played) ((void)0);
      return played;
    }
    noClips[(int)s]++;
    if (!set.missing && queue.empty() && !loading && !levelling.on && !listing.valid()) {
      set.missing = true;
    }
    return false;
  }
  int pick = take > 0 ? (int)(std::find(set.takes.begin(), set.takes.end(), take) - set.takes.begin()) : (int)set.takes.size();
  if (pick < (int)set.takes.size()) set.heard.push_back(pick);
  else if (take > 0 && (!queue.empty() || loading || levelling.on || listing.valid())) return false;
  else pick = PickTake((int)set.clips.size(), set.heard, Rng::RangeInt(0, 99999));
  auto& clip = set.clips[pick];
  if (!clip || !source) return false;
  bool paused = UnityEngine::AudioListener::get_pause(), map = place != Place::Menu && !paused;
  float now = Now();
  set.next = now + kInfo[(int)s].cooldown * Rng::Range(0.9f, 1.4f);
  quietUntil = now + clip->get_length() + kGap;
  source->set_clip(clip.ptr());
  source->set_volume(std::clamp(getPluginConfig().VoiceVolume.GetValue(), 0.0f, 1.0f) * (map ? 1.0f : kMenuVolume));
  source->set_minDistance(map && (s == Sound::NiceTrick || s == Sound::CheckThis) ? 4.0f : 1.0f);
  source->set_pitch(Rng::Range(0.98f, 1.02f));
  source->Play();
  playingSound = (int)s, playingTake = pick;
  if (held == (int)s) held = -1;
  if (std::string w; !lineSays && wordsShown && Lines::OfClip((int)s, set.takes[pick], w))
    if (standInFor == Sound::Count || Lines::OfClip((int)standInFor, 0, w)) wordsShown(w.c_str());
  return true;
}
}

namespace {
void Change(std::string const& name) {
  std::string lower = name;
  std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return (char)std::tolower(c); });
  if (lower == model) return;
  Stop();
  DropRequest();
  DropLevelling();
  queue.clear();
  for (auto& s : sets) {
    for (auto& c : s.clips)
      if (c) UnityEngine::Object::Destroy(c.ptr());
    s = Set{};
  }
  std::fill(&busyBy[0][0], &busyBy[0][0] + kSounds * (kSounds + 1), 0);
  std::fill(std::begin(noClips), std::end(noClips), 0);
  held = -1, heldPlayed = heldDropped = 0;
  model = lower;
  folder.clear();
  if (model.empty()) return;
  listing = std::async(std::launch::async, [m = model] {
    Listing l;
    l.model = m;
    auto list = [](std::string const& dir) {
      std::vector<std::string> names;
      std::error_code ec;
      for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
        names.push_back(it->path().filename().string());
      return names;
    };
    l.folder = FolderFor(m, list(kDir));
    std::vector<std::string> files;
    if (!l.folder.empty()) files = list(kDir + l.folder);
    std::sort(files.begin(), files.end());
    int count[kSounds] = {};
    std::vector<File> found;
    for (auto& f : files) {
      Sound s;
      bool wav;
      if (!ParseFile(f, s, wav)) {
        if (l.unknownCount++ < 5) l.unknown.push_back(f);
        continue;
      }
      if (count[(int)s]++ < (int)kMostVariants) found.push_back({kDir + l.folder + "/" + f, s, wav, TakeOf(f)});
    }
    int seen[kSounds] = {};
    std::vector<std::pair<int, File>> order;
    auto greeting = [](Sound s) { return (s >= Sound::WelcomeBack && s <= Sound::WhereWereYou) || s == Sound::GoodMorning || (s >= Sound::Hello1 && s <= Sound::Hello4); };
    for (auto& f : found) order.emplace_back(greeting(f.sound) ? -1 : seen[(int)f.sound]++, f);
    std::stable_sort(order.begin(), order.end(), [](auto const& a, auto const& b) { return a.first < b.first; });
    for (auto& [take, f] : order) l.files.push_back(f);
    return l;
  });
}
}

void SetCharacter(std::string const& name) { Guard("Voice character", [&] { Change(name); }); }

bool Play(Sound s, int take) {
  bool plays = false;
  if ((int)s < 0 || s >= Sound::Count) return false;
  Guard("Voice", [&] { plays = Allowed(s, true, take) && PlayNow(s, take); });
  return plays;
}

namespace {
UnityEngine::AudioClip* PlayingClip(Sound s, int& take) {
  if ((int)s != playingSound || !source || !source->get_isPlaying()) return nullptr;
  auto& set = sets[(int)s];
  take = playingTake;
  if (take < 0 || take >= (int)set.clips.size() || !set.clips[take]) return nullptr;
  auto c = set.clips[take].ptr();
  return source->get_clip().unsafePtr() == c ? c : nullptr;
}
}

float Into(Sound s) {
  float at = -1;
  Guard("Voice into", [&] {
    int take;
    if (PlayingClip(s, take)) at = source->get_time();
  });
  return at;
}

int Words(Sound s, float* starts, int most) {
  int n = 0;
  Guard("Voice words", [&] {
    int take;
    if (!PlayingClip(s, take)) return;
    auto const& w = sets[(int)s].words[take];
    n = std::min((int)w.size(), most);
    std::copy(w.end() - n, w.end(), starts);
  });
  return n;
}

void Cut(Sound s) {
  Guard("Voice cut", [&] {
    int take;
    if (PlayingClip(s, take)) source->Stop();
  });
}

bool Has(Sound s) { return (int)s >= 0 && s < Sound::Count && !sets[(int)s].clips.empty(); }
bool Busy() {
  bool busy = false;
  Guard("Voice busy", [&] { busy = source && !hidden && source->get_isPlaying(); });
  return busy;
}

bool Cheer(Moment m) {
  bool said = false;
  if (m == Moment::None) return said;
  Guard("Voice cheer", [&] {
    float now = Now();
    said = m == Moment::Huge && Allowed(Sound::BigCheer, false) && PlayNow(Sound::BigCheer);
    bool due = m == Moment::Some ? now >= wordsNext && Rng::Chance(0.8f) : now - wordsAt >= 12;
    if (!said && due && Allowed(Sound::Cheer, false)) said = PlayNow(Sound::Cheer);
    if (said) wordsAt = now, wordsNext = now + Rng::Range(20, 40);
  });
  return said;
}

void OnWords(void (*fn)(char const* words)) { wordsShown = fn; }
void OfFace(Sound s) {
  if (Now() - lineAt < kSameMoment) return;
  if (Play(s)) faceAt = Now();
}
namespace {
bool InsteadOfFace(int take) {
  if (take <= 0) return false;
  lineAt = Now();
  if (Now() - faceAt >= kSameMoment || playingSound < 0 || !source || !source->get_isPlaying()) return false;
  source->Stop();
  sets[playingSound].next = quietUntil = faceAt = -99;
  return true;
}
}
bool PlayForLine(Sound s, int take) {
  LineScope in(true);
  Guard("Voice line", [&] { InsteadOfFace(take); });
  return Play(s, take);
}

void ForWords(Sound s, bool small, int take) {
  LineScope in(true);
  bool instead = false;
  Guard("Voice line", [&] { instead = InsteadOfFace(take); });
  if (instead || Now() >= lineUntil) {
    if (!instead && place != Place::Map && !Rng::Chance(0.67f)) {
      lineUntil = Now() + 2;
      return;
    }
    if (s != Sound::Yay || (!small && Play(s, take))) {
      if (s != Sound::Yay) Play(s, take);
      return;
    }
    if (SmallJoy(Rng::RangeInt(0, 99), s)) Play(s);
  }
}

void Tick(UnityEngine::Transform* owner, V3 mouth, Place now) {
  if (now != place) DropHeld(now == Place::Map ? "a song began" : "back in the menu");
  place = now;
  hidden = false;
  if (now == Place::Menu) LoadSafely();
  Guard("Voice source", [&] {
    if (!source && owner) MakeSource(owner);
    if (source) source->get_transform()->set_position(mouth);
    if (held >= 0) {
      Sound s = (Sound)held;
      if (Now() > heldUntil) DropHeld("hold time expired");
      else if (source && !source->get_isPlaying() && !Blocked(s)) {
        held = -1;
        bool ok;
        {
          LineScope scope(heldForLine);
          ok = PlayNow(s, heldTake);
        }
        if (ok) heldPlayed++, ((void)0);
        else heldDropped++;
      }
    }
  });
}

void Stop() {
  hidden = true;
  DropHeld("companion hidden");
  Guard("Voice stop", [] {
    if (source && source->get_isPlaying()) source->Stop();
  });
}

std::string Audit() {
  std::string none, asked;
  for (int i = 0; i < kSounds; i++)
    if (sets[i].clips.empty()) {
      none += fmt::format(" {}", kInfo[i].name);
      if (noClips[i]) asked += fmt::format(" {} x{}", kInfo[i].name, noClips[i]);
    }
  struct Row {
    int n, s, by;
  };
  std::vector<Row> rows;
  int all = 0, words = 0;
  for (int s = 0; s < kSounds; s++)
    for (int by = 0; by <= kSounds; by++)
      if (int n = busyBy[s][by]) rows.push_back({n, s, by}), all += n, words += OfTheMoment((Sound)s) ? n : 0;
  std::sort(rows.begin(), rows.end(), [](Row const& a, Row const& b) { return a.n > b.n; });
  std::string busy;
  for (size_t i = 0; i < rows.size() && i < 12; i++)
    busy += fmt::format(" {}{} x{} (behind {})", OfTheMoment((Sound)rows[i].s) ? "WORDS " : "", kInfo[rows[i].s].name, rows[i].n,
                        rows[i].by < kSounds ? kInfo[rows[i].by].name : "?");
  if (rows.size() > 12) busy += fmt::format(" ... {} more", rows.size() - 12);
  return fmt::format("Voice audit ({}{}): no clips:{} | asked for without clips:{} | turned away while busy: {} ({} words, of those "
                     "held and played afterwards: {}, held and dropped: {}):{}", model,
                     queue.empty() && !listing.valid() ? "" : ", still loading", none.empty() ? " none" : none, asked.empty() ? " none" : asked, all, words,
                     heldPlayed, heldDropped, busy.empty() ? " none" : busy);
}

}
