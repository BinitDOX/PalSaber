#pragma once
#include <functional>
#include <string>

#include "Core/JournalFile.hpp"
#include "Core/Seal.hpp"

namespace PalSaber::SealedJournal {
struct Opened {
  JournalFile::Writer::Options options;
  bool sealed = false, newDiary = false;
  int moving = 0, notNow = 0;
};
inline bool Refused(std::string_view line) {
  std::string plain;
  return Seal::IsSealedLine(line) && Seal::OpenLine("journal", line, plain) == Seal::Got::Refused;
}
inline Opened Open(std::string const& dir, std::function<bool()> const& inMap, JournalFile::Writer::Log log, bool plain = false) {
  Opened r;
  if (plain) {
    r.options.dir = dir, r.options.log = std::move(log), r.options.migrate = false;
    return r;
  }
  bool ready = Seal::Wait() == Seal::Mode::Ready;
  r.newDiary = ready && Seal::NewDiary();
  if (r.newDiary) {
    if (JournalFile::Writer::LockAwayIn(dir, Refused, log)) Seal::NewDiaryDone();
  } else if (ready) {
    for (auto const& n : JournalFile::Writer::FilesIn(dir)) {
      if (inMap && inMap()) break;
      auto m = Seal::MoveLines(dir + n, "journal");
      r.moving += m == Seal::Store::Move::Waiting, r.notNow += m == Seal::Store::Move::Failed;
    }
  }
  auto& o = r.options;
  o.dir = dir;
  o.log = std::move(log);
  o.cipher = Seal::LineCipher("journal");
  o.cipher.refused = Refused;
  o.migrate = false;
  r.sealed = (bool)o.cipher.seal;
  return r;
}
}
