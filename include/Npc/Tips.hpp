#pragma once
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "Npc/TipAnims.hpp"
#include "Npc/TipDraw.hpp"

namespace PalSaber::Tips {
enum class Where { Menu, Pause };
enum class When { Always, InReach, FreeAndFacing, SongWithHerSaber };

struct Tip {
  char const* id;
  char const* title;
  char const* line;
  Where where;
  TipAnims::Anim anim;
  float loop;
  TipDraw::Look look = TipDraw::kSide;
  When when = When::Always;
  bool byItself = true;
  char const* doneWith = nullptr;
  char const* askLine = nullptr;
  TipAnims::Anim askAnim = nullptr;
  float askLoop = 0;
};

inline constexpr Tip kTips[] = {
    {"saber-out", "Give {name} a saber", "Hold a saber out to {name}, arm straight, for two seconds.", Where::Menu, TipAnims::SaberOut,
     TipAnims::kSaberOutLoop, TipDraw::kSide, When::InReach},
    {"bow-duel", "Challenge {name}", "Bow deeply to {name}, look at the floor and hold it a moment: a bow back means the duel is on.", Where::Menu, TipAnims::DeepBow,
     TipAnims::kDeepBowLoop, TipDraw::kSide, When::FreeAndFacing, true, nullptr,
     "{name} challenges you! Bow back and the duel is on.", TipAnims::BowBack, TipAnims::kBowBackLoop},
    {"call-over", "Call {name} over", "Hold your controller out at {name} and flick it down twice, quickly.", Where::Menu, TipAnims::ComeHere,
     TipAnims::kComeHereLoop, TipDraw::kSide, When::Always},
    {"rps", "Rock paper scissors", "Hold one controller still and bring the other down onto it twice, looking at {name}.", Where::Menu,
     TipAnims::RpsPump, TipAnims::kRpsLoop, TipDraw::kSide, When::FreeAndFacing},
    {"send-away", "Send {name} off", "Let your controller hang down and flick it up and out twice, quickly.", Where::Menu, TipAnims::SendAway,
     TipAnims::kSendAwayLoop, TipDraw::kSide, When::InReach},
    {"floor-tap", "Sit together", "Tap the floor beside you twice with the tip of your saber: {name} comes and sits.", Where::Menu,
     TipAnims::FloorTap, TipAnims::kFloorTapLoop, TipDraw::kSide, When::FreeAndFacing},
    {"ball", "Play catch", "Grip at your hip to take a ball out, then throw it to {name}.", Where::Menu, TipAnims::Ball, TipAnims::kBallLoop,
     TipDraw::kSide, When::FreeAndFacing},
    {"both-sabers", "Let {name} play alone", "Hold both sabers out to {name}, arms straight, for two seconds: the next song is {name}'s.",
     Where::Menu, TipAnims::BothSabers, TipAnims::kBothSabersLoop, TipDraw::kSide, When::InReach},
    {"yes-no", "Yes and no", "When {name} asks or shows you a photo: nod for yes, shake your head for no.", Where::Menu, TipAnims::NodShake,
     TipAnims::kNodShakeLoop, TipDraw::kFace, When::Always, false},
    {"popper", "Pop yours too", "Grip at your hip to draw your popper, and pop it at {name} with the trigger.", Where::Menu, TipAnims::Popper,
     TipAnims::kPopperLoop, TipDraw::kSide, When::Always, false},
    {"phone", "Take the phone", "Grip it to take it. The trigger takes a picture; A or X turns it round for a selfie.", Where::Menu,
     TipAnims::Phone, TipAnims::kPhoneLoop, TipDraw::kSide, When::Always, false},
    {"pause-saber", "A saber, in a pause", "In a pause, hold a saber out to {name} for two seconds.", Where::Pause, TipAnims::PauseSaber,
     TipAnims::kSaberOutLoop, TipDraw::kSide, When::SongWithHerSaber, true, "saber-out"},
    {"behind-you", "Get behind me", "While you play: point your saber at {name}, arm straight, and swing it round behind you.", Where::Pause,
     TipAnims::BehindYou, TipAnims::kBehindYouLoop, TipDraw::kSide, When::Always},
    {"throw-saber", "Throw {name} a saber", "While you play: throw a saber to {name} with a spin. {name} catches it and plays on with it.",
     Where::Pause, TipAnims::ThrowSaber, TipAnims::kThrowSaberLoop, TipDraw::kSide, When::Always},
};
inline constexpr int kCount = sizeof(kTips) / sizeof(kTips[0]);
inline bool AskVariant(Tip const& t, bool asked) { return asked && t.askAnim; }
inline char const* LineFor(Tip const& t, bool asked) { return asked && t.askLine ? t.askLine : t.line; }
inline TipAnims::Anim AnimFor(Tip const& t, bool asked) { return AskVariant(t, asked) ? t.askAnim : t.anim; }
inline float LoopFor(Tip const& t, bool asked) { return AskVariant(t, asked) ? t.askLoop : t.loop; }

inline int Find(std::string_view id) {
  for (int i = 0; i < kCount; i++)
    if (id == kTips[i].id) return i;
  return -1;
}

enum class In { Any, Menu, Pause };
struct Done {
  char const* signal;
  char const* tip;
  In in = In::Any;
};
inline constexpr Done kDone[] = {
    {"nudge:a saber held out", "saber-out", In::Menu},
    {"nudge:a saber held out", "pause-saber", In::Pause},
    {"nudge:a bow", "bow-duel"},
    {"nudge:a beckon", "call-over"},
    {"doing:come-here", "call-over"},
    {"nudge:a pump", "rps"},
    {"nudge:a shoo", "send-away"},
    {"doing:shooed", "send-away"},
    {"nudge:a tap on the floor", "floor-tap"},
    {"nudge:a ball", "ball"},
    {"yours:play-catch", "ball"},
    {"nudge:both sabers held out", "both-sabers"},
    {"answer:yes", "yes-no"},
    {"answer:no", "yes-no"},
    {"popped", "popper"},
    {"held:phone", "phone"},
    {"doing:behind-you", "behind-you"},
    {"caught:throw", "throw-saber"},
};
struct Ask {
  char const* request;
  char const* tip;
};
inline constexpr Ask kAsks[] = {
    {"ask:duel", "bow-duel"},
    {"ask:rps", "rps"},
    {"ask:keep-photo", "yes-no"},
    {"ask:keep-clip", "yes-no"},
    {"ask:both-sabers", "both-sabers"},
    {"ask:popper", "popper"},
    {"ask:phone", "phone"},
};
struct Asking {
  bool rps = false;
  bool popper = false;
  bool phone = false;
};
struct Request {
  char const* intention;
  char const* request;
  bool Asking::* flag = nullptr;
};
inline constexpr Request kRequests[] = {
    {"duel-challenge", "ask:duel"},
    {"rps", "ask:rps", &Asking::rps},
    {"show-photo", "ask:keep-photo"},
    {"show-video", "ask:keep-clip"},
    {"solo-ask", "ask:both-sabers"},
    {nullptr, "ask:popper", &Asking::popper},
    {nullptr, "ask:phone", &Asking::phone},
};
inline char const* RequestNow(std::string_view intention, Asking const& on) {
  for (auto& r : kRequests)
    if ((!r.intention || intention == r.intention) && (!r.flag || on.*r.flag)) return r.request;
  return nullptr;
}
struct Already {
  char const* count;
  char const* tip;
};
inline constexpr Already kAlready[] = {
    {"feel:GotASaber", "saber-out"},       {"doing:hand-saber", "saber-out"},      {"doing:duel-answer", "bow-duel"},
    {"feel:CameWhenCalled", "call-over"},  {"feel:BeckonedWhileGrumpy", "call-over"}, {"doing:come-here", "call-over"},
    {"doing:shooed", "send-away"},         {"feel:SoloShowTaken", "both-sabers"},  {"doing:solo-show", "both-sabers"},
    {"doing:behind-you", "behind-you"},
};
constexpr int kFillRule = 1;

enum class Triick { Missing, Old, Off, Ready };
inline std::string ThrowNote(Triick state, std::string const& config) {
  if (state == Triick::Missing) return "Needs the TriickSaber mod.";
  if (state == Triick::Old) return "Needs a newer TriickSaber.";
  if (state == Triick::Off) return "Switch TriickSaber on in its settings.";
  auto button = [&](bool right) {
    std::string key = std::string("\"") + (right ? "Right" : "Left") + " Saber Throw Button\"";
    size_t i = config.find(key);
    if (i == std::string::npos || (i = config.find(':', i)) == std::string::npos) return -1;
    return std::atoi(config.c_str() + i + 1);
  };
  auto name = [](int b, bool right) -> std::string {
    switch (b) {
      case 1: return right ? "A" : "X";
      case 2: return right ? "B" : "Y";
      case 3: return "the trigger";
      case 4: return "the grip";
      default: return "";
    }
  };
  int l = button(false), r = button(true);
  if (l < 0 && r < 0) return "Throw with TriickSaber's throw button.";
  std::string ln = name(l, false), rn = name(r, true);
  if (ln.empty() && rn.empty()) return "Set a throw button in TriickSaber's settings.";
  if (l == r && (l == 3 || l == 4)) return "Your throw button: " + ln + ".";
  if (ln.empty()) return "Your throw button: " + rn + " (right hand).";
  if (rn.empty()) return "Your throw button: " + ln + " (left hand).";
  return "Your throw buttons: " + ln + " (left), " + rn + " (right).";
}

inline std::string Text(char const* s, std::string const& name) {
  std::string out;
  for (char const* p = s; *p; p++) {
    if (std::string_view(p).substr(0, 6) == "{name}") {
      out += !name.empty() ? name : out.empty() ? "Your companion" : "your companion";
      p += 5;
    } else {
      out += *p;
    }
  }
  return out;
}

enum class Status { New, Done, Skipped };
struct Entry {
  Status status = Status::New;
  int shown = 0;
  int restUntil = 0;
  int asked = 0;
  int lastShown = -1;
};
struct Book {
  std::map<std::string, Entry> tips;
  int session = 0;
  int newShownIn = -1;
  bool filled = false;
  int fillRule = 0;
  bool Open(std::string_view id) const {
    auto it = tips.find(std::string(id));
    return it == tips.end() || it->second.status == Status::New;
  }
};
inline char const* Name(Status s) { return s == Status::Done ? "done" : s == Status::Skipped ? "skipped" : "new"; }

inline std::string Save(Book const& b) {
  std::string s = "{\"v\":1,\"session\":" + std::to_string(b.session) + ",\"newShownIn\":" + std::to_string(b.newShownIn) +
                  ",\"filled\":" + (b.filled ? "true" : "false") + ",\"fill\":" + std::to_string(b.fillRule) + ",\"tips\":{";
  bool first = true;
  for (auto& [id, e] : b.tips) {
    if (!first) s += ",";
    first = false;
    s += "\"" + id + "\":{\"s\":\"" + Name(e.status) + "\",\"shown\":" + std::to_string(e.shown) + ",\"rest\":" + std::to_string(e.restUntil) +
         ",\"asked\":" + std::to_string(e.asked) + ",\"last\":" + std::to_string(e.lastShown) + "}";
  }
  return s + "}}\n";
}
namespace Detail {
inline bool Number(std::string const& s, std::string const& key, size_t from, size_t to, int& out) {
  size_t k = s.find("\"" + key + "\":", from);
  if (k == std::string::npos || k >= to) return false;
  out = std::atoi(s.c_str() + k + key.size() + 3);
  return true;
}
}
inline bool Load(std::string const& s, Book& b) {
  b = Book{};
  size_t tips = s.find("\"tips\":{");
  if (s.find("\"v\":1") == std::string::npos || tips == std::string::npos) return false;
  Detail::Number(s, "session", 0, tips, b.session);
  Detail::Number(s, "newShownIn", 0, tips, b.newShownIn);
  b.filled = s.find("\"filled\":true") < tips;
  if (!Detail::Number(s, "fill", 0, tips, b.fillRule)) b.fillRule = b.filled ? 1 : 0;
  size_t p = tips + 8;
  while (true) {
    size_t q = s.find('"', p);
    if (q == std::string::npos) break;
    size_t q2 = s.find('"', q + 1), open = s.find('{', q2), close = s.find('}', open);
    if (q2 == std::string::npos || open == std::string::npos || close == std::string::npos) break;
    std::string id = s.substr(q + 1, q2 - q - 1);
    Entry e;
    size_t st = s.find("\"s\":\"", open);
    if (st < close) {
      std::string v = s.substr(st + 5, s.find('"', st + 5) - st - 5);
      e.status = v == "done" ? Status::Done : v == "skipped" ? Status::Skipped : Status::New;
    }
    Detail::Number(s, "shown", open, close, e.shown);
    Detail::Number(s, "rest", open, close, e.restUntil);
    Detail::Number(s, "asked", open, close, e.asked);
    Detail::Number(s, "last", open, close, e.lastShown);
    b.tips[id] = e;
    p = close + 1;
  }
  return true;
}

inline void NewSession(Book& b) { b.session++; }
inline bool Finish(Book& b, std::string const& id, Status s) {
  auto& e = b.tips[id];
  if (e.status != Status::New) return false;
  e.status = s;
  if (s == Status::Done)
    for (auto& t : kTips)
      if (t.doneWith && id == t.doneWith && b.Open(t.id)) b.tips[t.id].status = Status::Done;
  return true;
}
inline std::vector<std::string> Signal(Book& b, std::string_view signal, bool paused) {
  std::vector<std::string> done;
  for (auto& d : kDone)
    if (signal == d.signal && (d.in == In::Any || (d.in == In::Pause) == paused) && Finish(b, d.tip, Status::Done)) done.push_back(d.tip);
  return done;
}
inline int Fill(Book& b, std::map<std::string, int> const& counts) {
  if (b.filled) return 0;
  b.filled = true, b.fillRule = kFillRule;
  int n = 0;
  for (auto& a : kAlready) {
    auto it = counts.find(a.count);
    if (it != counts.end() && it->second > 0 && Finish(b, a.tip, Status::Done)) n++;
  }
  return n;
}
inline void Again(Book& b) {
  for (auto& [id, e] : b.tips) e = Entry{};
  b.newShownIn = -1;
}
inline int ForRequest(Book const& b, std::string_view request) {
  for (auto& a : kAsks)
    if (request == a.request) {
      int i = Find(a.tip);
      return i >= 0 && b.Open(a.tip) ? i : -1;
    }
  return -1;
}
constexpr float kExtraWait = 6, kExtraWaitLater = 3;
constexpr int kExtraTimes = 3;
inline float ExtraWait(Entry const& e) { return e.asked <= 1 ? kExtraWait : e.asked <= kExtraTimes ? kExtraWaitLater : 0; }

struct Now {
  float sinceStart = 0;
  bool paused = false;
  bool inSong = false;
  bool calm = false;
  bool gentle = false;
};
constexpr float kFirstMinutes = 120, kFirstMinutesGentle = 300;
constexpr char const* kNoCardWhile = "meet";
constexpr int kShownSessions = 3, kRestSessions = 10;
template <class Sense>
int ByItself(Book const& b, Now const& now, Sense sense, std::string const& laterThisSession = {}) {
  if (now.inSong && !now.paused) return -1;
  for (int i = 0; i < kCount; i++) {
    auto& t = kTips[i];
    if (!t.byItself || !b.Open(t.id) || laterThisSession.find(std::string("|") + t.id + "|") != std::string::npos) continue;
    auto it = b.tips.find(t.id);
    Entry e = it == b.tips.end() ? Entry{} : it->second;
    if (e.restUntil > b.session) continue;
    if (now.paused != (t.where == Where::Pause)) continue;
    bool again = e.lastShown == b.session;
    if (!again) {
      if (b.newShownIn == b.session || now.sinceStart < (now.gentle ? kFirstMinutesGentle : kFirstMinutes)) continue;
      if (!now.paused && !now.calm) continue;
    }
    if (!sense(t)) continue;
    return i;
  }
  return -1;
}
template <class Sense, class Results>
int ByItself(Book const& b, Now const& now, Sense sense, std::string const& laterThisSession, Results results) {
  int i = ByItself(b, now, sense, laterThisSession);
  return i >= 0 && !now.paused && results() ? -1 : i;
}
template <class Results>
bool ToFront(float outFor, float after, bool onRequest, Results results) {
  return outFor > after && !(onRequest && results());
}
inline void ShownByItself(Book& b, int i) {
  auto& e = b.tips[kTips[i].id];
  if (e.lastShown == b.session) return;
  e.lastShown = b.session, b.newShownIn = b.session;
  if (++e.shown >= kShownSessions) e.shown = 0, e.restUntil = b.session + kRestSessions;
}
inline void ShownOnRequest(Book& b, int i) { b.tips[kTips[i].id].asked++; }
}

namespace PalSaber::Tips {
void Hook(std::string_view signal);
struct Frame {
  M::V3 head, forward;
  M::V3 her;
  bool hasHer = false;
  bool menu = false, song = false, paused = false;
  std::string intention;
  Asking asking;
  bool phoneHeld = false;
  bool popped = false;
  bool calm = false;
  float herToYou = 0;
  bool gentle = false;
};
void Update(Frame const& f);
void Off();
float ExtraWaitFor(char const* request);
bool Aimed(int hand);
void ShowAgain();
void Destroy();
void Preload();
}
