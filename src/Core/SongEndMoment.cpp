#include "Core/SongEndMoment.hpp"

#include "Core/Song.hpp"
#include "logging.hpp"

namespace PalSaber::SongEndMoment {
namespace {
Book book;
bool subscribed = false;
void Hear() {
  if (subscribed) return;
  subscribed = true;
  Song::Subscribe([](Song::Event e, int) {
    if (e == Song::Event::Started) book.NewSong();
  });
}
}

void Want(Who w) {
  Hear();
  if (book.Wants(w)) return;
  book.Want(w);
  for (int i = 0; i < (int)Who::Count; i++)
    if ((Who)i != w && book.Wants((Who)i))
      ((void)0);
}
void Drop(Who w) { book.Drop(w); }
bool Mine(Who w) {
  Hear();
  return book.Mine(w);
}
}
