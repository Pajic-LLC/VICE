#include <cstdio>
#include <vice/runtime/skin_stream_history.hpp>
#define CHECK(x)                                                               \
  do {                                                                         \
    if (!(x)) {                                                                \
      std::fprintf(stderr, "failed %d: %s\n", __LINE__, #x);                   \
      return 1;                                                                \
    }                                                                          \
  } while (false)
int main() {
  using H = vice::runtime::experimental::SkinStreamHistory;
  H history, other;
  auto cold = history.reserve(0, true);
  CHECK(cold && cold->streams().deform &&
        cold->streams().current == cold->streams().previous);
  CHECK(!history.reserve(0, true));
  CHECK(!other.publish(*cold, 1));
  CHECK(!history.publish(*cold, 0));
  CHECK(history.publish(*cold, 5));
  CHECK(!history.publish(*cold, 6));
  auto a = history.reserve(0, true);
  CHECK(a && a->streams().previous == cold->streams().current &&
        a->streams().current != cold->streams().current);
  CHECK(history.cancel(*a));
  CHECK(!history.publish(*a, 6));
  a = history.reserve(0, true);
  CHECK(a);
  auto receipt_a = history.publish(*a, 6);
  CHECK(receipt_a);
  auto b = history.reserve(0, true);
  CHECK(b && history.publish(*b, 7));
  auto c = history.reserve(0, true);
  CHECK(c && history.publish(*c, 8));
  CHECK(!history.reserve(
      5, true)); // cold slot also supplies previous geometry for submission 6
  auto d = history.reserve(6, true);
  CHECK(d && d->streams().current == cold->streams().current);
  auto receipt_d = history.publish(*d, 9);
  CHECK(receipt_d);
  CHECK(!history.reserve_reader(*receipt_a)); // previous slot overwritten
  CHECK(!other.reserve_reader(*receipt_d));
  auto reader = history.reserve_reader(*receipt_d);
  CHECK(reader);
  CHECK(!history.reserve(8, true));
  CHECK(history.cancel(*reader));
  CHECK(!history.publish(*reader, 10));
  reader = history.reserve_reader(*receipt_d);
  CHECK(reader && !reader->streams().deform);
  CHECK(history.publish(*reader, 12));
  auto same = history.reserve(6, false);
  CHECK(same && !same->streams().deform &&
        same->streams().current == same->streams().previous);
  CHECK(!history.publish(*same, 11));
  CHECK(history.publish(*same, 13));
  auto discontinuity = history.reserve(12, false, true);
  CHECK(discontinuity && discontinuity->streams().deform);
  CHECK(discontinuity->streams().current == discontinuity->streams().previous &&
        discontinuity->streams().current != same->streams().current);
  CHECK(history.publish(*discontinuity, 14));
  CHECK(!history.cancel(*discontinuity));
}
