#pragma once
#include <algorithm>
#include <string>

namespace PalSaber::SongRestore {

struct See {
  float now = 0;
  bool menu = true;
  bool levelStarted = false;
  bool soloOpen = false, settled = false;
  bool modal = false;
  bool otherOwner = false;
  bool undoRunning = false;
  bool yoursSelected = false;
  bool yoursShowing = false;
  bool hersShowing = false;
  int top = -1;
  bool moved = false;
  float sinceInput = 1e9f;
};

enum class Act { Wait, Reselect, ReselectKeepList, StopUndo, Done, DoneScrollBack, Drop };

struct Rules {
  static constexpr float kStill = 2.5f, kStillReading = 6.0f, kStillReopened = 0.6f;
  static constexpr float kGiveUp = 600.0f, kRestoreTimeout = 6.0f;
  static constexpr int kTries = 3, kStarts = 12;
  static constexpr int kUnknown = -1, kYours = -3;

  bool armed = false;
  std::string why;

  void Arm(float now, int yourTop, int herTop = kUnknown) {
    *this = Rules{};
    armed = true;
    armedAt = stillSince = readFrom = now;
    this->yourTop = yourTop, this->herTop = herTop;
  }
  float Age(float now) const { return now - armedAt; }
  int Tries() const { return tries; }
  int HerTop() const { return herTop; }
  void Refused() {
    restoring = false, scrolledByUs = false;
    if (starts > 0) starts--;
  }

  Act Step(See const& s) {
    if (!armed) return Act::Wait;
    if (!s.menu || s.levelStarted) return Drop("a level started");
    if (s.now - armedAt > kGiveUp) return Drop("timeout after 10 minutes");
    if (s.moved) stillSince = s.now;
    if (!s.soloOpen) {
      sawClosed = true;
      if (restoring) restoring = false;
      return Act::Wait;
    }
    if (sawClosed) sawClosed = false, reopened = true;
    ReadHerTop(s);

    if (restoring) {
      bool youActive = (!reopened && s.moved) || s.sinceInput < 0.25f;
      if (s.yoursSelected) return Finished(s);
      if (youActive) {
        restoring = false;
        ListMaybeMoved(s.now);
        return Act::StopUndo;
      }
      if (!s.undoRunning) {
        restoring = false;
        ListMaybeMoved(s.now);
        if (++tries >= kTries) return Drop("re-selection failed");
        return Act::Wait;
      }
      if (s.now - restoringSince > kRestoreTimeout) {
        restoring = false;
        ListMaybeMoved(s.now);
        if (++tries >= kTries) return Drop("re-selection failed");
        return Act::StopUndo;
      }
      return Act::Wait;
    }

    if (s.otherOwner) return Act::Wait;
    if (herTop == kUnknown) return Act::Wait;
    bool youScrolled = !reopened && !scrolledByUs && s.top != herTop;
    float need = reopened ? kStillReopened : youScrolled ? kStillReading : kStill;
    float still = reopened ? s.sinceInput : std::min(s.now - stillSince, s.sinceInput);
    if (still < need) return Act::Wait;
    if (!s.settled || s.modal || s.undoRunning) return Act::Wait;
    if (s.yoursSelected) return Finished(s);
    if (!s.hersShowing && !s.yoursShowing)
      return Drop(reopened ? "another level is showing (kept)" : "player picked another level (kept)");
    if (++starts > kStarts) return Drop("player stayed busy");
    restoring = true;
    restoringSince = s.now;
    scrolledByUs = !youScrolled;
    return youScrolled ? Act::ReselectKeepList : Act::Reselect;
  }

 private:
  Act Drop(char const* w) {
    armed = false, why = w;
    return Act::Drop;
  }
  void ReadHerTop(See const& s) {
    if (herTop != kUnknown) return;
    if (s.sinceInput < s.now - readFrom + 1.0f) {
      herTop = kYours;
      return;
    }
    if (s.top >= 0 && s.top == lastTop) herTop = s.top;
    lastTop = s.top;
  }
  void ListMaybeMoved(float now) {
    if (scrolledByUs) herTop = kUnknown, lastTop = -9, readFrom = now, scrolledByUs = false;
  }
  Act Finished(See const& s) {
    armed = false, why = "yes";
    bool ours = scrolledByUs || (!reopened && herTop >= 0 && s.top == herTop);
    return ours && yourTop >= 0 && s.top != yourTop ? Act::DoneScrollBack : Act::Done;
  }

  float armedAt = 0, stillSince = 0, restoringSince = 0, readFrom = 0;
  int yourTop = -1, herTop = kUnknown, lastTop = -9, tries = 0, starts = 0;
  bool restoring = false, sawClosed = false, reopened = false, scrolledByUs = false;
};

}
