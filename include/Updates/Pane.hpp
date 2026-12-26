#pragma once
#include <cmath>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Updates/Releases.hpp"

namespace PalSaber::Updates {
struct Answer {
  enum class Kind { Text, Offline, Failed, NoAddress };
  Kind kind = Kind::Failed;
  std::string text;
};

struct Progress {
  enum class Phase { None, Downloading, Ready, Failed };
  Phase phase = Phase::None;
  Version version;
  int percent = 0;
  bool stopped = false;
  bool byHand = false;
};

enum class Begin { NotBuilt, Started };

struct Row {
  std::string version, date;
  std::string tag;
  std::string needs;
};

struct Screen {
  enum class Kind { Loading, Message, List };
  Kind kind = Kind::Loading;
  std::string title, text, retry;
  bool canRetry = false;
  std::vector<Row> rows;
  int selected = -1;
  std::string head, headTag, notes;
  std::string caption;
  std::string button, back;
  bool canPress = false;
};

class Pane {
 public:
  std::function<void()> ask;
  std::function<Begin(Version const&)> begin;
  bool canInstall = false;
  bool needsFile = false;
  std::function<std::string(Version const&)> remark;
  std::function<bool()> autoUpdate;
  std::function<void(bool)> setAutoUpdate;

  void Versions(std::string_view mod, std::string_view game) {
    installed = Version::Parse(mod).value_or(Version{});
    gameVersion = Version::OfGame(game).value_or(Version{});
  }

  void Open(double now) {
    asking = false;
    if (state == State::Loading) return;
    if (state == State::List && now - since < 600) return;
    if (now < nextTry) return;
    Load(now);
  }
  void Retry(double now) {
    if (state == State::Loading || now < nextTry) return;
    Load(now);
  }
  void Tick(double now) {
    if (state == State::Loading && now - since > 15) Miss(State::Failed, now);
  }
  void Answered(Answer const& a, double now) {
    if (state != State::Loading) return;
    if (a.kind == Answer::Kind::Offline) return Miss(State::Offline, now);
    if (a.kind == Answer::Kind::NoAddress) return Miss(State::NoAddress, now);
    if (a.kind == Answer::Kind::Failed) return Miss(State::Failed, now);
    auto list = ParseReleases(a.text);
    if (!list) return Miss(State::Failed, now);
    std::optional<Version> chosen;
    if (selected >= 0 && selected < static_cast<int>(releases.size())) chosen = releases[selected].version;
    releases = std::move(*list);
    if (releases.empty()) return Miss(State::Empty, now);
    state = State::List;
    since = now;
    misses = 0;
    nextTry = 0;
    selected = -1;
    for (int i = 0; chosen && i < static_cast<int>(releases.size()); i++)
      if (releases[i].version == *chosen) selected = i;
    if (selected < 0) selected = std::max(0, Latest());
  }

  void Select(int i) {
    if (i < 0 || i >= static_cast<int>(releases.size()) || i == selected) return;
    selected = i;
    asking = false;
    said.clear();
  }

  void Press() {
    auto r = Chosen();
    if (!r || !CanInstall(*r)) return;
    if (Older(*r) && !r->readsDiary && !asking) {
      asking = true;
      return;
    }
    asking = false;
    said.clear();
    if (!begin || begin(r->version) == Begin::NotBuilt) {
      said = "Installing isn't ready yet. Nothing changed.";
      return;
    }
    if (Older(*r) && setAutoUpdate) setAutoUpdate(false);
  }
  void Back() { asking = false; }

  void SetProgress(Progress const& p) { progress = p; }

  Screen Show(double now) const {
    Screen s;
    if (state == State::Loading || state == State::Closed) {
      s.title = "Loading the releases";
      return s;
    }
    if (state != State::List) {
      s.kind = Screen::Kind::Message;
      if (state == State::NoAddress) {
        s.title = "Releases will show up here once they're out.";
        return s;
      }
      s.title = state == State::Offline ? "You're offline"
                : state == State::Empty ? "No releases yet"
                                        : "Can't load the releases right now";
      s.text = state == State::Offline ? "Connect the headset to the internet to see the releases."
               : state == State::Empty ? "New versions show up here."
                                       : "Your companion works as always. Try again in a moment.";
      int wait = static_cast<int>(std::ceil(nextTry - now));
      s.canRetry = wait <= 0;
      s.retry = s.canRetry ? "Retry" : "Retry in " + std::to_string(wait) + " s";
      return s;
    }
    s.kind = Screen::Kind::List;
    s.selected = selected;
    int latest = Latest();
    for (int i = 0; i < static_cast<int>(releases.size()); i++) {
      auto const& r = releases[i];
      Row row{r.version.Text(), r.date, "", ""};
      bool mine = r.version == installed;
      if (progress.phase == Progress::Phase::Ready && progress.version == r.version) row.tag = "After restart";
      else if (mine) row.tag = i == latest ? "Installed, latest" : "Installed";
      else if (i == latest) row.tag = "Latest";
      if (!r.Fits(gameVersion)) row.needs = "Needs Beat Saber " + Newest(r.games).Text();
      s.rows.push_back(std::move(row));
    }
    auto r = Chosen();
    if (!r) return s;
    s.head = r->version.Text();
    s.headTag = r->date;
    s.notes = r->notes.empty() ? "No notes for this version." : r->notes;
    bool same = progress.version == r->version;
    if (r->version == installed) {
      s.button = "Installed";
    } else if (!r->Fits(gameVersion)) {
      s.button = "Not for your game version";
      s.caption = s.rows[selected].needs + ". You have " + gameVersion.Text() + ".";
    } else if (progress.phase == Progress::Phase::Downloading) {
      s.button = same ? "Downloading " + std::to_string(std::clamp(progress.percent, 0, 100)) + "%" : "Install";
      if (!same) s.caption = "Downloading " + progress.version.Text() + " first.";
    } else if (progress.phase == Progress::Phase::Ready && same) {
      s.button = "Ready";
      s.caption = "Restart the game to use " + r->version.Text() + ".";
    } else if (!canInstall) {
      s.button = "Install";
      s.caption = "Installing isn't possible right now.";
    } else if (!HasFile(*r)) {
      s.button = "Install";
      s.caption = "This version has to be installed with your mod manager.";
    } else if (asking) {
      s.head = "Install " + r->version.Text() + "?";
      s.headTag = "Older than yours";
      s.notes = "This older version may not be able to read your companion's memory. If so, they won't remember it "
                "until you update again.";
      if (autoUpdate && autoUpdate())
        s.notes += "\n\nAutomatic updates will be turned off, or the newest version would come right back.";
      s.button = "Install anyway";
      s.back = "Back";
      s.canPress = true;
    } else {
      s.canPress = true;
      s.button = progress.phase == Progress::Phase::Failed && same ? "Try again" : "Install";
      s.caption = !said.empty()                                            ? said
                  : progress.phase == Progress::Phase::Failed && same      ? (progress.byHand    ? std::string("It needs newer mods: use your mod manager.")
                                                                                  : progress.stopped ? std::string("Stopped when you left the menu.") : std::string("That didn't work.")) +
                                                                                 (Older(*r) && autoUpdate && !autoUpdate() ? " Automatic updates are off." : " Nothing was changed.")
                  : remark && !remark(r->version).empty()                  ? remark(r->version)
                  : Older(*r) && autoUpdate && autoUpdate() ? "Older: turns automatic updates off."
                  : Older(*r)                                              ? "Older than yours."
                                                                           : "";
    }
    return s;
  }

 private:
  enum class State { Closed, Loading, List, Empty, Offline, Failed, NoAddress };

  void Load(double now) {
    state = State::Loading;
    since = now;
    if (ask) ask();
    else Miss(State::Failed, now);
  }
  void Miss(State to, double now) {
    state = to;
    selected = -1;
    releases.clear();
    asking = false;
    nextTry = now + std::min(30.0, 3.0 * std::pow(2.0, misses));
    misses = std::min(misses + 1, 5);
  }
  Release const* Chosen() const {
    return selected >= 0 && selected < static_cast<int>(releases.size()) ? &releases[selected] : nullptr;
  }
  bool Older(Release const& r) const { return r.version < installed; }
  bool HasFile(Release const& r) const {
    return !needsFile || std::any_of(r.files.begin(), r.files.end(), [&](Package const& p) { return p.game == gameVersion && p.base == kBase; });
  }
  bool CanInstall(Release const& r) const {
    return canInstall && HasFile(r) && !(r.version == installed) && r.Fits(gameVersion) && progress.phase != Progress::Phase::Downloading &&
           !(progress.phase == Progress::Phase::Ready && progress.version == r.version);
  }
  int Latest() const {
    for (int i = 0; i < static_cast<int>(releases.size()); i++)
      if (releases[i].Fits(gameVersion)) return i;
    return -1;
  }
  static Version Newest(std::vector<Version> const& v) { return *std::max_element(v.begin(), v.end()); }

  State state = State::Closed;
  double since = 0, nextTry = 0;
  int misses = 0;
  std::vector<Release> releases;
  int selected = -1;
  bool asking = false;
  std::string said;
  Progress progress;
  Version installed, gameVersion;
};
}
